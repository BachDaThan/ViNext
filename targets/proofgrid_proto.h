#ifndef GENESIS_PROOFGRID_PROTO_H
#define GENESIS_PROOFGRID_PROTO_H

#include "../security/security.h"
#include <stddef.h>
#include <stdint.h>

#define PG_SHARD_MAGIC   0x44524750u /* "PGRD" */
#define PG_RECEIPT_MAGIC 0x54434750u /* "PGCT" */
#define PG_PROTO_VERSION 1u
#define PG_MOD           1000000007u
#define PG_MAX_PAYLOAD   1024
#define PG_MAX_OUTPUT    2048
#define PG_MAX_TRUSTED   32
#define PG_SDF_SPOT_K    32
#define PG_FREIVALDS_R   64

typedef enum {
    PG_MATMUL_MOD     = 1, /* A[4x4] * B[4x4] mod PG_MOD -> Freivalds verified */
    PG_AI_MEZO_SLICE  = 2, /* X[4x4] * Wp/Wm[4x4] mod PG_MOD + two-point loss -> Freivalds verified */
    PG_COMPRESS_CHUNK = 3, /* Raw chunk -> LZ77+rANS -> lossless decompress + SHA3 verified */
    PG_SDF_TILE       = 4  /* 3D SDF tile (tw*th <= 256) -> Fiat-Shamir spot-check verified */
} pg_kind_t;

typedef enum {
    PG_OK = 0,
    PG_ERR_IO = -1,
    PG_ERR_FORMAT = -2,
    PG_ERR_UNTRUSTED = -3,
    PG_ERR_BAD_SIG = -4,
    PG_ERR_BAD_COMMIT = -5,
    PG_ERR_INPUT_MISMATCH = -6,
    PG_ERR_BAD_PROOF = -7
} pg_status_t;

typedef struct {
    uint32_t magic;
    uint32_t version;
    uint32_t kind;
    uint32_t job_id;
    uint32_t shard_id;
    uint32_t payload_len;
    uint8_t  input_hash[32];
    uint8_t  payload[PG_MAX_PAYLOAD];
} pg_shard_t;

typedef struct {
    uint32_t   magic;
    uint32_t   version;
    uint32_t   kind;
    uint32_t   job_id;
    uint32_t   shard_id;
    uint32_t   output_len;
    uint8_t    input_hash[32];
    uint8_t    commit[32];          /* SHA3-256(job_id || shard_id || kind || input_hash || output) */
    uint8_t    worker_root[32];
    uint8_t    worker_pub_seed[32];
    xmss_sig_t sig;
    uint8_t    output[PG_MAX_OUTPUT];
} pg_receipt_t;

typedef struct {
    uint8_t root[32];
    uint8_t pub_seed[32];
} pg_trusted_peer_t;

typedef struct {
    pg_trusted_peer_t peers[PG_MAX_TRUSTED];
    int               count;
} pg_trustlist_t;

/* Shard builders */
void pg_make_matmul_shard(pg_shard_t *s, uint32_t job_id, uint32_t shard_id,
                          const uint32_t A[16], const uint32_t B[16]);
void pg_make_mezo_shard(pg_shard_t *s, uint32_t job_id, uint32_t shard_id,
                        const uint32_t X[16], const uint32_t Wp[16], const uint32_t Wm[16],
                        const uint32_t Y_tgt[16]);
int  pg_make_compress_shard(pg_shard_t *s, uint32_t job_id, uint32_t shard_id,
                            const uint8_t *raw, size_t len);
int  pg_make_sdf_shard(pg_shard_t *s, uint32_t job_id, uint32_t shard_id,
                       uint32_t img_w, uint32_t img_h,
                       uint32_t x0, uint32_t y0, uint32_t tw, uint32_t th);

/* Stateless solver & strict verifier */
pg_status_t pg_solve_shard(const pg_shard_t *s, xmss_key_t *worker_key, pg_receipt_t *r);
pg_status_t pg_verify_receipt(const pg_shard_t *s, const pg_receipt_t *r, const pg_trustlist_t *trust);
const char *pg_status_str(pg_status_t st);
const char *pg_kind_str(uint32_t kind);

/* Trustlist & portable file I/O */
void pg_trust_init(pg_trustlist_t *t);
int  pg_trust_add(pg_trustlist_t *t, const uint8_t root[32], const uint8_t pub_seed[32]);
int  pg_trust_save(const pg_trustlist_t *t, const char *path);
int  pg_trust_load(pg_trustlist_t *t, const char *path);
int  pg_save_shard(const pg_shard_t *s, const char *path);
int  pg_load_shard(pg_shard_t *s, const char *path);
int  pg_save_receipt(const pg_receipt_t *r, const char *path);
int  pg_load_receipt(pg_receipt_t *r, const char *path);

/* Opt-in TCP coordinator / worker (explicit endpoint only, never scans networks) */
int pg_tcp_serve_one(const char *bind_ip, int port, const pg_shard_t *s,
                     const pg_trustlist_t *trust, pg_receipt_t *out_r, int *bound_port_out);
int pg_tcp_worker_once(const char *host_ip, int port, xmss_key_t *worker_key);
int pg_selftest_all(void);

#endif
