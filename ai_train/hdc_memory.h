#ifndef VINEXT_HDC_MEMORY_H
#define VINEXT_HDC_MEMORY_H

#include "ai_train.h"
#include <stddef.h>
#include <stdint.h>

#define HDCMEM_MAGIC    0x42444648u /* "HFDB" */
#define HDCMEM_MAX_TEXT 512

typedef enum {
    MEM_FACT = 1,
    MEM_USER = 2,
    MEM_ASSISTANT = 3,
    MEM_PREF = 4,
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

#endif
