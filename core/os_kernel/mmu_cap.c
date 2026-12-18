/*
 * ViNext-OS v8.0 — 4-Level MMU Page Table + Zero-Trust Capability Engine
 * Freestanding C11 (0 libc). Enforces strict W^X, SipHash-2-4 keyed 128-bit MAC,
 * monotonic epoch revocation, range/rights attenuation, and honey-token quarantine.
 */
#include "kernel.h"

static uint64_t rotl64(uint64_t x, int b) {
    return (x << b) | (x >> (64 - b));
}

#define SIPROUND(v0, v1, v2, v3) do { \
    (v0) += (v1); (v1) = rotl64((v1), 13); (v1) ^= (v0); (v0) = rotl64((v0), 32); \
    (v2) += (v3); (v3) = rotl64((v3), 16); (v3) ^= (v2); \
    (v0) += (v3); (v3) = rotl64((v3), 21); (v3) ^= (v0); \
    (v2) += (v1); (v1) = rotl64((v1), 17); (v1) ^= (v2); (v2) = rotl64((v2), 32); \
} while (0)

/* Constant-time SipHash-2-4 producing 128-bit tag over 6 uint64_t words */
static void siphash128_u64(uint64_t k0, uint64_t k1, const uint64_t m[6], uint64_t out[2]) {
    uint64_t v0 = k0 ^ 0x736f6d6570736575ULL;
    uint64_t v1 = k1 ^ 0x646f72616e646f6dULL ^ 0xeeULL; /* 128-bit SipHash domain marker */
    uint64_t v2 = k0 ^ 0x6c7967656e657261ULL;
    uint64_t v3 = k1 ^ 0x7465646279746573ULL;
    for (int i = 0; i < 6; i++) {
        v3 ^= m[i];
        SIPROUND(v0, v1, v2, v3);
        SIPROUND(v0, v1, v2, v3);
        v0 ^= m[i];
    }
    uint64_t b = 48ULL << 56;
    v3 ^= b;
    SIPROUND(v0, v1, v2, v3);
    SIPROUND(v0, v1, v2, v3);
    v0 ^= b;
    v2 ^= 0xeeULL;
    for (int i = 0; i < 4; i++) SIPROUND(v0, v1, v2, v3);
    out[0] = v0 ^ v1 ^ v2 ^ v3;
    v1 ^= 0xddULL;
    for (int i = 0; i < 4; i++) SIPROUND(v0, v1, v2, v3);
    out[1] = v0 ^ v1 ^ v2 ^ v3;
}

static void kcap_compute_mac(const kcap_auth_t *a, const kcap_t *t, uint64_t mac[2]) {
    uint64_t words[6];
    words[0] = t->subject_id;
    words[1] = t->obj_base;
    words[2] = t->obj_len;
    words[3] = ((uint64_t)t->rights << 32) | (uint64_t)t->epoch;
    words[4] = (uint64_t)t->is_honey;
    words[5] = 0x56494E4F53434150ULL; /* "VINOSCAP" */
    siphash128_u64(a->k0, a->k1, words, mac);
}

void kcap_init(kcap_auth_t *a, uint64_t k0, uint64_t k1) {
    if (!a) return;
    a->k0 = k0 ? k0 : 0x243f6a8885a308d3ULL;
    a->k1 = k1 ? k1 : 0x13198a2e03707344ULL;
    a->epoch = 1u;
    a->honey_hits = 0u;
    a->quarantined_subject = 0ULL;
}

kcap_t kcap_mint(const kcap_auth_t *a, uint64_t subj, uint64_t base, uint64_t len,
                 uint32_t rights, uint8_t is_honey) {
    kcap_t t;
    kmemset(&t, 0, sizeof(t));
    if (!a) return t;
    t.subject_id = subj;
    t.obj_base = base;
    t.obj_len = len;
    t.rights = rights;
    t.epoch = a->epoch;
    t.is_honey = is_honey ? 1u : 0u;
    kcap_compute_mac(a, &t, t.mac);
    return t;
}

static int range_within(uint64_t inner_base, uint64_t inner_len,
                        uint64_t outer_base, uint64_t outer_len) {
    if (outer_base == 0 && outer_len == 0) return 0;
    if (inner_base < outer_base) return 0;
    uint64_t off = inner_base - outer_base;
    if (off > outer_len) return 0;
    return inner_len <= (outer_len - off);
}

