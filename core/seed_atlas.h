#ifndef GENESIS_SEED_ATLAS_H
#define GENESIS_SEED_ATLAS_H

#include <stddef.h>
#include <stdint.h>

/* ViNext v10.3 — Holographic Seed Atlas (directive item 4).
 *
 * LAZY DERIVATION: a64-bit seed (or a short `VNS-XXXX` code) expands into
 * the FULL skill / dynamic-domain / Proof-DAG / mitosis-role / GWP-wonder
 * configuration in well under 5 ms with ZERO bytes stored — everything is a
 * pure function of the seed. The C runtime and scripts/seed_atlas.mjs share
 * the exact derivation (uint64 wrapping arithmetic, splitmix64 finalizer).
 *
 * CRYSTAL: `lexicon_pages/seed_atlas.bin` (<= 4096 bytes, SLH-DSA signed
 * detached) holds the144 LEGENDARY seeds —6 for each of the24 grand
 * domains (23 named fields + the dynamic11..255 field as domain #24).
 *
 * DGM >=3 approaches compared for lazy expansion:
 *   1. pure splitmix64 fold of the seed (CHOSEN): zero stored bytes,
 *      bit-identical in C and mjs (uint64 wrap),13 ns measured;
 *   2. seed -> PRNG stream -> per-field draws: rejected — stream
 *      position becomes part of the contract, so inserting one field
 *      shifts every downstream value and breaks the pinned crystal;
 *   3. seed -> lookup table of144 rows: rejected — that IS the crystal;
 *      the lazy path must work with0 bytes present.
 *
 * Derivation contract (identical on both sides — sea_legendary_seed for the
 * crystal, sea_splitmix64 as the shared finalizer):
 *   domain      = seed % 24
 *   skill bits  = ((seed >> 8) & 0x3FFF) | 1   —14 judge-contract bits, >=1
 *   dyn ids     =11 + ((seed >> 22) % 245),11 + ((seed >> 30) % 245),
 *                 forced distinct, range11..255
 *   proof nodes =16 + ((seed >> 40) % 113)
 *   roles       = (seed >> 52) % 12  and (seed >> 56) % 12   (mitosis pair)
 *   wonders     =1 + ((seed >> 19) % 6)
 */

#define SA_SEEDS        144u
#define SA_DOMAINS      24u
#define SA_PER_DOMAIN   6u
#define SA_FILE_MAX     4096u
#define SA_MAGIC        0x31415853u   /* "SAX1" little-endian */
#define SA_HEADER_BYTES 28u
#define SA_ENTRY_BYTES  24u          /* vns[12] + domain + kind + score + seed */

/* The24 grand domains (index == domain id used everywhere). */
extern const char *const sa_domain_names[SA_DOMAINS];

typedef struct {
    char     vns[12];      /* "VNS-XXXX" + NUL (padded)               */
    uint8_t  domain;       /* 0..23                                  */
    uint8_t  kind;         /*0=skill 1=domain 2=proof 3=role 4=wonder */
    uint16_t score;        /* quality rank inside the domain         */
    uint64_t seed;         /* raw64-bit seed                         */
} sa_entry_t;

typedef struct {
    uint32_t magic;
    uint32_t count;        /*144 */
    uint32_t domains;      /*24  */
    uint64_t stamp;        /* deterministic build stamp              */
    uint8_t  reserved[8];
} sa_header_t; /*28 bytes */

/* Fully derived configuration for one seed (all fields pure functions). */
typedef struct {
    uint64_t seed;
    uint8_t  domain;              /* seed % 24                         */
    uint32_t skill_mask;          /*14 bits, one per judge contract    */
    uint8_t  dyn[2];              /* dynamic domain ids11..255         */
    uint8_t  n_dyn;               /*2                                  */
    uint16_t proofs;              /* proof-DAG nodes16..128            */
    uint8_t  roles[2];            /* mitosis archetype pair0..11       */
    uint8_t  wonders;             /* GWP-SEED wonders1..6              */
} sea_derived_t;

