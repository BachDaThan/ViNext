#ifndef GENESIS_PROOFGRID_PROTO_H
#define GENESIS_PROOFGRID_PROTO_H

#include "../security/security.h"
#include <stddef.h>
#include <stdint.h>

#define PG_SHARD_MAGIC   0x44524750u /* "PGRD" */
#define PG_RECEIPT_MAGIC 0x54434750u /* "PGCT" */
#define PG_PROTO_VERSION 2u          /* v2: stateless FIPS 205 SLH-DSA-SHAKE-128f */
#define PG_MOD           1000000007u
#define PG_MAX_PAYLOAD   1024
#define PG_MAX_OUTPUT    2048
#define PG_MAX_TRUSTED   32
#define PG_SDF_SPOT_K    32
#define PG_FREIVALDS_R   64
#define PG_DYNAMIC_HEADER 40u /* DYN2, count:u32le, report SHA3-256 */
#define PG_DYNAMIC_RECORD 14u /* id:u64le, family, niche, solves, length, packed ops:u16le */
#define PG_DYNAMIC_LIMIT 64u
#define PG_MAX_EV_RECS   16          /* 4 + 16*48 = 772 B <= PG_MAX_PAYLOAD */

typedef enum {
    PG_MATMUL_MOD       = 1, /* A[4x4] * B[4x4] mod PG_MOD -> Freivalds verified */
    PG_AI_MEZO_SLICE    = 2, /* X[4x4] * Wp/Wm[4x4] mod PG_MOD + two-point loss -> Freivalds verified */
    PG_COMPRESS_CHUNK   = 3, /* Raw chunk -> LZ77+rANS -> lossless decompress + SHA3 verified */
    PG_SDF_TILE         = 4, /* 3D SDF tile (tw*th <= 256) -> Fiat-Shamir spot-check verified */
    PG_EVOLVE_DISCOVERY = 5, /* Verified SOAR / Novelty Search bytecode batch -> deterministic re-exec */
    PG_SKILL_BUNDLE     = 6, /* ViNext v5.0: Swarm skill bundle (SKILL.md + quantized MeZO weights) */
    PG_DISPLAY_TILE     = 7, /* ViNext v6.0: Hybrid Swarm Display Offload XOR-delta compressed tile */
    PG_MATTER_PLAN      = 8, /* ViNext v8.0: Programmable Matter catom swarm pose plan + SHA3 digest */
    PG_DYNAMIC_DISCOVERY = 9 /* DYN2 exhaustive dynamic curriculum */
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
    uint32_t  magic;
    uint32_t  version;
    uint32_t  kind;
    uint32_t  job_id;
    uint32_t  shard_id;
    uint32_t  output_len;
    uint8_t   input_hash[32];
    uint8_t   commit[32];          /* SHA3-256(job_id || shard_id || kind || input_hash || output) */
    slh_pk_t  worker_pk;           /* FIPS 205 SLH-DSA-SHAKE-128f public key (32 B) */
    slh_sig_t sig;                 /* FIPS 205 SLH-DSA-SHAKE-128f stateless signature (17,088 B) */
    uint8_t   output[PG_MAX_OUTPUT];
} pg_receipt_t;

typedef struct {
    slh_pk_t pk;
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
int  pg_make_dynamic_shard(pg_shard_t *s, uint32_t job_id, uint32_t shard_id,
                           const uint8_t *payload, uint32_t len);
int  pg_make_evolve_shard(pg_shard_t *s, uint32_t job_id, uint32_t shard_id,
                          const uint8_t *packed_recs, uint32_t count);

/* ViNext v5.0 — Swarm Cognitive Mesh: SLH-DSA-signed SKILL.md + MeZO weight bundle */
#define PG_SKILL_MAX_WEIGHTS 256
#define PG_SKILL_MAX_MD      256
typedef struct {
    char     name[64];
    char     skill_md[PG_SKILL_MAX_MD + 1];
    uint32_t n_weights;
    uint32_t loss_q16; /* observed validation loss * 65536 (lower = higher FedAvg weight) */
    int16_t  weights_q10[PG_SKILL_MAX_WEIGHTS];
    uint8_t  body_sha3[32];
} pg_skill_bundle_t;

int  pg_make_skill_shard(pg_shard_t *s, uint32_t job_id, uint32_t shard_id,
                         const pg_skill_bundle_t *b);
int  pg_make_display_tile_shard(pg_shard_t *s, uint32_t job_id, uint32_t shard_id,
                                uint16_t tx, uint16_t ty, uint16_t raw_len,
                                const uint8_t *comp_delta, uint16_t comp_len);
int  pg_make_matter_plan_shard(pg_shard_t *s, uint32_t job_id, uint32_t shard_id,
                               uint16_t catom_count, uint16_t shape_id,
                               uint32_t mean_err_um, uint32_t thermal_q16,
                               const int16_t *xyz_mm, size_t n_coords);
int  pg_parse_skill_bundle(const uint8_t *buf, uint32_t len, pg_skill_bundle_t *out);
int  pg_mesh_fedavg_weights(const pg_skill_bundle_t *bundles, size_t count,
                            int16_t *out_q10, uint32_t *out_loss_q16);

/* Stateless solver & strict verifier (worker_key is const — unlimited signatures) */
pg_status_t pg_solve_shard(const pg_shard_t *s, const slh_sk_t *worker_key, pg_receipt_t *r);
pg_status_t pg_verify_receipt(const pg_shard_t *s, const pg_receipt_t *r, const pg_trustlist_t *trust);
const char *pg_status_str(pg_status_t st);
const char *pg_kind_str(uint32_t kind);

/* Trustlist & portable file I/O */
void pg_trust_init(pg_trustlist_t *t);
int  pg_trust_add(pg_trustlist_t *t, const slh_pk_t *pk);
int  pg_trust_contains(const pg_trustlist_t *t, const slh_pk_t *pk);
int  pg_trust_save(const pg_trustlist_t *t, const char *path);
int  pg_trust_load(pg_trustlist_t *t, const char *path);
int  pg_save_shard(const pg_shard_t *s, const char *path);
int  pg_load_shard(pg_shard_t *s, const char *path);
int  pg_save_receipt(const pg_receipt_t *r, const char *path);
int  pg_load_receipt(pg_receipt_t *r, const char *path);

/* Opt-in TCP coordinator / worker (explicit endpoint only, never scans networks) */
int pg_tcp_serve_one(const char *bind_ip, int port, const pg_shard_t *s,
                     const pg_trustlist_t *trust, pg_receipt_t *out_r, int *bound_port_out);
int pg_tcp_worker_once(const char *host_ip, int port, const slh_sk_t *worker_key);
int pg_selftest_all(void);

#endif
