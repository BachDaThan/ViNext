/*
 * ProofGrid Local-Loopback Worker (127.0.0.1 opt-in only — zero external scanning)
 * Verifies every shard result with Freivalds' algorithm (2^-k soundness) +
 * Merkle commitment + XMSS post-quantum signature BEFORE merging.
 */
#define _POSIX_C_SOURCE 200809L
#include "targets.h"
#include "../security/security.h"
#include <arpa/inet.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static uint64_t pg_rng(uint64_t *s) {
    uint64_t z = (*s += 0x9e3779b97f4a7c15ULL);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    return z ^ (z >> 31);
}

int freivalds_verify_mod(const uint32_t *A, const uint32_t *B, const uint32_t *C,
                         int n, uint32_t mod, int rounds, uint64_t seed) {
    uint32_t *r = (uint32_t *)malloc((size_t)n * sizeof(uint32_t));
    uint32_t *br = (uint32_t *)malloc((size_t)n * sizeof(uint32_t));
    uint32_t *abr = (uint32_t *)malloc((size_t)n * sizeof(uint32_t));
    uint32_t *cr = (uint32_t *)malloc((size_t)n * sizeof(uint32_t));
    if (!r || !br || !abr || !cr) { free(r); free(br); free(abr); free(cr); return 0; }
    uint64_t st = seed;
    int ok = 1;
    for (int rd = 0; rd < rounds && ok; rd++) {
        for (int i = 0; i < n; i++) r[i] = (uint32_t)(pg_rng(&st) & 1u);
        for (int i = 0; i < n; i++) {
            uint64_t sb = 0, sc = 0;
            for (int j = 0; j < n; j++) {
                if (r[j]) { sb += B[i * n + j]; sc += C[i * n + j]; }
            }
            br[i] = (uint32_t)(sb % mod);
            cr[i] = (uint32_t)(sc % mod);
        }
        for (int i = 0; i < n; i++) {
            uint64_t sa = 0;
            for (int j = 0; j < n; j++) sa += (uint64_t)A[i * n + j] * br[j];
            abr[i] = (uint32_t)(sa % mod);
            if (abr[i] != cr[i]) { ok = 0; break; }
        }
    }
    free(r); free(br); free(abr); free(cr);
    return ok;
}

typedef struct {
    uint32_t   shard_id;
    uint32_t   A[16];
    uint32_t   B[16];
    uint32_t   C[16];
    uint8_t    commit[32];
    xmss_sig_t sig;
} shard_packet_t;

typedef struct {
    int        port;
    xmss_key_t key;
} worker_arg_t;

static int recv_exact(int fd, void *buf, size_t n) {
    uint8_t *p = (uint8_t *)buf;
    size_t got = 0;
    while (got < n) {
        ssize_t r = recv(fd, p + got, n - got, 0);
        if (r <= 0) return -1;
        got += (size_t)r;
    }
    return 0;
}

static int send_exact(int fd, const void *buf, size_t n) {
    const uint8_t *p = (const uint8_t *)buf;
    size_t sent = 0;
    while (sent < n) {
        ssize_t r = send(fd, p + sent, n - sent, 0);
        if (r <= 0) return -1;
        sent += (size_t)r;
    }
    return 0;
}

static void *worker_fn(void *arg) {
    worker_arg_t *wa = (worker_arg_t *)arg;
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return NULL;
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons((uint16_t)wa->port);
    inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);
    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) == 0) {
        shard_packet_t pkt;
        if (recv_exact(fd, &pkt, sizeof(pkt)) == 0) {
            const uint32_t MOD = 1000000007u;
            for (int i = 0; i < 4; i++)
                for (int j = 0; j < 4; j++) {
                    uint64_t s = 0;
                    for (int k = 0; k < 4; k++) s += (uint64_t)pkt.A[i * 4 + k] * pkt.B[k * 4 + j];
                    pkt.C[i * 4 + j] = (uint32_t)(s % MOD);
                }
            sha3_256((const uint8_t *)pkt.C, sizeof(pkt.C), pkt.commit);
            xmss_sign(&wa->key, pkt.commit, 32, &pkt.sig);
            send_exact(fd, &pkt, sizeof(pkt));
        }
    }
    close(fd);
    return NULL;
}