/* Pure derivation — no I/O, no allocation; measured <5 ms (actually ~us). */
void sea_derive(uint64_t seed, sea_derived_t *out);

/* Short code: "VNS-" +4 RFC4648 base32 chars (20 bits folded from seed).
 * The fold is injective per crystal entry (build-time collision probe). */
int  sea_vns_encode_fold(uint64_t seed, uint8_t domain, char out[12]);

/* Lazy decode: any VNS code -> a64-bit seed (hash fold). Crystal entries
 * additionally match by exact code in sea_crystal_find(). Returns1 on
 * well-formed input. */
int  sea_vns_decode(const char *vns, uint64_t *seed_out);

/* Crystal I/O (buffer in / buffer out — no malloc, no stdio here). */
int  sea_crystal_build(uint8_t *buf, size_t cap, const sa_header_t *hdr,
                       const sa_entry_t *entries, uint32_t n);
int  sea_crystal_parse(const uint8_t *buf, size_t len, sa_header_t *hdr,
                       sa_entry_t *entries, uint32_t max_entries,
                       uint32_t *count_out);

/* Binary search over a PARSED, domain-sorted entry array.
 * Returns index or -1. */
int  sea_crystal_find(const sa_entry_t *entries, uint32_t n, const char *vns);

/* v10.4 faction-territory trailer (32 B): magic "FAR1" + version +
 * territory[24] doctrine map + FNV checksum. Attached after the144
 * entries; parse() accepts both lengths and validates the trailer. */
#define SA_TERR_MAGIC   0x31524146u   /* "FAR1" LE                    */
#define SA_TERR_BYTES   36u        /* magic4 + ver4 + terr24 + ck4  */
int  sea_crystal_attach_terr(uint8_t *buf, size_t cap, uint32_t len,
                             const uint8_t terr[SA_DOMAINS]);
int  sea_crystal_terr(const uint8_t *buf, size_t len,
                      uint8_t terr[SA_DOMAINS]);

/* ---- v10.5 HLM-DAG crystal trailer (appended after the FAR1 block) ---
 * Block layout (56 B): magic "HLM1"(4) + ver u32(4) + root[32] +
 * n_events u32(4) + n_groups u32(4) + hot u32(4) + crc32 over the
 * first 52 B (4). Total crystal: 2520 + 36 + 56 = 3612 <= 4096. */
#define SA_HLM_BYTES        56u
#define SA_HLM_EVENTS       5003u       /* contract: 5000 +3 injected      */
#define SA_HLM_GROUPS       626u        /* ceil(5003/8) with partial flush */
#define SA_HLM_HOT          5u          /* hot turns kept verbatim         */
#define SA_HLM_SEED         "vinext-hlm-dag-v105-omega-multiverse-0x10500001"
/* Append the HLM1 block after the FAR1 block. Returns the new length
 * (as uint32_t semantics: 0 = error). */
uint32_t sea_crystal_attach_hlm(uint8_t *buf, size_t cap, uint32_t len,
                                const uint8_t root[32], uint32_t n_events,
                                uint32_t n_groups, uint32_t hot);
/* Find + verify the HLM1 block (requires FAR1 before it). 1 = ok. */
int  sea_crystal_hlm(const uint8_t *buf, size_t len, uint8_t root_out[32],
                     uint32_t *events, uint32_t *groups, uint32_t *hot);

/* Deterministic legendary-seed generation (shared with the mjs script):
 * seed(d, k) = splitmix64(0x5EEDAT1A5ull ^ (d << 32) ^ (k << 8) ^ d*0x9E37)
 * for domain d in0..23, slot k in0..5. */
uint64_t sea_legendary_seed(uint32_t domain, uint32_t slot);

/* splitmix64 finalizer (public so scripts can mirror it exactly). */
uint64_t sea_splitmix64(uint64_t x);

#endif /* GENESIS_SEED_ATLAS_H */
