/*
 * build/proofgrid_node — Opt-In Stateless Micro-Sharding CLI (Coordinator & Worker)
 * Uses FIPS 205 SLH-DSA-SHAKE-128f (stateless, unlimited signatures, const key).
 * Strictly opt-in: never scans networks, never connects without explicit host:port.
 */
#include "proofgrid_proto.h"
#include "../security/artifact_verify.h"
#include "../core/evolve_isa.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static int save_sk(const slh_sk_t *k, const char *path) {
    FILE *f = fopen(path, "wb"); if (!f) return -1;
    int ok = fwrite(k->raw, 1, SLH_SK_BYTES, f) == SLH_SK_BYTES;
    fclose(f);
    if (ok) chmod(path, 0600);
    return ok ? 0 : -1;
}

static int load_sk(slh_sk_t *k, const char *path) {
    FILE *f = fopen(path, "rb"); if (!f) return -1;
    int ok = fread(k->raw, 1, SLH_SK_BYTES, f) == SLH_SK_BYTES;
    fclose(f);
    return ok ? 0 : -1;
}

static int read_bounded(const char *path, void *buf, size_t cap, size_t *len) {
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    *len = fread(buf, 1, cap, f);
    int ok = fgetc(f) == EOF && !ferror(f);
    if (fclose(f) != 0) return -1;
    return ok ? 0 : -1;
}

static void sk_to_pk(const slh_sk_t *sk, slh_pk_t *pk) {
    memcpy(pk->raw, sk->raw + 2 * SLH_N, SLH_PK_BYTES);
}

static void derive_seed(const char *label, uint8_t seed[48]) {
    shake256((const uint8_t *)label, strlen(label), seed, 48);
}

static void print_discoveries_json(const uint8_t *buf, uint32_t len) {
    printf("[");
    if (len >= 4u) {
        uint32_t count = ev_r32_le(buf);
        const ev_task_t *tasks = ev_get_tasks();
        if (count <= PG_MAX_EV_RECS && len == 4u + count * EV_REC_BYTES) {
            for (uint32_t i = 0; i < count; i++) {
                ev_disc_rec_t rec;
                ev_unpack_rec(buf + 4u + (size_t)i * EV_REC_BYTES, &rec);
                char asm_buf[128];
                fmt_sprog(&rec.prog, asm_buf, sizeof(asm_buf));
                const char *task_name = (rec.spec_id > 0 && rec.spec_id <= EV_NTASKS)
                    ? tasks[rec.spec_id - 1].name : "novel";
                int base_cost = (rec.spec_id > 0 && rec.spec_id <= EV_NTASKS)
                    ? tasks[rec.spec_id - 1].base_cost : 0;
                printf("%s{\"spec_id\":%u,\"name\":\"%s\",\"baseline_cost\":%d,\"ops\":%u,"
                       "\"alg_flags\":%u,\"alg_class\":\"%s\",\"novelty_score\":%.3f,"
                       "\"collision_pct\":%u,\"fingerprint\":\"%016llx\",\"program\":\"%s\"}",
                       i ? "," : "", (unsigned)rec.spec_id, task_name, base_cost,
                       (unsigned)rec.ops, rec.alg_flags, ev_alg_label(rec.alg_flags),
                       (double)rec.novelty_milli / 1000.0, rec.collision_pct,
                       (unsigned long long)rec.fingerprint, asm_buf);
            }
        }
    }
    printf("]");
}

static void usage(void) {
    fprintf(stderr,
        "Usage: proofgrid_node <command> [options]\n"
        "Commands (stateless SLH-DSA-SHAKE-128f; opt-in only; never scans networks):\n"
        "  keygen       --seed <str> --out-key <file> [--append-trust <trustfile>]\n"
        "  pubkey       --key <file>\n"
        "  emit-demo    --out-dir <dir>\n"
        "  solve-shard  --opt-in --key <file> --in <shard> --out <receipt>\n"
        "  pack-evolve  --opt-in --key <file> --in <disc.bin> --out-shard <s.shard> --out-receipt <r.receipt> [--job-id <id>] [--shard-id <id>]\n"
        "  pack-dynamic --opt-in --key <file> --in <dyn.bin> --out-shard <s.shard> --out-receipt <r.receipt>\n"
        "  verify       --shard <shard> --receipt <receipt> [--trust <trustfile>] [--allow-self-signed]\n"
        "  coordinator  --opt-in [--bind 127.0.0.1] --port <p> --trust <trust> --shard <s.shard> --out <r.receipt>\n"
        "  worker       --opt-in --connect <ip> --port <p> --key <file>\n"
        "  sign-module --opt-in --key <file> --in <module.vn> --receipt <signature>\n"
        "  verify-module --trust <file> --in <module.vn> --receipt <signature>\n"
        "  selftest     --opt-in\n");
}

