/*
 * build/proofgrid_node — Opt-In Stateless Micro-Sharding CLI (Coordinator & Worker)
 * Strictly opt-in: never scans networks, never connects without explicit host:port.
 */
#include "proofgrid_proto.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static int save_key(const xmss_key_t *k, const char *path) {
    FILE *f = fopen(path, "wb"); if (!f) return -1;
    int ok = fwrite(k, sizeof(*k), 1, f) == 1; fclose(f); return ok ? 0 : -1;
}
static int load_key(xmss_key_t *k, const char *path) {
    FILE *f = fopen(path, "rb"); if (!f) return -1;
    int ok = fread(k, sizeof(*k), 1, f) == 1; fclose(f); return ok ? 0 : -1;
}

static void derive_seed(const char *label, uint8_t sk[32], uint8_t ps[32]) {
    uint8_t h[64];
    sha3_512((const uint8_t *)label, strlen(label), h);
    memcpy(sk, h, 32);
    memcpy(ps, h + 32, 32);
}

static void usage(void) {
    fprintf(stderr,
        "Usage: proofgrid_node <command> [options]\n"
        "Commands (opt-in only; never scans networks):\n"
        "  keygen       --seed <str> --out-key <file> [--append-trust <trustfile>]\n"
        "  emit-demo    --out-dir <dir>\n"
        "  solve-shard  --opt-in --key <file> --in <shard> --out <receipt>\n"
        "  verify       --trust <trustfile> --shard <shard> --receipt <receipt>\n"
        "  coordinator  --opt-in [--bind 127.0.0.1] --port <p> --trust <trust> --shard <s.shard> --out <r.receipt>\n"
        "  worker       --opt-in --connect <ip> --port <p> --key <file>\n"
        "  selftest     --opt-in\n");
}

int main(int argc, char **argv) {
    if (argc < 2) { usage(); return 2; }
    const char *cmd = argv[1];
    int opt_in = 0, port = 0;
    const char *seed = "default-node", *key_p = NULL, *trust_p = NULL;
    const char *in_p = NULL, *out_p = NULL, *out_dir = NULL, *shard_p = NULL, *rec_p = NULL;
    const char *bind_ip = "127.0.0.1", *conn_ip = NULL;

    for (int i = 2; i < argc; i++) {
        if (strcmp(argv[i], "--opt-in") == 0) opt_in = 1;
        else if (strcmp(argv[i], "--seed") == 0 && i + 1 < argc) seed = argv[++i];
        else if (strcmp(argv[i], "--key") == 0 && i + 1 < argc) key_p = argv[++i];
        else if (strcmp(argv[i], "--out-key") == 0 && i + 1 < argc) key_p = argv[++i];
        else if ((strcmp(argv[i], "--trust") == 0 || strcmp(argv[i], "--append-trust") == 0) && i + 1 < argc) trust_p = argv[++i];
        else if (strcmp(argv[i], "--in") == 0 && i + 1 < argc) in_p = argv[++i];
        else if (strcmp(argv[i], "--out") == 0 && i + 1 < argc) out_p = argv[++i];
        else if (strcmp(argv[i], "--out-dir") == 0 && i + 1 < argc) out_dir = argv[++i];
        else if (strcmp(argv[i], "--shard") == 0 && i + 1 < argc) shard_p = argv[++i];
        else if (strcmp(argv[i], "--receipt") == 0 && i + 1 < argc) rec_p = argv[++i];
        else if (strcmp(argv[i], "--bind") == 0 && i + 1 < argc) bind_ip = argv[++i];
        else if (strcmp(argv[i], "--connect") == 0 && i + 1 < argc) conn_ip = argv[++i];
        else if (strcmp(argv[i], "--port") == 0 && i + 1 < argc) port = atoi(argv[++i]);
    }

    if (strcmp(cmd, "selftest") == 0) {
        if (!opt_in) { fprintf(stderr, "Refusing to run without explicit --opt-in flag.\n"); return 2; }
        int rc = pg_selftest_all();
        if (rc != 0) fprintf(stderr, "[proofgrid] selftest FAILED at check %d\n", rc);
        return rc == 0 ? 0 : 1;
    }
    if (strcmp(cmd, "keygen") == 0 && key_p) {
        uint8_t sk[32], ps[32]; derive_seed(seed, sk, ps);
        xmss_key_t k; xmss_keygen(sk, ps, &k);
        if (save_key(&k, key_p) != 0) { perror("save_key"); return 1; }
        char rh[65]; keccak_hex(k.root, 32, rh);
        if (trust_p) {
            pg_trustlist_t t; if (pg_trust_load(&t, trust_p) != 0) pg_trust_init(&t);
            pg_trust_add(&t, k.root, k.pub_seed);
            if (pg_trust_save(&t, trust_p) != 0) { perror("trust_save"); return 1; }
        }
        printf("{\"ok\":true,\"root\":\"%s\",\"remaining_sigs\":%d}\n", rh, XMSS_LEAVES);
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
        xmss_key_t k; pg_shard_t s; pg_receipt_t r;
        if (load_key(&k, key_p) != 0 || pg_load_shard(&s, in_p) != 0) return 1;
        pg_status_t st = pg_solve_shard(&s, &k, &r);
        if (st != PG_OK || save_key(&k, key_p) != 0 || pg_save_receipt(&r, out_p) != 0) {
            fprintf(stderr, "solve failed: %s\n", pg_status_str(st)); return 1;
        }
        printf("{\"ok\":true,\"kind\":\"%s\",\"shard_id\":%u,\"output_bytes\":%u,\"remaining_sigs\":%u}\n",
               pg_kind_str(s.kind), s.shard_id, r.output_len, XMSS_LEAVES - k.next_idx);
        return 0;
    }
    if (strcmp(cmd, "verify") == 0 && trust_p && shard_p && rec_p) {
        pg_trustlist_t t; pg_shard_t s; pg_receipt_t r;
        if (pg_trust_load(&t, trust_p) != 0 || pg_load_shard(&s, shard_p) != 0 || pg_load_receipt(&r, rec_p) != 0) return 1;
        pg_status_t st = pg_verify_receipt(&s, &r, &t);
        printf("{\"verified\":%s,\"status\":\"%s\",\"kind\":\"%s\",\"shard_id\":%u}\n",
               st == PG_OK ? "true" : "false", pg_status_str(st), pg_kind_str(s.kind), s.shard_id);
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
        xmss_key_t k; if (load_key(&k, key_p) != 0) return 1;
        int rc = pg_tcp_worker_once(conn_ip, port, &k);
        save_key(&k, key_p);
        printf("{\"status\":\"%s\"}\n", pg_status_str((pg_status_t)rc));
        return rc == PG_OK ? 0 : 1;
    }
    usage();
    return 2;
}
