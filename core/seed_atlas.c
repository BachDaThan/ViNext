#include "seed_atlas.h"

#define SA_HLM_MAGIC   0x314D4C48u   /* "HLM1" LE */
#include <string.h>

const char *const sa_domain_names[SA_DOMAINS] = {
    "astronomy", "quantum", "chem-mat", "biology", "medicine",
    "math-logic", "cs", "pq-crypto", "robot-iot", "economics",
    "law-ethics", "philo-psych", "languages", "literature", "music",
    "arch-sdf", "agri-eco", "climate-energy", "education", "transport",
    "games-60fps", "app-web", "social-media", "dynamic"
};

uint64_t sea_splitmix64(uint64_t x) {
    x += 0x9E3779B97F4A7C15ull;
    uint64_t z = x;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

uint64_t sea_legendary_seed(uint32_t domain, uint32_t slot) {
    uint64_t x = 0xC0FFEE5EEDull
               ^ ((uint64_t)domain << 32)
               ^ ((uint64_t)slot << 8)
               ^ ((uint64_t)domain * 0x9E3779B97F4A7C15ull)
               ^ ((uint64_t)slot * 0xBF58476D1CE4E5B9ull);
    return sea_splitmix64(x);
}

void sea_derive(uint64_t seed, sea_derived_t *out) {
    if (!out) return;
    memset(out, 0, sizeof *out);
    out->seed       = seed;
    out->domain     = (uint8_t)(seed % SA_DOMAINS);
    out->skill_mask = (uint32_t)((seed >> 8) & 0x3FFFu) | 1u; /* >=1 skill */
    uint32_t a = 11u + (uint32_t)((seed >> 22) % 245u);
    uint32_t b = 11u + (uint32_t)((seed >> 30) % 245u);
    if (a == b) b = (b == 255u) ? 11u : b + 1u;   /* keep ids distinct    */
    out->dyn[0]   = (uint8_t)a;
    out->dyn[1]   = (uint8_t)b;
    out->n_dyn    = 2;
    out->proofs   = (uint16_t)(16u + (uint32_t)((seed >> 40) % 113u));
    out->roles[0] = (uint8_t)((seed >> 52) % 12u);
    out->roles[1] = (uint8_t)((seed >> 56) % 12u);
    out->wonders  = (uint8_t)(1u + (uint32_t)((seed >> 19) % 6u));
}

static const char kB32[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";

/* fold ->20 bits; salt extends the fold for build-time collision probing */
static void fold_vns(uint64_t seed, uint8_t domain, uint32_t salt, char out[8]) {
    uint64_t h = sea_splitmix64(seed ^ ((uint64_t)domain << 40) ^
                                ((uint64_t)salt * 0x9E3779B97F4A7C15ull));
    uint32_t bits = (uint32_t)((h >> 16) & 0xFFFFFu);   /*20 bits */
    out[0] = 'V'; out[1] = 'N'; out[2] = 'S'; out[3] = '-';
    out[4] = kB32[(bits >> 15) & 31];
    out[5] = kB32[(bits >> 10) & 31];
    out[6] = kB32[(bits >>  5) & 31];
    out[7] = kB32[bits & 31];
    out[8] = '\0';
}

int sea_vns_encode_fold(uint64_t seed, uint8_t domain, char out[12]) {
    if (!out) return 0;
    fold_vns(seed, domain, 0, out);
    return 1;
}

int sea_vns_decode(const char *vns, uint64_t *seed_out) {
    if (!vns || !seed_out) return 0;
    if (strncmp(vns, "VNS-", 4) != 0) return 0;
    uint32_t bits = 0;
    for (int i = 4; i < 8; i++) {
        const char *p = strchr(kB32, vns[i]);
        if (!p || vns[i] == '\0') return 0;
        bits = (bits << 5) | (uint32_t)(p - kB32);
    }
    if (vns[8] != '\0') return 0;         /* exactly4 chars */
    /* lazy fold: any code -> a full u64 seed (never stored) */
    *seed_out = sea_splitmix64(0x5EEDC0DEull ^ (uint64_t)bits ^
                               ((uint64_t)bits << 21));
    return 1;
}

int sea_crystal_build(uint8_t *buf, size_t cap, const sa_header_t *hdr,
                      const sa_entry_t *entries, uint32_t n) {
    if (!buf || !hdr || !entries || n == 0 || n > SA_SEEDS) return 0;
    size_t need = SA_HEADER_BYTES + (size_t)n * SA_ENTRY_BYTES;
    if (need > cap || need > SA_FILE_MAX) return 0;
    sa_header_t h = *hdr;
    h.magic   = SA_MAGIC;
    h.count   = n;
    h.domains = SA_DOMAINS;
    memcpy(buf, &h, SA_HEADER_BYTES);
    /* entries serialized sorted by vns (build must pre-sort) */
    uint8_t *p = buf + SA_HEADER_BYTES;
    for (uint32_t i = 0; i < n; i++) {
        memcpy(p, entries[i].vns, 12);         p += 12;
        *p++ = entries[i].domain;
        *p++ = entries[i].kind;
        *p++ = (uint8_t)(entries[i].score & 0xFF);
        *p++ = (uint8_t)((entries[i].score >> 8) & 0xFF);
        memcpy(p, &entries[i].seed, 8);        p += 8;
    }
    return (int)need;
}

int sea_crystal_parse(const uint8_t *buf, size_t len, sa_header_t *hdr,
                      sa_entry_t *entries, uint32_t max_entries,
                      uint32_t *count_out) {
    if (!buf || len < SA_HEADER_BYTES || len > SA_FILE_MAX) return 0;
    sa_header_t h;
    memcpy(&h, buf, SA_HEADER_BYTES);
    if (h.magic != SA_MAGIC) return 0;
    if (h.domains != SA_DOMAINS) return 0;
    if (h.count == 0 || h.count > SA_SEEDS) return 0;
    size_t base = SA_HEADER_BYTES + (size_t)h.count * SA_ENTRY_BYTES;
    size_t with_terr = base + SA_TERR_BYTES;
    size_t with_hlm = with_terr + SA_HLM_BYTES;      /* v10.5 FAR1+HLM1 */
    if (len != base && len != with_terr && len != with_hlm) return 0;
    if (len >= with_terr) {
        uint8_t t[SA_DOMAINS];
        if (!sea_crystal_terr(buf, len, t)) return 0;
    }
    if (len == with_hlm) {
        uint8_t rt[32];
        uint32_t ev = 0, gp = 0, ht = 0;
        if (!sea_crystal_hlm(buf, len, rt, &ev, &gp, &ht)) return 0;
        if (ev != SA_HLM_EVENTS || gp != SA_HLM_GROUPS ||
            ht != SA_HLM_HOT) return 0;
    }
    if (h.count > max_entries) return 0;
    const uint8_t *p = buf + SA_HEADER_BYTES;
    for (uint32_t i = 0; i < h.count; i++) {
        memcpy(entries[i].vns, p, 12);         entries[i].vns[11] = '\0';
        p += 12;
        entries[i].domain = *p++;
        entries[i].kind   = *p++;
        entries[i].score  = (uint16_t)p[0] | ((uint16_t)p[1] << 8);
        p += 2;
        memcpy(&entries[i].seed, p, 8);        p += 8;
        if (entries[i].domain >= SA_DOMAINS) return 0;
        if (entries[i].vns[0] != 'V' || entries[i].vns[1] != 'N' ||
            entries[i].vns[2] != 'S' || entries[i].vns[3] != '-') return 0;
    }
    if (hdr) *hdr = h;
    if (count_out) *count_out = h.count;
    return 1;
}

int sea_crystal_find(const sa_entry_t *entries, uint32_t n, const char *vns) {
    if (!entries || !vns) return -1;
    uint32_t lo = 0, hi = n;
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2;
        int c = strcmp(entries[mid].vns, vns);
        if (c == 0) return (int)mid;
        if (c < 0) lo = mid + 1; else hi = mid;
    }
    return -1;
}

/* ---- v10.4 faction-territory trailer ------------------------------ */

static uint32_t terr_fnv(const uint8_t *p, size_t n) {
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; i++) { h ^= p[i]; h *= 16777619u; }
    return h;
}

