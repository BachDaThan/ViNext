/*
 * ViNext v9.0 OMNI-SYNTHESIS — omni_lex CLI
 * Batch-minting front-end for the OMNI-LEXICON used by the quarantine-gated
 * GitHub ingest workflow (.github/workflows/ingest-omni-lexicon.yml).
 *
 *   omni_lex seed      --file F [--dag D]
 *   omni_lex mint      --file F [--dag D] --domain D --concept C --layer L
 *                      --term T --gloss G [--formula "v0 v1 + ..."]
 *   omni_lex autophagy --file F
 *   omni_lex sign      --file F --seed STR [--sig OUT]
 *   omni_lex verify    --file F --pk HEX --sig FILE
 *   omni_lex list      --file F
 *   omni_lex code      --domain D --concept C --structure S --param P
 *
 * Exit codes: 0 ok, 1 usage/validation error, 2 state error (missing file).
 */
#define _POSIX_C_SOURCE 200809L
#include "omni_lexicon.h"
#include "../core/omni_num.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *arg(int argc, char **argv, const char *key) {
    for (int i = 2; i + 1 < argc; i++) {
        if (strcmp(argv[i], key) == 0) return argv[i + 1];
    }
    return NULL;
}

static void derive_seed48(const char *str, uint8_t out[48]) {
    uint8_t h1[32], h2[32];
    sha3_256((const uint8_t *)str, strlen(str), h1);
    sha3_256(h1, 32, h2);
    memcpy(out, h1, 32);
    memcpy(out + 32, h2, 16);
}

static int load_or_seed(omni_lexicon_t *lx, const char *file, const char *dag,
                        int allow_seed) {
    ol_init(lx, dag);
    FILE *probe = fopen(file, "rb");
    if (probe) {
        fclose(probe);
        if (ol_load(lx, file) != 0) {
            fprintf(stderr, "omni_lex: cannot parse %s\n", file);
            return 2;
        }
        return 0;
    }
    if (!allow_seed) {
        fprintf(stderr, "omni_lex: %s not found (run `omni_lex seed` first)\n", file);
        return 2;
    }
    if (ol_seed_all(lx) != 0) {
        fprintf(stderr, "omni_lex: seeding failed\n");
        return 2;
    }
    if (ol_save(lx, file) != 0) {
        fprintf(stderr, "omni_lex: cannot write %s\n", file);
        return 2;
    }
    return 0;
}

static int hex_to_bytes(const char *hex, uint8_t *out, size_t expect) {
    if (strlen(hex) != expect * 2u) return -1;
    for (size_t i = 0; i < expect; i++) {
        unsigned v = 0;
        if (sscanf(hex + 2u * i, "%2x", &v) != 1) return -1;
        out[i] = (uint8_t)v;
    }
    return 0;
}

