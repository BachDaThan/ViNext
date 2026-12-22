#ifndef VINEXT_OMNI_LEXICON_H
#define VINEXT_OMNI_LEXICON_H

#include "../core/egraph.h"
#include "../core/omni_num.h"
#include "../security/security.h"
#include "hdc_memory.h"
#include <stddef.h>
#include <stdint.h>

/*
 * ViNext v9.0 OMNI-SYNTHESIS — Pillar 3: Omni-Lexicon
 * Five-layer generative dictionary that evolves inside a fixed static RAM
 * buffer (0 malloc, 0 libc outside the freestanding core):
 *
 *   L1 Ontology    band roots + members for the technical domains AND the
 *                  life domains (1.100 schedule/memory, 1.200 finance,
 *                  1.300 style/composition, 1.400 health/empathy,
 *                  1.500 IoT ESP32/Phicomm R1)
 *   L2 DRQ         deep representational queue of core concept prototypes
 *   L3 DAG macro   parent->child compositions interned in an HDC FlashDB v2
 *                  immutable macro DAG (paged, CRC-checked)
 *   L4 Morph       deterministic morphogenesis variant seeds per language
 *   L5 PLA index   succinct delta-varint code index + SLH-DSA-SHAKE-128f
 *                  signature over the canonical manifest
 *
 * Self-minting (`ol_mint`) simplifies a formula with the versioned E-Graph
 * before allocating a code, and self-eating (`ol_autophagy`) merges
 * semantically duplicate codes through HDC 2048-bit similarity plus
 * E-Graph subtree isomorphism.
 */

#define OL_MAX_ENTRIES   384
#define OL_MAX_TERM      96
#define OL_MAX_GLOSS     160
#define OL_MAX_CANON     128
#define OL_PLA_BLOB_MAX  8192
#define OL_NO_ENTRY      0xFFFFu

typedef enum {
    OL_LAYER_ONTOLOGY = 1,
    OL_LAYER_DRQ      = 2,
    OL_LAYER_DAG      = 3,
    OL_LAYER_MORPH    = 4,
    OL_LAYER_PLA      = 5
} ol_layer_t;

typedef struct {
    uint8_t   domain;                 /* 0..255 (NUM-3, v10.0) */
    uint16_t  concept, structure, param;
    uint8_t   layer;                  /* ol_layer_t */
    uint8_t   alive;                  /* 0 = autophagy tombstone */
    uint16_t  merged_into;            /* entry index or OL_NO_ENTRY */
    uint32_t  dag_id;                 /* L3: FlashDB macro record id (0 = none) */
    uint16_t  morph_parent;           /* L4: parent entry index or OL_NO_ENTRY */
    char      term[OL_MAX_TERM];
    char      gloss[OL_MAX_GLOSS];
    char      canon[OL_MAX_CANON];    /* E-Graph minimal form ("" if none) */
    char      rpn[OL_MAX_CANON];      /* original formula RPN ("" if none) */
    hdc_vec_t hdc;
} ol_entry_t;

typedef struct {
    ol_entry_t entries[OL_MAX_ENTRIES];
    size_t     count;
    size_t     minted;            /* codes created via ol_mint */
    size_t     autophagy_merged;  /* duplicate codes absorbed */
    size_t     dag_nodes;         /* macro DAG records interned */
    char       dag_path[512];     /* FlashDB macro store ("" = L3 fileless) */
} omni_lexicon_t;

void ol_init(omni_lexicon_t *lx, const char *dag_store_path);

/* Seed all five layers (idempotent: refuses if count > 0). 0 = ok. */
int  ol_seed_all(omni_lexicon_t *lx);

/* Mint a new code: E-Graph-simplify `formula_rpn` (optional), allocate the
 * next free structure in (domain, concept), sign nothing yet (index-level). */
int  ol_mint(omni_lexicon_t *lx, uint8_t domain, uint16_t concept, uint8_t layer,
             const char *term, const char *gloss, const char *formula_rpn,
             uint16_t *idx_out);

/* Autophagy: merge duplicate codes (HDC similarity >= 0.90 AND gloss match
 * or E-Graph subtree isomorphism). Returns merged count. */
size_t ol_autophagy(omni_lexicon_t *lx, size_t *pairs_checked);

int  ol_lookup_code(const omni_lexicon_t *lx, uint8_t domain, uint16_t con,
                    uint16_t stru, uint16_t par, size_t *idx_out);

/* Canonical manifest bytes (PLA input + signing base). */
size_t ol_index_bytes(const omni_lexicon_t *lx, char *out, size_t cap);

/* Succinct PLA code index: sorted packed codes, LEB128 delta varints. */
size_t ol_pla_build(const omni_lexicon_t *lx, uint8_t *blob, size_t cap);
int    ol_pla_lookup(const uint8_t *blob, size_t len, uint64_t code, size_t *rank_out);

/* Layer 5: SLH-DSA-SHAKE-128f over the canonical manifest. */
int ol_sign_index(const omni_lexicon_t *lx, const uint8_t seed48[48],
                  uint8_t pk_out[SLH_PK_BYTES], uint8_t sig_out[SLH_SIG_BYTES]);
int ol_verify_index(const omni_lexicon_t *lx, const uint8_t pk[SLH_PK_BYTES],
                    const uint8_t sig[SLH_SIG_BYTES]);

/* Persistence (plain-text canonical records, CRC-free by design: the index
 * signature in layer 5 authenticates the bytes). */
int  ol_save(const omni_lexicon_t *lx, const char *path);
int  ol_load(omni_lexicon_t *lx, const char *path);
/* v9.1 capsule: load the same image from memory (zero file I/O). */
int  ol_load_mem(omni_lexicon_t *lx, const char *buf, size_t len);

size_t ol_to_json(const omni_lexicon_t *lx, char *out, size_t cap);

#endif