int proofgrid_local_tcp_test(void) {
    int srv = socket(AF_INET, SOCK_STREAM, 0);
    if (srv < 0) return -1;
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = 0; /* ephemeral port */
    inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);
    if (bind(srv, (struct sockaddr *)&addr, sizeof(addr)) != 0 || listen(srv, 4) != 0) {
        close(srv); return -1;
    }
    socklen_t alen = sizeof(addr);
    if (getsockname(srv, (struct sockaddr *)&addr, &alen) != 0) { close(srv); return -1; }
    int port = ntohs(addr.sin_port);

    uint8_t sk[32], ps[32];
    for (int i = 0; i < 32; i++) { sk[i] = (uint8_t)(i + 5); ps[i] = (uint8_t)(i + 55); }
    worker_arg_t wa;
    wa.port = port;
    xmss_keygen(sk, ps, &wa.key);
    uint8_t trusted_root[32], trusted_ps[32];
    memcpy(trusted_root, wa.key.root, 32);
    memcpy(trusted_ps, wa.key.pub_seed, 32);

    pthread_t th;
    if (pthread_create(&th, NULL, worker_fn, &wa) != 0) { close(srv); return -1; }
    int cli = accept(srv, NULL, NULL);
    int ok = 0;
    if (cli >= 0) {
        shard_packet_t pkt;
        memset(&pkt, 0, sizeof(pkt));
        pkt.shard_id = 1;
        for (int i = 0; i < 16; i++) { pkt.A[i] = (uint32_t)(i + 1); pkt.B[i] = (uint32_t)(16 - i); }
        if (send_exact(cli, &pkt, sizeof(pkt)) == 0 && recv_exact(cli, &pkt, sizeof(pkt)) == 0) {
            uint8_t chk[32];
            sha3_256((const uint8_t *)pkt.C, sizeof(pkt.C), chk);
            int sig_ok = memcmp(chk, pkt.commit, 32) == 0 &&
                         xmss_verify(trusted_root, trusted_ps, pkt.commit, 32, &pkt.sig);
            int math_ok = freivalds_verify_mod(pkt.A, pkt.B, pkt.C, 4, 1000000007u, 64, 9001);
            /* Confirm tampering is caught */
            pkt.C[0] ^= 1u;
            int tamper_caught = !freivalds_verify_mod(pkt.A, pkt.B, pkt.C, 4, 1000000007u, 64, 9001);
            ok = sig_ok && math_ok && tamper_caught && (sizeof(pkt.sig) < 100 * 1024);
        }
        close(cli);
    }
    pthread_join(th, NULL);
    close(srv);
    return ok ? 0 : -1;
}

typedef struct { uint32_t start, end; void (*k)(uint32_t, void *); void *ctx; } disp_t;
static void *disp_worker(void *a) {
    disp_t *d = (disp_t *)a;
    for (uint32_t i = d->start; i < d->end; i++) d->k(i, d->ctx);
    return NULL;
}
void cpu_compute_dispatch(uint32_t workgroups, void (*kernel)(uint32_t gid, void *ctx), void *ctx) {
    enum { NT = 4 };
    pthread_t th[NT]; disp_t ds[NT];
    uint32_t chunk = (workgroups + NT - 1) / NT;
    int launched = 0;
    for (int t = 0; t < NT; t++) {
        ds[t].start = (uint32_t)t * chunk;
        ds[t].end = ds[t].start + chunk;
        if (ds[t].end > workgroups) ds[t].end = workgroups;
        ds[t].k = kernel; ds[t].ctx = ctx;
        if (ds[t].start < ds[t].end && pthread_create(&th[launched], NULL, disp_worker, &ds[t]) == 0) {
            launched++;
        }
    }
    for (int t = 0; t < launched; t++) pthread_join(th[t], NULL);
}
