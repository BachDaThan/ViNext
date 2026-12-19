#ifndef VINEXT_HDC_MEMORY_H
#define VINEXT_HDC_MEMORY_H

#include "ai_train.h"
#include <stddef.h>
#include <stdint.h>

#define HDCMEM_MAGIC       0x42444648u /* "HFDB" — semantic vector record */
#define HDCMEM_CAUSAL_MAGIC 0x4c434648u /* "HFCL" — causal actor log record */
#define HDCMEM_MAX_TEXT    512
#define HDCMEM_MAX_PAYLOAD 512
#define HDCMEM_MAX_PROFILE_MATCHES 32u
#define HDCMEM_SESSION_PROFILE_MAX_BYTES 176u
#define HDCMEM_SPEAKER_ID_MAX 63u

typedef enum {
    MEM_FACT = 1,
    MEM_USER = 2,
    MEM_ASSISTANT = 3,
    MEM_PREF = 4,
    MEM_KG_TRIPLE = 5,
    MEM_DGM_NODE = 6,
    MEM_SKILL_SEED = 7,
    MEM_SPEAKER_PROFILE = 8,
    MEM_AUDIO_OUTPUT_PROFILE = 9,
    MEM_SESSION_PROFILE = 10,
    MEM_MACRO_NODE = 11,
    MEM_GUILD_LEDGER = 12,
    MEM_TOMBSTONE = 0xff
} hdcmem_kind_t;

typedef struct {
    uint32_t  id;
    uint64_t  timestamp;
    uint8_t   kind;
    uint8_t   deleted;
    uint16_t  text_len;
    hdc_vec_t vec;
    char      text[HDCMEM_MAX_TEXT];
} hdcmem_entry_t;

typedef struct {
    char            path[512];
    hdcmem_entry_t *entries;
    size_t          count;
    size_t          cap;
    uint32_t        next_id;
    size_t          corrupt_tail_skipped;
    char            active_session_id[96];
    uint64_t        active_session_hash;
    uint8_t         active_session_valid;
} hdcmem_db_t;

typedef struct {
    size_t index;
    int    hamming_dist;
    float  similarity; /* 1.0 - dist / 2048.0 */
} hdcmem_hit_t;

void   hdc_encode_text_utf8(const char *utf8, hdc_vec_t *out);

int    hdcmem_open(hdcmem_db_t *db, const char *path);
void   hdcmem_close(hdcmem_db_t *db);
int    hdcmem_remember(hdcmem_db_t *db, uint8_t kind, const char *utf8_text, uint32_t *id_out);
int    hdcmem_forget(hdcmem_db_t *db, uint32_t id);
size_t hdcmem_recall(const hdcmem_db_t *db, const char *query, size_t top_k, hdcmem_hit_t *hits);
int    hdcmem_compact(hdcmem_db_t *db);
size_t hdcmem_format_context(const hdcmem_db_t *db, const char *query, size_t top_k, char *out, size_t cap);

/* Immutable DAG store in a dedicated FlashDB v2 file. Single writer only.
 * References 0..3 denote primitives; references >=5 denote record ID + 4.
 * Reference 4 is invalid. Partial/corrupt tail records block appends. */
#define HDCMEM_MACRO_PRIMITIVES 4u
typedef struct { uint32_t left, right; } hdcmem_macro_t;
int hdcmem_macro_count(const char *path, uint32_t *count);
int hdcmem_macro_intern(const char *path, hdcmem_macro_t node, uint32_t *id_out);
int hdcmem_macro_read(const char *path, uint32_t id, hdcmem_macro_t *out);
int hdcmem_macro_append(const char *path, hdcmem_macro_t node, uint32_t *id_out);

/* Caller-owned hot pages. Use one zero-initialized cache per immutable log. */
#define HDCMEM_MACRO_CACHE_PAGES 16u
typedef struct {
    struct { uint32_t id, utility; hdcmem_macro_t node; } pages[HDCMEM_MACRO_CACHE_PAGES];
} hdcmem_macro_cache_t;
int hdcmem_macro_page(hdcmem_macro_cache_t *cache, const char *path, uint32_t id,
                      hdcmem_macro_t *out);

/* Voice/device identity: normalized 32-band spectral features (bounded to a
 * central 1024-sample window) are projected to a 2048-bit HDC vector. Enrollment
 * is explicit; matching returns 1 only at >=0.70 similarity, 0 if unrecognized,
 * and -1 on invalid input. FlashDB profile scans are bounded to 32 recent entries. */
typedef enum {
    HDCMEM_AUDIO_OUTPUT_UNKNOWN = 0,
    HDCMEM_AUDIO_OUTPUT_SPEAKER = 1,
    HDCMEM_AUDIO_OUTPUT_WIRED_DAC = 2,
    HDCMEM_AUDIO_OUTPUT_BLUETOOTH = 3,
    HDCMEM_AUDIO_OUTPUT_LE_AUDIO = 4
} hdcmem_audio_output_kind_t;

int hdcmem_spectral_fingerprint_pcm(const int16_t *pcm, size_t samples, uint32_t sample_rate,
                                    hdc_vec_t *fingerprint_out);
int hdcmem_speaker_enroll(hdcmem_db_t *db, const char *speaker_id,
                          const int16_t *pcm, size_t samples, uint32_t sample_rate,
                          uint32_t *record_id_out);