int sea_crystal_attach_terr(uint8_t *buf, size_t cap, uint32_t len,
                            const uint8_t terr[SA_DOMAINS]) {
    if (!buf || !terr || len < SA_HEADER_BYTES) return 0;
    if ((size_t)len + SA_TERR_BYTES > cap ||
        (size_t)len + SA_TERR_BYTES > SA_FILE_MAX) return 0;
    uint8_t *t = buf + len;
    uint32_t mag = SA_TERR_MAGIC, ver = 1u;
    memcpy(t, &mag, 4);
    memcpy(t + 4, &ver, 4);
    memcpy(t + 8, terr, SA_DOMAINS);
    uint32_t ck = terr_fnv(t, 8 + SA_DOMAINS);
    memcpy(t + 8 + SA_DOMAINS, &ck, 4);
    return (int)((uint32_t)len + SA_TERR_BYTES);
}

int sea_crystal_terr(const uint8_t *buf, size_t len,
                     uint8_t terr[SA_DOMAINS]) {
    if (!buf || len < SA_HEADER_BYTES + SA_TERR_BYTES) return 0;
    size_t t0 = len - SA_TERR_BYTES;
    /* v10.5: an HLM1 block may follow FAR1 — terr then sits before it */
    if (len >= SA_TERR_BYTES + SA_HLM_BYTES) {
        uint32_t mag = 0;
        memcpy(&mag, buf + len - SA_HLM_BYTES, 4);
        if (mag == SA_HLM_MAGIC) t0 = len - SA_HLM_BYTES - SA_TERR_BYTES;
    }
    uint32_t mag = 0, ver = 0, ck = 0;
    memcpy(&mag, buf + t0, 4);
    memcpy(&ver, buf + t0 + 4, 4);
    memcpy(&ck, buf + t0 + 8 + SA_DOMAINS, 4);
    if (mag != SA_TERR_MAGIC || ver != 1u) return 0;
    if (ck != terr_fnv(buf + t0, 8 + SA_DOMAINS)) return 0;
    if (terr) memcpy(terr, buf + t0 + 8, SA_DOMAINS);
    return 1;
}