int main(int argc, char **argv) {
    if (argc < 2) { usage(); return 2; }
    const char *cmd = argv[1];
    int opt_in = 0, allow_self = 0, port = 0;
    uint32_t job_id = 1, shard_id = 0;
    const char *seed = "default-node", *key_p = NULL, *trust_p = NULL;
    const char *in_p = NULL, *out_p = NULL, *out_dir = NULL, *shard_p = NULL, *rec_p = NULL;
    const char *bind_ip = "127.0.0.1", *conn_ip = NULL;

    for (int i = 2; i < argc; i++) {
        if (strcmp(argv[i], "--opt-in") == 0) opt_in = 1;
        else if (strcmp(argv[i], "--allow-self-signed") == 0) allow_self = 1;
        else if (strcmp(argv[i], "--seed") == 0 && i + 1 < argc) seed = argv[++i];
        else if ((strcmp(argv[i], "--key") == 0 || strcmp(argv[i], "--out-key") == 0) && i + 1 < argc) key_p = argv[++i];
        else if ((strcmp(argv[i], "--trust") == 0 || strcmp(argv[i], "--append-trust") == 0) && i + 1 < argc) trust_p = argv[++i];
        else if (strcmp(argv[i], "--in") == 0 && i + 1 < argc) in_p = argv[++i];
        else if (strcmp(argv[i], "--out") == 0 && i + 1 < argc) out_p = argv[++i];
        else if (strcmp(argv[i], "--out-dir") == 0 && i + 1 < argc) out_dir = argv[++i];
        else if ((strcmp(argv[i], "--shard") == 0 || strcmp(argv[i], "--out-shard") == 0) && i + 1 < argc) shard_p = argv[++i];
        else if ((strcmp(argv[i], "--receipt") == 0 || strcmp(argv[i], "--out-receipt") == 0) && i + 1 < argc) rec_p = argv[++i];
        else if (strcmp(argv[i], "--bind") == 0 && i + 1 < argc) bind_ip = argv[++i];
        else if (strcmp(argv[i], "--connect") == 0 && i + 1 < argc) conn_ip = argv[++i];
        else if (strcmp(argv[i], "--port") == 0 && i + 1 < argc) port = atoi(argv[++i]);
        else if (strcmp(argv[i], "--job-id") == 0 && i + 1 < argc) job_id = (uint32_t)strtoul(argv[++i], NULL, 10);
        else if (strcmp(argv[i], "--shard-id") == 0 && i + 1 < argc) shard_id = (uint32_t)strtoul(argv[++i], NULL, 10);
    }

    if ((strcmp(cmd, "sign-module") == 0 || strcmp(cmd, "verify-module") == 0) &&
        in_p && rec_p) {
        int signing = strcmp(cmd, "sign-module") == 0;
        if (signing && (!opt_in || !key_p)) return 2;
        if (!signing && !trust_p) return 2;
        uint8_t source[VN_MODULE_MAX_BYTES], msg[64];
        size_t len;
        if (read_bounded(in_p, source, sizeof(source), &len) != 0 || !len) return 1;
        size_t source_len = len;
        vn_module_commit(source, len, msg);
        uint8_t envelope[4 + SLH_PK_BYTES + SLH_SIG_BYTES];
        slh_pk_t pk;
        slh_sig_t sig;
        if (signing) {
            slh_sk_t sk;
            if (load_sk(&sk, key_p) != 0 || slh_sign(&sk, NULL, msg, sizeof(msg), &sig) != 0) return 1;
            sk_to_pk(&sk, &pk);
            memcpy(envelope, "VNM1", 4);
            memcpy(envelope + 4, pk.raw, SLH_PK_BYTES);
            memcpy(envelope + 4 + SLH_PK_BYTES, sig.raw, SLH_SIG_BYTES);
            FILE *f = fopen(rec_p, "wb");
            if (!f) return 1;
            int ok = fwrite(envelope, 1, sizeof(envelope), f) == sizeof(envelope);
            if (fclose(f) != 0 || !ok) return 1;
        } else {
            if (read_bounded(rec_p, envelope, sizeof(envelope), &len) != 0 || len != sizeof(envelope) ||
                memcmp(envelope, "VNM1", 4) != 0) return 1;
            memcpy(pk.raw, envelope + 4, SLH_PK_BYTES);
            memcpy(sig.raw, envelope + 4 + SLH_PK_BYTES, SLH_SIG_BYTES);
            pg_trustlist_t trust;
            if (pg_trust_load(&trust, trust_p) != 0 || !pg_trust_contains(&trust, &pk)) return 1;
        }
        if (!vn_module_verify(source, source_len, envelope, sizeof(envelope), &pk)) return 1;
        char hex[65];
        keccak_hex(pk.raw, SLH_PK_BYTES, hex);
        printf("{\"verified\":true,\"scheme\":\"SLH-DSA-SHAKE-128f\",\"pk\":\"%s\"}\n", hex);
        return 0;
    }
    if (strcmp(cmd, "selftest") == 0) {
        if (!opt_in) { fprintf(stderr, "Refusing to run without explicit --opt-in flag.\n"); return 2; }
        int rc = pg_selftest_all();
        if (rc != 0) fprintf(stderr, "[proofgrid] selftest FAILED at check %d\n", rc);
        return rc == 0 ? 0 : 1;
    }
    if (strcmp(cmd, "keygen") == 0 && key_p) {
        uint8_t sbytes[48]; derive_seed(seed, sbytes);
        slh_pk_t pk; slh_sk_t sk;
        slh_keygen(sbytes, &pk, &sk);
        if (save_sk(&sk, key_p) != 0) { perror("save_sk"); return 1; }
        char ph[65]; keccak_hex(pk.raw, SLH_PK_BYTES, ph);
        if (trust_p) {
            pg_trustlist_t t; if (pg_trust_load(&t, trust_p) != 0) pg_trust_init(&t);
            pg_trust_add(&t, &pk);
            if (pg_trust_save(&t, trust_p) != 0) { perror("trust_save"); return 1; }
        }
        printf("{\"ok\":true,\"scheme\":\"SLH-DSA-SHAKE-128f\",\"pk\":\"%s\",\"stateless\":true,\"remaining_sigs\":\"unlimited\"}\n", ph);
        return 0;
    }
    if (strcmp(cmd, "pubkey") == 0 && key_p) {
        slh_sk_t sk; slh_pk_t pk;
        if (load_sk(&sk, key_p) != 0) { perror("load_sk"); return 1; }
        sk_to_pk(&sk, &pk);
        char ph[65]; keccak_hex(pk.raw, SLH_PK_BYTES, ph);
        printf("{\"ok\":true,\"scheme\":\"SLH-DSA-SHAKE-128f\",\"pk\":\"%s\",\"stateless\":true}\n", ph);
        return 0;
    }
    if (strcmp(cmd, "emit-demo") == 0 && out_dir) {
        mkdir(out_dir, 0755);
        uint32_t A[16], B[16], X[16], Wp[16], Wm[16], T[16];
        for (int i = 0; i < 16; i++) {
            A[i] = (uint32_t)(i + 1); B[i] = (uint32_t)(17 - i);
            X[i] = (uint32_t)(i * 2 + 1); Wp[i] = (uint32_t)(i + 3); Wm[i] = (uint32_t)(i + 2); T[i] = (uint32_t)(i * 5);
        }
        pg_shard_t s; char p[256];
        pg_make_matmul_shard(&s, 100, 0, A, B);
        snprintf(p, sizeof(p), "%s/shard_0_matmul.shard", out_dir); pg_save_shard(&s, p);
        pg_make_mezo_shard(&s, 100, 1, X, Wp, Wm, T);
        snprintf(p, sizeof(p), "%s/shard_1_mezo.shard", out_dir); pg_save_shard(&s, p);
        const char *msg = "INFINITE-GENESIS community micro-shard compression benchmark. ";
        uint8_t raw[384]; for (size_t i = 0; i < sizeof(raw); i++) raw[i] = (uint8_t)msg[i % strlen(msg)];
        pg_make_compress_shard(&s, 100, 2, raw, sizeof(raw));
        snprintf(p, sizeof(p), "%s/shard_2_compress.shard", out_dir); pg_save_shard(&s, p);
        pg_make_sdf_shard(&s, 100, 3, 64, 64, 16, 16, 16, 16);
        snprintf(p, sizeof(p), "%s/shard_3_sdf.shard", out_dir); pg_save_shard(&s, p);
        printf("{\"ok\":true,\"job_id\":100,\"shards\":4,\"dir\":\"%s\"}\n", out_dir);
        return 0;
    }
    if (strcmp(cmd, "solve-shard") == 0 && key_p && in_p && out_p) {
        if (!opt_in) { fprintf(stderr, "Refusing to compute without explicit --opt-in flag.\n"); return 2; }
        slh_sk_t sk; pg_shard_t s; pg_receipt_t r;
        if (load_sk(&sk, key_p) != 0 || pg_load_shard(&s, in_p) != 0) return 1;
        pg_status_t st = pg_solve_shard(&s, &sk, &r);
        if (st != PG_OK || pg_save_receipt(&r, out_p) != 0) {
            fprintf(stderr, "solve failed: %s\n", pg_status_str(st)); return 1;
        }
        printf("{\"ok\":true,\"scheme\":\"SLH-DSA-SHAKE-128f\",\"kind\":\"%s\",\"shard_id\":%u,\"output_bytes\":%u,\"receipt_bytes\":%zu,\"remaining_sigs\":\"unlimited\"}\n",
               pg_kind_str(s.kind), s.shard_id, r.output_len, sizeof(r));
        return 0;
    }
    if (strcmp(cmd, "pack-evolve") == 0 && key_p && in_p && shard_p && rec_p) {
        if (!opt_in) { fprintf(stderr, "Refusing to sign without explicit --opt-in flag.\n"); return 2; }
        slh_sk_t sk;
        if (load_sk(&sk, key_p) != 0) { perror("load_sk"); return 1; }
        FILE *f = fopen(in_p, "rb");
        if (!f) { perror("open disc.bin"); return 1; }
        uint8_t hdr[8];
        if (fread(hdr, 1, 8, f) != 8 || memcmp(hdr, "EVDB", 4) != 0) {
            fclose(f); fprintf(stderr, "invalid discovery batch header\n"); return 1;
        }
        uint32_t count = ev_r32_le(hdr + 4);
        if (count == 0 || count > PG_MAX_EV_RECS) {
            fclose(f);
            printf("{\"ok\":false,\"reason\":\"empty_or_oversize\",\"count\":%u}\n", count);
            return count == 0 ? 3 : 1;
        }
        uint8_t buf[PG_MAX_EV_RECS * EV_REC_BYTES];
        if (fread(buf, EV_REC_BYTES, count, f) != count) {
            fclose(f); fprintf(stderr, "truncated discovery batch\n"); return 1;
        }
        fclose(f);
        pg_shard_t s; pg_receipt_t r;
        if (pg_make_evolve_shard(&s, job_id, shard_id, buf, count) != 0) return 1;
        pg_status_t st = pg_solve_shard(&s, &sk, &r);
        if (st != PG_OK || pg_save_shard(&s, shard_p) != 0 || pg_save_receipt(&r, rec_p) != 0) {
            fprintf(stderr, "pack-evolve failed: %s\n", pg_status_str(st)); return 1;
        }
        char ph[65]; keccak_hex(r.worker_pk.raw, SLH_PK_BYTES, ph);
        printf("{\"ok\":true,\"scheme\":\"SLH-DSA-SHAKE-128f\",\"pk\":\"%s\",\"job_id\":%u,\"shard_id\":%u,\"count\":%u,\"receipt_bytes\":%zu}\n",
               ph, job_id, shard_id, count, sizeof(r));
        return 0;
    }
    if (strcmp(cmd, "pack-dynamic") == 0 && key_p && in_p && shard_p && rec_p) {
        if (!opt_in) return 2;
        slh_sk_t sk;
        if (load_sk(&sk, key_p) != 0) return 1;
        FILE *f = fopen(in_p, "rb");
        if (!f) return 1;
        uint8_t payload[PG_MAX_PAYLOAD + 1];
        size_t len = fread(payload, 1, sizeof(payload), f);
        int ok = !ferror(f) && len <= PG_MAX_PAYLOAD;
        fclose(f);
        pg_shard_t shard;
        pg_receipt_t receipt;
        if (!ok || pg_make_dynamic_shard(&shard, job_id, shard_id, payload, (uint32_t)len) != 0 ||
            pg_solve_shard(&shard, &sk, &receipt) != PG_OK ||
            pg_save_shard(&shard, shard_p) != 0 || pg_save_receipt(&receipt, rec_p) != 0) return 1;
        return 0;
    }
    if (strcmp(cmd, "verify") == 0 && shard_p && rec_p) {
        pg_trustlist_t t; pg_trust_init(&t);
        int has_trust = 0;
        if (trust_p && pg_trust_load(&t, trust_p) == 0 && t.count > 0) has_trust = 1;
        if (!has_trust && !allow_self) {
            fprintf(stderr, "verify requires non-empty --trust or --allow-self-signed\n");
            return 2;
        }
        pg_shard_t s; pg_receipt_t r;
        if (pg_load_shard(&s, shard_p) != 0 || pg_load_receipt(&r, rec_p) != 0) return 1;
        /* Only allow self-signed mode for deterministically re-verified PG_EVOLVE_DISCOVERY */
        if ((!has_trust && !allow_self) || (trust_p && !has_trust) ||
            (!has_trust && s.kind != PG_EVOLVE_DISCOVERY && s.kind != PG_DYNAMIC_DISCOVERY)) {
            printf("{\"verified\":false,\"status\":\"TRUST_REQUIRED\",\"kind\":\"%s\",\"shard_id\":%u}\n",
                   pg_kind_str(s.kind), s.shard_id);
            return 1;
        }
        pg_status_t st = pg_verify_receipt(&s, &r, has_trust ? &t : NULL);
        if (st == PG_OK && s.kind == PG_DYNAMIC_DISCOVERY && in_p) {
            uint8_t report[16384], digest[32];
            FILE *f = fopen(in_p, "rb");
            if (!f) return 1;
            size_t len = fread(report, 1, sizeof(report), f);
            int ok = !ferror(f) && len < sizeof(report);
            fclose(f);
            if (!ok) return 1;
            sha3_256(report, len, digest);
            if (memcmp(digest, r.output + 8, 32) != 0) st = PG_ERR_INPUT_MISMATCH;
        }
        char ph[65]; keccak_hex(r.worker_pk.raw, SLH_PK_BYTES, ph);
        printf("{\"verified\":%s,\"status\":\"%s\",\"scheme\":\"SLH-DSA-SHAKE-128f\",\"kind\":\"%s\","
               "\"job_id\":%u,\"shard_id\":%u,\"pk\":\"%s\",\"trusted_peer\":%s",
               st == PG_OK ? "true" : "false", pg_status_str(st), pg_kind_str(s.kind),
               s.job_id, s.shard_id, ph,
               (has_trust && st == PG_OK) ? "true" : "false");
        if (st == PG_OK && s.kind == PG_EVOLVE_DISCOVERY) {
            printf(",\"discoveries\":");
            print_discoveries_json(r.output, r.output_len);
        }
        if (st == PG_OK && s.kind == PG_DYNAMIC_DISCOVERY) {
            char digest[65];
            keccak_hex(r.output + 8, 32, digest);
            printf(",\"payload_version\":2,\"report_sha3_256\":\"%s\"", digest);
        }
        printf("}\n");
        return st == PG_OK ? 0 : 1;
    }
    if (strcmp(cmd, "coordinator") == 0 && trust_p && shard_p && out_p && port > 0) {
        if (!opt_in) { fprintf(stderr, "Refusing to bind without --opt-in.\n"); return 2; }
        pg_trustlist_t t; pg_shard_t s; pg_receipt_t r;
        if (pg_trust_load(&t, trust_p) != 0 || pg_load_shard(&s, shard_p) != 0) return 1;
        int rc = pg_tcp_serve_one(bind_ip, port, &s, &t, &r, NULL);
        if (rc == PG_OK) pg_save_receipt(&r, out_p);
        printf("{\"status\":\"%s\"}\n", pg_status_str((pg_status_t)rc));
        return rc == PG_OK ? 0 : 1;
    }
    if (strcmp(cmd, "worker") == 0 && conn_ip && port > 0 && key_p) {
        if (!opt_in) { fprintf(stderr, "Refusing to connect without --opt-in.\n"); return 2; }
        slh_sk_t sk; if (load_sk(&sk, key_p) != 0) return 1;
        int rc = pg_tcp_worker_once(conn_ip, port, &sk);
        printf("{\"status\":\"%s\"}\n", pg_status_str((pg_status_t)rc));
        return rc == PG_OK ? 0 : 1;
    }
    usage();
    return 2;
}