int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "Usage: omni_lex <seed|mint|autophagy|sign|verify|list|code> ...\n");
        return 1;
    }
    const char *cmd = argv[1];
    const char *file = arg(argc, argv, "--file");
    const char *dag = arg(argc, argv, "--dag");

    if (strcmp(cmd, "code") == 0) {
        /* Render a header-only NUM-3 wire (with chained Verhoeff checksum). */
        const char *d = arg(argc, argv, "--domain");
        const char *c = arg(argc, argv, "--concept");
        const char *s = arg(argc, argv, "--structure");
        const char *p = arg(argc, argv, "--param");
        if (!d || !c || !s || !p) return 1;
        on_code_t oc;
        memset(&oc, 0, sizeof(oc));
        oc.domain = (uint8_t)atoi(d);
        oc.concept = (uint16_t)atoi(c);
        oc.structure = (uint16_t)atoi(s);
        oc.param = (uint16_t)atoi(p);
        char wire[64];
        if (on_encode(&oc, wire, sizeof(wire)) != 0) return 1;
        printf("%s\n", wire);
        return 0;
    }

    if (!file) {
        fprintf(stderr, "omni_lex: --file is required\n");
        return 1;
    }

    if (strcmp(cmd, "seed") == 0) {
        static omni_lexicon_t lx;
        if (load_or_seed(&lx, file, dag, 1) != 0) return 2;
        char js[512];
        ol_to_json(&lx, js, sizeof(js));
        printf("%s\n", js);
        return 0;
    }

    if (strcmp(cmd, "mint") == 0) {
        const char *d = arg(argc, argv, "--domain");
        const char *c = arg(argc, argv, "--concept");
        const char *l = arg(argc, argv, "--layer");
        const char *t = arg(argc, argv, "--term");
        const char *g = arg(argc, argv, "--gloss");
        const char *f = arg(argc, argv, "--formula");
        if (!d || !c || !l || !t || !g) {
            fprintf(stderr, "omni_lex mint: --domain --concept --layer --term --gloss required\n");
            return 1;
        }
        static omni_lexicon_t lx;
        if (load_or_seed(&lx, file, dag, 0) != 0) return 2;
        uint16_t idx = 0;
        if (ol_mint(&lx, (uint8_t)atoi(d), (uint16_t)atoi(c), (uint8_t)atoi(l),
                    t, g, f, &idx) != 0) {
            fprintf(stderr, "omni_lex mint: rejected (capacity/range/formula)\n");
            return 1;
        }
        if (ol_save(&lx, file) != 0) return 2;
        const ol_entry_t *e = &lx.entries[idx];
        on_code_t oc;
        memset(&oc, 0, sizeof(oc));
        oc.domain = e->domain;
        oc.concept = e->concept;
        oc.structure = e->structure;
        oc.param = e->param;
        char wire[64];
        if (on_encode(&oc, wire, sizeof(wire)) != 0) return 2;
        printf("{\"ok\":true,\"code\":\"%s\",\"term\":\"%s\",\"canon\":\"%s\",\"idx\":%u}\n",
               wire, e->term, e->canon, (unsigned)idx);
        return 0;
    }

    if (strcmp(cmd, "autophagy") == 0) {
        static omni_lexicon_t lx;
        if (load_or_seed(&lx, file, dag, 0) != 0) return 2;
        size_t checked = 0;
        size_t merged = ol_autophagy(&lx, &checked);
        if (ol_save(&lx, file) != 0) return 2;
        printf("{\"ok\":true,\"merged\":%zu,\"pairs_checked\":%zu,\"alive\":%zu}\n",
               merged, checked, lx.count - lx.autophagy_merged);
        return 0;
    }

    if (strcmp(cmd, "sign") == 0) {
        const char *seed = arg(argc, argv, "--seed");
        const char *sig_out = arg(argc, argv, "--sig");
        if (!seed) {
            fprintf(stderr, "omni_lex sign: --seed required\n");
            return 1;
        }
        static omni_lexicon_t lx;
        if (load_or_seed(&lx, file, dag, 0) != 0) return 2;
        uint8_t seed48[48], pk[SLH_PK_BYTES];
        static uint8_t sig[SLH_SIG_BYTES];
        derive_seed48(seed, seed48);
        if (ol_sign_index(&lx, seed48, pk, sig) != 0) {
            fprintf(stderr, "omni_lex sign: failed\n");
            return 1;
        }
        char pk_hex[2u * SLH_PK_BYTES + 1];
        for (size_t i = 0; i < SLH_PK_BYTES; i++)
            sprintf(pk_hex + 2u * i, "%02x", pk[i]);
        char sig_path[600];
        if (!sig_out) {
            snprintf(sig_path, sizeof(sig_path), "%s.slhsig", file);
            sig_out = sig_path;
        }
        FILE *sf = fopen(sig_out, "wb");
        if (!sf || fwrite(sig, 1, SLH_SIG_BYTES, sf) != SLH_SIG_BYTES) {
            if (sf) fclose(sf);
            fprintf(stderr, "omni_lex sign: cannot write %s\n", sig_out);
            return 1;
        }
        fclose(sf);
        printf("{\"ok\":true,\"scheme\":\"SLH-DSA-SHAKE-128f\",\"pk\":\"%s\","
               "\"sig_bytes\":%d,\"sig_file\":\"%s\"}\n",
               pk_hex, SLH_SIG_BYTES, sig_out);
        return 0;
    }

    if (strcmp(cmd, "verify") == 0) {
        const char *pk_hex = arg(argc, argv, "--pk");
        const char *sig_file = arg(argc, argv, "--sig");
        if (!pk_hex || !sig_file) {
            fprintf(stderr, "omni_lex verify: --pk and --sig required\n");
            return 1;
        }
        static omni_lexicon_t lx;
        if (load_or_seed(&lx, file, dag, 0) != 0) return 2;
        uint8_t pk[SLH_PK_BYTES];
        if (hex_to_bytes(pk_hex, pk, SLH_PK_BYTES) != 0) return 1;
        static uint8_t sig[SLH_SIG_BYTES];
        FILE *sf = fopen(sig_file, "rb");
        if (!sf) {
            fprintf(stderr, "omni_lex verify: cannot read %s\n", sig_file);
            return 1;
        }
        size_t n = fread(sig, 1, SLH_SIG_BYTES, sf);
        fclose(sf);
        if (n != SLH_SIG_BYTES) {
            fprintf(stderr, "omni_lex verify: truncated signature (%zu B)\n", n);
            return 1;
        }
        int okv = ol_verify_index(&lx, pk, sig);
        printf("{\"ok\":%s,\"scheme\":\"SLH-DSA-SHAKE-128f\"}\n", okv ? "true" : "false");
        return okv ? 0 : 1;
    }

    if (strcmp(cmd, "list") == 0) {
        static omni_lexicon_t lx;
        if (load_or_seed(&lx, file, dag, 0) != 0) return 2;
        char js[512];
        ol_to_json(&lx, js, sizeof(js));
        printf("%s\n", js);
        return 0;
    }

    fprintf(stderr, "omni_lex: unknown command '%s'\n", cmd);
    return 1;
}