/* ------------------------------------------- v10.5 HLM1 trailer ------- */
uint32_t sea_crystal_attach_hlm(uint8_t *buf, size_t cap, uint32_t len,
                                const uint8_t root[32], uint32_t n_events,
                                uint32_t n_groups, uint32_t hot) {
    if (!buf || !root || n_events == 0 || n_groups == 0) return 0;
    if (len < SA_HEADER_BYTES + SA_TERR_BYTES) return 0;   /* after FAR1  */
    if ((size_t)len + SA_HLM_BYTES > cap ||
        (size_t)len + SA_HLM_BYTES > SA_FILE_MAX) return 0;
    uint8_t *p = buf + len;
    uint32_t mag = SA_HLM_MAGIC, ver = 1u;
    memcpy(p, &mag, 4);
    memcpy(p + 4, &ver, 4);
    memcpy(p + 8, root, 32);
    for (int i = 0; i < 4; i++) p[40 + i] = (uint8_t)(n_events >> (8 * i));
    for (int i = 0; i < 4; i++) p[44 + i] = (uint8_t)(n_groups >> (8 * i));
    for (int i = 0; i < 4; i++) p[48 + i] = (uint8_t)(hot >> (8 * i));
    uint32_t ck = terr_fnv(p, 52);
    memcpy(p + 52, &ck, 4);
    return len + SA_HLM_BYTES;
}

int sea_crystal_hlm(const uint8_t *buf, size_t len, uint8_t root_out[32],
                    uint32_t *events, uint32_t *groups, uint32_t *hot) {
    if (!buf || len < SA_HEADER_BYTES + SA_TERR_BYTES + SA_HLM_BYTES) return 0;
    size_t off = len - SA_HLM_BYTES;
    uint32_t mag = 0, ver = 0, ck = 0;
    memcpy(&mag, buf + off, 4);
    memcpy(&ver, buf + off + 4, 4);
    memcpy(&ck, buf + off + 52, 4);
    if (mag != SA_HLM_MAGIC || ver != 1u) return 0;
    if (ck != terr_fnv(buf + off, 52)) return 0;
    if (root_out) memcpy(root_out, buf + off + 8, 32);
    if (events) {
        *events = 0;
        for (int i = 0; i < 4; i++) *events |= (uint32_t)buf[off + 40 + i] << (8 * i);
    }
    if (groups) {
        *groups = 0;
        for (int i = 0; i < 4; i++) *groups |= (uint32_t)buf[off + 44 + i] << (8 * i);
    }
    if (hot) {
        *hot = 0;
        for (int i = 0; i < 4; i++) *hot |= (uint32_t)buf[off + 48 + i] << (8 * i);
    }
    return 1;
}