int kcap_attenuate(const kcap_auth_t *a, const kcap_t *parent, uint64_t new_base,
                   uint64_t new_len, uint32_t new_rights, kcap_t *child) {
    if (!a || !parent || !child) return -1;
    uint64_t expect[2];
    kcap_compute_mac(a, parent, expect);
    if (((expect[0] ^ parent->mac[0]) | (expect[1] ^ parent->mac[1])) != 0ULL) return -2;
    if (parent->epoch != a->epoch) return -3;
    if ((new_rights & ~parent->rights) != 0u) return -4; /* cannot amplify rights */
    if (parent->obj_len > 0 && !range_within(new_base, new_len, parent->obj_base, parent->obj_len)) {
        return -5; /* cannot widen address range */
    }
    *child = kcap_mint(a, parent->subject_id, new_base, new_len, new_rights, parent->is_honey);
    return 0;
}

int kcap_verify(kcap_auth_t *a, const kcap_t *tok, uint32_t req_rights,
                uint64_t addr, uint64_t len) {
    if (!a || !tok) return -1;
    if (a->quarantined_subject != 0ULL && tok->subject_id == a->quarantined_subject) return -6;
    uint64_t expect[2];
    kcap_compute_mac(a, tok, expect);
    uint64_t diff = (expect[0] ^ tok->mac[0]) | (expect[1] ^ tok->mac[1]);
    if (diff != 0ULL) return -2;
    if (tok->is_honey) {
        a->honey_hits++;
        a->quarantined_subject = tok->subject_id;
        return -7; /* honey-token tripwire */
    }
    if (tok->epoch != a->epoch) return -3;
    if ((tok->rights & req_rights) != req_rights) return -4;
    if (len > 0 && tok->obj_len > 0 && !range_within(addr, len, tok->obj_base, tok->obj_len)) {
        return -5;
    }
    return 0;
}

void kcap_revoke_all(kcap_auth_t *a) {
    if (!a) return;
    a->epoch++;
    if (a->epoch == 0u) a->epoch = 1u;
}

/* ---- 4-Level MMU Page Table (PML4 -> PDPT -> PD -> PT) ---- */
static int alloc_pt_page(kmmu_t *m) {
    if (!m || !m->pool || m->pool_used >= m->pool_cap) return -1;
    uint32_t idx = m->pool_used++;
    kmemset(&m->pool[idx], 0, sizeof(kpt_page_t));
    return (int)idx;
}

int kmmu_init(kmmu_t *m, kpt_page_t *pool, uint32_t pool_cap) {
    if (!m || !pool || pool_cap < 4u) return -1;
    kmemset(m, 0, sizeof(*m));
    m->pool = pool;
    m->pool_cap = pool_cap;
    int root = alloc_pt_page(m);
    if (root < 0) return -1;
    m->root_idx = (uint32_t)root;
    return 0;
}

/* Encode internal pool index in bits [27:12] shifted when host-safe, or full phys addr.
 * Because pool pages reside in a contiguous array in both bare-metal and host test,
 * storing the 1-based pool index << 12 avoids truncating 64-bit host heap pointers.
 */
static uint64_t encode_pt_ref(uint32_t idx, uint64_t flags) {
    return (((uint64_t)(idx + 1u)) << 12) | flags | KPTE_PRESENT;
}

static int decode_pt_ref(const kmmu_t *m, uint64_t entry) {
    if (!(entry & KPTE_PRESENT)) return -1;
    uint64_t one_based = (entry & KPTE_ADDR_MSK) >> 12;
    if (one_based == 0ULL || one_based > (uint64_t)m->pool_used) return -1;
    return (int)(one_based - 1u);
}

