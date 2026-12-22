/*
 * targets/omni_capsule_tool.c — payload ELF of `vinext-omni-capsule.com`
 * (VINEXT-OMNI-CAPSULE v9.1, Item 2). Fully offline: no network, no config.
 *
 * Commands:
 *   selftest                 — full fail-closed offline self-test (JSON)
 *   verify                   — decompress + load + SLH-DSA verify, timing (µs)
 *   decode num3 <wire>       — NUM-3 lossless decode → JSON
 *   decode soma <wire>       — SOMA-PULSE decode → JSON
 *   lex <term>               — OMNI-LEXICON lookup → JSON
 *   sdf <out.ppm> [W H]      — headless SDF raymarch → .ppm (no window/GL)
 *   tts <text> <out.wav>     — Vietnamese formant TTS → .wav (6 tones)
 *   version                  — capsule version JSON
 *
 * Embeds (build/capsule_data.c): Kolmogorov lz77+rANS-compressed seed
 * lexicon + root_pk + SLH-DSA-SHAKE-128f signature.
 */
#include "ai_train/omni_lexicon.h"
#include "core/omni_num.h"
#include "graphics_physics/gp.h"
#include "core/soma_interoception.h"
#include "security/security.h"
#include "targets/tts_formant.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

extern const uint8_t capsule_pk[32];
extern const uint8_t capsule_sig[17088];

/* Seeds live in code (ol_seed_all, Pillar 3) — zero lexicon bytes in the
 * payload; the ZIP tail carries the compressed image for external hosts. */
static omni_lexicon_t g_lx;
static int g_ready;

static int capsule_load(void) {
    if (g_ready) return 0;
    memset(&g_lx, 0, sizeof(g_lx));
    ol_init(&g_lx, "");
    if (ol_seed_all(&g_lx) != 0) return -2;
    g_ready = 1;
    return 0;
}

static long now_us(void) {
    /* ISO C clock(): portable to MinGW (no POSIX); Linux resolution 1 µs. */
    return (long)((double)clock() * 1000000.0 / (double)CLOCKS_PER_SEC);
}

static int cmd_verify(void) {
    if (capsule_load() != 0) { printf("{\"ok\":0,\"stage\":\"load\"}\n"); return 1; }
    long t0 = now_us();
    int ok = ol_verify_index(&g_lx, capsule_pk, capsule_sig);
    long us = now_us() - t0;
    printf("{\"ok\":%d,\"verify_us\":%ld,\"entries\":%u,\"scheme\":\"SLH-DSA-SHAKE-128f\"}\n",
           ok ? 1 : 0, us, (unsigned)g_lx.count);
    return ok ? 0 : 1;
}

static int cmd_selftest(void) {
    int rc = capsule_load();
    if (rc != 0) { printf("{\"ok\":0,\"stage\":\"load\",\"rc\":%d}\n", rc); return 1; }
    long t0 = now_us();
    int vok = ol_verify_index(&g_lx, capsule_pk, capsule_sig);
    long verify_us = now_us() - t0;

    /* NUM-3 roundtrip */
    on_code_t c;
    memset(&c, 0, sizeof(c));
    c.domain = 1; c.concept = 778; c.structure = 0; c.param = 12;
    char wire[64];
    int num3 = (on_encode(&c, wire, sizeof(wire)) == 0);
    on_code_t d;
    memset(&d, 0, sizeof(d));
    num3 = num3 && on_decode(wire, &d) == 0 &&
           d.domain == 1 && d.concept == 778 && d.param == 12;
    /* tampered wire must fail closed */
    wire[strlen(wire) - 1] = (wire[strlen(wire) - 1] == '0') ? '1' : '0';
    int tamper_rejected = on_decode(wire, &d) != 0;

    /* SOMA roundtrip */
    soma_vec_t sv;
    memset(&sv, 0, sizeof(sv));
    sv.soph = 2; sv.temp_centi = 365; sv.energy_permille = 800;
    sv.heart_bpm = 72; sv.pressure_mmhg = 118; sv.frag_permille = 42;
    sv.battery_permille = 910;
    char sw[SOMA_PULSE_MAX];
    int soma = soma_pulse_encode(&sv, sw, sizeof(sw)) == 0;
    soma_vec_t sv2;
    memset(&sv2, 0, sizeof(sv2));
    soma = soma && soma_pulse_decode(sw, &sv2) == 0 && sv2.heart_bpm == 72;

    /* lexicon lookup */
    int lex = -1;
    for (size_t i = 0; i < g_lx.count; i++)
        if (g_lx.entries[i].alive && strcmp(g_lx.entries[i].term, "code_ast") == 0) { lex = (int)i; break; }

    int ok = vok && num3 && tamper_rejected && soma && lex >= 0;
    printf("{\"ok\":%d,\"verify_us\":%ld,\"entries\":%u,\"num3\":%d,"
           "\"tamper_rejected\":%d,\"soma\":%d,\"lexicon_lookup\":%d}\n",
           ok, verify_us, (unsigned)g_lx.count, num3, tamper_rejected, soma, lex);
    return ok ? 0 : 1;
}