int hdcmem_speaker_match_pcm(const hdcmem_db_t *db, const int16_t *pcm, size_t samples,
                             uint32_t sample_rate, char *speaker_id_out, size_t id_cap,
                             float *similarity_out, int *distance_out);
int hdcmem_audio_output_enroll(hdcmem_db_t *db, hdcmem_audio_output_kind_t kind,
                               const char *device_id, const int16_t *calibration_pcm,
                               size_t samples, uint32_t sample_rate, uint32_t *record_id_out);
int hdcmem_audio_output_match_pcm(const hdcmem_db_t *db, const int16_t *calibration_pcm,
                                  size_t samples, uint32_t sample_rate,
                                  hdcmem_audio_output_kind_t *kind_out,
                                  char *device_id_out, size_t id_cap,
                                  float *similarity_out, int *distance_out);

/* Session-scoped HDC FlashDB v2 profiles. IDs are 1-95 ASCII letters/digits or
 * '.', '_', '-', '/'. A transition saves outgoing state and restores by exact ID;
 * context_reset=1 means first visit and caller must clear contextual state. */
uint64_t hdcmem_session_hash(const char *session_id);
int hdcmem_session_switch(hdcmem_db_t *db, const char *session_id,
                          const void *outgoing_profile, uint16_t outgoing_len,
                          void *restored_profile, uint16_t restored_cap,
                          uint16_t *restored_len_out, int *context_reset_out);

/* ViNext v4.0 — Immortal Causal Actors (HFCL append-only log in HDC FlashDB v2) */
typedef enum {
    ACT_SPAWN      = 1,
    ACT_MSG        = 2,
    ACT_STATE      = 3,
    ACT_CHECKPOINT = 4,
    ACT_HEAL       = 5,
    ACT_SYNC       = 6,
    ACT_SKILL      = 7,
    ACT_DGM        = 8,
    ACT_OTA        = 9,
    ACT_PARTITION  = 10
} vn_actor_ev_kind_t;

typedef struct {
    uint8_t  actor_id[16];
    uint8_t  device_id[16];
    uint64_t seq;
    uint64_t lamport;
    uint8_t  parent_hash[32];
    uint8_t  event_hash[32];
    uint8_t  kind;
    uint16_t payload_len;
    uint8_t  payload[HDCMEM_MAX_PAYLOAD];
} vn_causal_event_t;

typedef struct {
    char               path[512];
    vn_causal_event_t *events;
    size_t             count;
    size_t             cap;
    uint64_t           max_lamport;
    size_t             corrupt_tail_skipped;
} vn_causal_log_t;

void hdcmem_derive_id16(const char *seed, uint8_t out_id[16]);
int  hdcmem_causal_open(vn_causal_log_t *log, const char *path);
void hdcmem_causal_close(vn_causal_log_t *log);
int  hdcmem_causal_append(vn_causal_log_t *log, const uint8_t actor_id[16],
                          const uint8_t device_id[16], uint8_t kind,
                          const void *payload, uint16_t payload_len,
                          vn_causal_event_t *ev_out);
int  hdcmem_causal_verify_chain(const vn_causal_log_t *log, size_t *bad_idx_out);
/* Replay latest valid state (or from_checkpoint=1 -> latest ACT_CHECKPOINT) */
int  hdcmem_causal_replay(const vn_causal_log_t *log, const uint8_t actor_id[16],
                          int from_checkpoint, uint8_t *out_payload, uint16_t cap,
                          uint16_t *len_out, uint64_t *lamport_out);
/* Idempotent multi-device merge ordered by (lamport, actor_id, seq) */
int hdcmem_causal_merge_sync(vn_causal_log_t *dst, const vn_causal_log_t *remote,
                              size_t *added_out);

/* ViNext v5.0 — Knowledge Graph on HDC FlashDB v2 (role-bound triples + 2-hop BFS) */
typedef struct {
    char  subj[96];
    char  pred[64];
    char  obj[96];
    char  meta[192];
    int   hop;
    float score;
} hdcmem_kg_hit_t;

int    hdcmem_kg_add(hdcmem_db_t *db, const char *subj, const char *pred,
                     const char *obj, const char *meta, uint32_t *id_out);
size_t hdcmem_kg_query(const hdcmem_db_t *db, const char *query, int max_hops,
                       size_t top_k, hdcmem_kg_hit_t *hits);

/* HFS1 FlashDB checkpoint record. The caller fills the payload in place.
 * CRC and SHA3 detect corruption; they do not authenticate an untrusted writer. */
enum { HDC_SNAPSHOT_HEADER = 16, HDC_SNAPSHOT_OVERHEAD = 52, HDC_SNAPSHOT_LIMIT = 8191 };
enum { HDC_SNAPSHOT_SOPH = 1, HDC_SNAPSHOT_CATOMS = 2 };
typedef struct {
    const uint8_t *payload;
    uint32_t generation;
    uint16_t size;
    uint8_t kind;
} hdcmem_snapshot_t;
size_t hdcmem_snapshot_seal(uint8_t *packet, size_t capacity, uint8_t kind,
                            uint32_t generation, uint16_t size);
int hdcmem_snapshot_open(const uint8_t *packet, size_t size, hdcmem_snapshot_t *out);
/* Atomically replace a checkpoint on POSIX. The parent directory must exist.
 * A sync failure after rename may mean the replacement is visible but not durable. */
int hdcmem_snapshot_save(const char *path, const uint8_t *packet, size_t size);

#endif