int kmmu_map_page(kmmu_t *m, kcap_auth_t *auth, const kcap_t *cap,
                  uint64_t vaddr, uint64_t paddr, uint64_t flags) {
    if (!m || !m->pool) return -1;
    if ((vaddr & (VINOS_PAGE_SIZE - 1u)) || (paddr & (VINOS_PAGE_SIZE - 1u))) return -2;

    /* Strict W^X enforcement: WRITABLE pages MUST set KPTE_NX */
    if ((flags & KPTE_WRITABLE) && !(flags & KPTE_NX)) {
        m->wx_violations++;
        return -3;
    }

    /* Zero-Trust Capability check when mapping non-bootstrap pages */
    if (auth && cap) {
        uint32_t req = KCAP_READ;
        if (flags & KPTE_WRITABLE) req |= KCAP_WRITE;
        if (!(flags & KPTE_NX))    req |= KCAP_EXEC;
        if (flags & KPTE_NOCACHE)  req |= KCAP_MMIO;
        if (kcap_verify(auth, cap, req, paddr, VINOS_PAGE_SIZE) != 0) {
            m->cap_denials++;
            return -4;
        }
    }

    uint32_t idxs[4];
    idxs[0] = (uint32_t)((vaddr >> 39) & 0x1FFu);
    idxs[1] = (uint32_t)((vaddr >> 30) & 0x1FFu);
    idxs[2] = (uint32_t)((vaddr >> 21) & 0x1FFu);
    idxs[3] = (uint32_t)((vaddr >> 12) & 0x1FFu);

    uint32_t cur = m->root_idx;
    for (int lvl = 0; lvl < 3; lvl++) {
        uint64_t e = m->pool[cur].entries[idxs[lvl]];
        int nxt = decode_pt_ref(m, e);
        if (nxt < 0) {
            nxt = alloc_pt_page(m);
            if (nxt < 0) return -5;
            uint64_t dir_flags = KPTE_WRITABLE | ((flags & KPTE_USER) ? KPTE_USER : 0ULL);
            m->pool[cur].entries[idxs[lvl]] = encode_pt_ref((uint32_t)nxt, dir_flags);
        } else if (flags & KPTE_USER) {
            m->pool[cur].entries[idxs[lvl]] |= KPTE_USER;
        }
        cur = (uint32_t)nxt;
    }

    uint64_t prev = m->pool[cur].entries[idxs[3]];
    uint64_t leaf_flags = flags & (KPTE_WRITABLE | KPTE_USER | KPTE_NOCACHE | KPTE_NX);
    m->pool[cur].entries[idxs[3]] = (paddr & KPTE_ADDR_MSK) | leaf_flags | KPTE_PRESENT;
    if (!(prev & KPTE_PRESENT)) m->mapped_pages++;
    return 0;
}

int kmmu_unmap_page(kmmu_t *m, uint64_t vaddr) {
    if (!m || !m->pool) return -1;
    uint32_t cur = m->root_idx;
    for (int lvl = 0; lvl < 3; lvl++) {
        uint32_t idx = (uint32_t)((vaddr >> (39 - lvl * 9)) & 0x1FFu);
        int nxt = decode_pt_ref(m, m->pool[cur].entries[idx]);
        if (nxt < 0) return -1;
        cur = (uint32_t)nxt;
    }
    uint32_t pt_idx = (uint32_t)((vaddr >> 12) & 0x1FFu);
    if (!(m->pool[cur].entries[pt_idx] & KPTE_PRESENT)) return -1;
    m->pool[cur].entries[pt_idx] = 0ULL;
    if (m->mapped_pages > 0) m->mapped_pages--;
    return 0;
}

uint64_t kmmu_translate(const kmmu_t *m, uint64_t vaddr, uint64_t *flags_out) {
    if (!m || !m->pool) return 0ULL;
    uint32_t cur = m->root_idx;
    uint64_t user_ok = KPTE_USER;
    for (int lvl = 0; lvl < 3; lvl++) {
        uint32_t idx = (uint32_t)((vaddr >> (39 - lvl * 9)) & 0x1FFu);
        uint64_t e = m->pool[cur].entries[idx];
        int nxt = decode_pt_ref(m, e);
        if (nxt < 0) return 0ULL;
        user_ok &= e;
        cur = (uint32_t)nxt;
    }
    uint32_t pt_idx = (uint32_t)((vaddr >> 12) & 0x1FFu);
    uint64_t leaf = m->pool[cur].entries[pt_idx];
    if (!(leaf & KPTE_PRESENT)) return 0ULL;
    if (flags_out) *flags_out = (leaf & ~KPTE_ADDR_MSK & ~KPTE_USER) | (leaf & user_ok);
    return (leaf & KPTE_ADDR_MSK) | (vaddr & (VINOS_PAGE_SIZE - 1u));
}

int kmmu_check_access(const kmmu_t *m, uint64_t vaddr, int is_write, int is_exec, int is_user) {
    uint64_t fl = 0ULL;
    if (kmmu_translate(m, vaddr, &fl) == 0ULL && !(fl & KPTE_PRESENT)) return -1;
    if (is_user && !(fl & KPTE_USER)) return -2;
    if (is_write && !(fl & KPTE_WRITABLE)) return -3;
    if (is_exec && (fl & KPTE_NX)) return -4;
    return 0;
}