static int cmd_decode(const char *kind, const char *wire) {
    if (strcmp(kind, "num3") == 0) {
        on_code_t c;
        memset(&c, 0, sizeof(c));
        if (on_decode(wire, &c) != 0) { printf("{\"ok\":0,\"codec\":\"num3\"}\n"); return 1; }
        printf("{\"ok\":1,\"codec\":\"num3\",\"domain\":%u,\"concept\":%u,"
               "\"structure\":%u,\"param\":%u,\"payload_len\":%u}\n",
               (unsigned)c.domain, (unsigned)c.concept, (unsigned)c.structure,
               (unsigned)c.param, (unsigned)c.payload_len);
        return 0;
    }
    if (strcmp(kind, "soma") == 0) {
        soma_vec_t v;
        memset(&v, 0, sizeof(v));
        if (soma_pulse_decode(wire, &v) != 0) { printf("{\"ok\":0,\"codec\":\"soma\"}\n"); return 1; }
        printf("{\"ok\":1,\"codec\":\"soma\",\"soph\":%u,\"temp_centi\":%d,"
               "\"energy_permille\":%u,\"heart_bpm\":%u,\"pressure_mmhg\":%u,"
               "\"frag_permille\":%u,\"battery_permille\":%u}\n",
               (unsigned)v.soph, (int)v.temp_centi, (unsigned)v.energy_permille,
               (unsigned)v.heart_bpm, (unsigned)v.pressure_mmhg,
               (unsigned)v.frag_permille, (unsigned)v.battery_permille);
        return 0;
    }
    printf("{\"ok\":0,\"error\":\"unknown codec\"}\n");
    return 2;
}

static int cmd_lex(const char *term) {
    if (capsule_load() != 0) { printf("{\"ok\":0,\"stage\":\"load\"}\n"); return 1; }
    for (size_t i = 0; i < g_lx.count; i++) {
        const ol_entry_t *e = &g_lx.entries[i];
        if (!e->alive || strcmp(e->term, term) != 0) continue;
        printf("{\"ok\":1,\"term\":\"%s\",\"domain\":%u,\"concept\":%u,"
               "\"structure\":%u,\"param\":%u,\"layer\":%u}\n",
               e->term, (unsigned)e->domain, (unsigned)e->concept,
               (unsigned)e->structure, (unsigned)e->param, (unsigned)e->layer);
        return 0;
    }
    printf("{\"ok\":0,\"error\":\"unknown term\",\"term\":\"%s\"}\n", term);
    return 1;
}

/* ---- headless preview renderers (Item 2c) ---- */
static int cmd_sdf(const char *out, int w, int h) {
    uint64_t hits = 0, misses = 0;
    if (sdf_render_ppm(out, w, h, &hits, &misses) != 0) {
        printf("{\"ok\":0,\"stage\":\"sdf_render\"}\n");
        return 1;
    }
    FILE *f = fopen(out, "rb");
    if (!f) { printf("{\"ok\":0,\"stage\":\"open\"}\n"); return 1; }
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fclose(f);
    printf("{\"ok\":1,\"out\":\"%s\",\"bytes\":%ld,\"width\":%d,\"height\":%d,"
           "\"cache_hits\":%llu,\"cache_misses\":%llu,\"network\":false}\n",
           out, sz, w, h, (unsigned long long)hits, (unsigned long long)misses);
    return 0;
}

static int cmd_tts(const char *text, const char *out) {
    tts_cfg_t cfg;
    tts_default_cfg(&cfg);
    if (tts_write_wav(out, text, &cfg) != 0) {
        printf("{\"ok\":0,\"stage\":\"tts\"}\n");
        return 1;
    }
    FILE *f = fopen(out, "rb");
    if (!f) { printf("{\"ok\":0,\"stage\":\"open\"}\n"); return 1; }
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fclose(f);
    printf("{\"ok\":1,\"out\":\"%s\",\"bytes\":%ld,\"sample_rate\":%u,"
           "\"tones\":6,\"lang\":\"vi\",\"network\":false}\n",
           out, sz, (unsigned)cfg.sample_rate);
    return 0;
}

int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr,
            "usage: vinext-omni-capsule <selftest|verify|decode|lex|sdf|tts|version> ...\n");
        return 2;
    }
    const char *cmd = argv[1];
    if (strcmp(cmd, "selftest") == 0) return cmd_selftest();
    if (strcmp(cmd, "verify") == 0) return cmd_verify();
    if (strcmp(cmd, "decode") == 0) {
        if (argc != 4) { fprintf(stderr, "decode num3|soma <wire>\n"); return 2; }
        return cmd_decode(argv[2], argv[3]);
    }
    if (strcmp(cmd, "lex") == 0) {
        if (argc != 3) { fprintf(stderr, "lex <term>\n"); return 2; }
        return cmd_lex(argv[2]);
    }
    if (strcmp(cmd, "sdf") == 0) {
        if (argc < 3) { fprintf(stderr, "sdf <out.ppm> [W H]\n"); return 2; }
        int w = argc >= 4 ? atoi(argv[3]) : 128;
        int h = argc >= 5 ? atoi(argv[4]) : 96;
        if (w < 8 || w > 2048 || h < 8 || h > 2048) {
            fprintf(stderr, "sdf size out of range (8..2048)\n"); return 2;
        }
        return cmd_sdf(argv[2], w, h);
    }
    if (strcmp(cmd, "tts") == 0) {
        if (argc != 4) { fprintf(stderr, "tts <text> <out.wav>\n"); return 2; }
        return cmd_tts(argv[2], argv[3]);
    }
    if (strcmp(cmd, "version") == 0) {
        printf("{\"ok\":1,\"capsule\":\"vinext-omni-capsule\",\"spec\":\"vitessence9.1\","
               "\"offline\":true,\"features\":[\"lexicon-verify\",\"num3\",\"soma\","
               "\"sdf-preview\",\"tts-formant\"]}\n");
        return 0;
    }
    fprintf(stderr, "unknown command: %s\n", cmd);
    return 2;
}
