#define _POSIX_C_SOURCE 200809L
#include "omni_lexicon.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Shared, function-local-static E-Graph: ~350 KB stays in BSS (never on the
 * stack), and the lexicon is single-writer by design (documented). */
static egraph_t g_ol_eg;

static void sanitize_field(char *dst, size_t cap, const char *src) {
    size_t i = 0;
    for (; src && src[i] && i + 1u < cap; i++) {
        char ch = src[i];
        dst[i] = (ch == '|' || ch == '\n' || ch == '\r') ? '_' : ch;
    }
    dst[i] = '\0';
}

static void ol_entry_hdc(ol_entry_t *e) {
    /* Semantic projection of the surface term (gloss carries the definition;
     * the HDC gate below compares surface semantics before structural checks). */
    hdc_encode_text_utf8(e->term, &e->hdc);
}

static int next_structure(const omni_lexicon_t *lx, uint8_t domain, uint16_t concept) {
    int best = -1;
    for (size_t i = 0; i < lx->count; i++) {
        const ol_entry_t *e = &lx->entries[i];
        if (e->domain == domain && e->concept == concept) {
            if ((int)e->structure > best) best = (int)e->structure;
        }
    }
    if (best < 0) return 0;
    return best + 1 <= 999 ? best + 1 : -1;
}

static int lex_append(omni_lexicon_t *lx, uint8_t domain, uint16_t concept,
                      uint16_t structure, uint16_t param, uint8_t layer,
                      const char *term, const char *gloss,
                      const char *canon, const char *rpn, uint16_t morph_parent) {
    if (!lx || !term || !term[0]) return -1;
    if (lx->count >= OL_MAX_ENTRIES) return -1;
    if (concept > 999u || structure > 999u || param > 999u) /* domain is uint8_t (<256) */
        return -1;
    ol_entry_t *e = &lx->entries[lx->count];
    memset(e, 0, sizeof(*e));
    e->domain = domain;
    e->concept = concept;
    e->structure = structure;
    e->param = param;
    e->layer = layer;
    e->alive = 1;
    e->merged_into = OL_NO_ENTRY;
    e->morph_parent = morph_parent;
    sanitize_field(e->term, sizeof(e->term), term);
    sanitize_field(e->gloss, sizeof(e->gloss), gloss ? gloss : "");
    sanitize_field(e->canon, sizeof(e->canon), canon ? canon : "");
    sanitize_field(e->rpn, sizeof(e->rpn), rpn ? rpn : "");
    ol_entry_hdc(e);
    lx->count++;
    return (int)(lx->count - 1u);
}

static uint16_t derive_param(const char *term, const char *canon) {
    uint32_t h = crc32_ieee(term, strlen(term));
    if (canon && canon[0]) h ^= crc32_ieee(canon, strlen(canon));
    return (uint16_t)(h % 1000u);
}

/* ---- E-Graph formula pipeline (RPN -> saturate -> minimal canonical form) */
/* Returns the eop_t as int, or -1 when the token is not an operator.
 * (Plain `eop_t` is an unsigned enum, so -1 would not compare < 0.) */
static int rpn_op(const char *tok) {
    if (strcmp(tok, "+") == 0) return EN_ADD;
    if (strcmp(tok, "-") == 0) return EN_SUB;
    if (strcmp(tok, "*") == 0) return EN_MUL;
    if (strcmp(tok, "/") == 0) return EN_DIV;
    if (strcmp(tok, "&") == 0) return EN_AND;
    if (strcmp(tok, "|") == 0) return EN_OR;
    if (strcmp(tok, "^") == 0) return EN_XOR;
    if (strcmp(tok, "<<") == 0) return EN_SHL;
    if (strcmp(tok, ">>") == 0) return EN_SHR;
    return -1;
}

static int rpn_build(const char *rpn, int *root_out) {
    if (!rpn || !rpn[0] || !root_out) return -1;
    char buf[OL_MAX_CANON];
    snprintf(buf, sizeof(buf), "%s", rpn);
    eg_init(&g_ol_eg);
    int st[64], sp = 0;
    char *save = NULL;
    for (char *tok = strtok_r(buf, " \t", &save); tok;
         tok = strtok_r(NULL, " \t", &save)) {
        int op = rpn_op(tok);
        if (op >= 0) {
            if (sp < 2) return -1;
            int b = st[--sp];
            int a = st[--sp];
            int cid = eg_add(&g_ol_eg, (eop_t)op, 0, a, b);
            if (cid < 0) return -1;
            st[sp++] = cid;
        } else if (tok[0] == 'v' && tok[1] != '\0') {
            int cid = eg_add_var(&g_ol_eg, atoi(tok + 1));
            if (cid < 0) return -1;
            st[sp++] = cid;
        } else {
            char *end = NULL;
            long long v = strtoll(tok, &end, 10);
            if (end == tok || *end != '\0') return -1;
            int cid = eg_add_const(&g_ol_eg, v);
            if (cid < 0) return -1;
            st[sp++] = cid;
        }
        if (sp > 63) return -1;
    }
    if (sp != 1) return -1;
    *root_out = st[0];
    return 0;
}

static int rpn_canonical(const char *rpn, char *canon, size_t cap) {
    int root = -1;
    if (rpn_build(rpn, &root) != 0) return -1;
    eg_saturate(&g_ol_eg, 8);
    eg_format_best(&g_ol_eg, root, canon, cap);
    return canon[0] ? 0 : -1;
}

static int rpn_iso(const char *a, const char *b) {
    if (!a || !b || !a[0] || !b[0]) return 0;
    char buf_a[OL_MAX_CANON], buf_b[OL_MAX_CANON];
    snprintf(buf_a, sizeof(buf_a), "%s", a);
    snprintf(buf_b, sizeof(buf_b), "%s", b);
    eg_init(&g_ol_eg);
    /* Parse both formulas into the SAME e-graph so saturate can merge them. */
    int roots[2] = { -1, -1 };
    for (int k = 0; k < 2; k++) {
        int st[64], sp = 0;
        char *save = NULL;
        char *src = k ? buf_b : buf_a;
        for (char *tok = strtok_r(src, " \t", &save); tok;
             tok = strtok_r(NULL, " \t", &save)) {
            int op = rpn_op(tok);
            if (op >= 0) {
                if (sp < 2) return 0;
                int bb = st[--sp];
                int aa = st[--sp];
                st[sp++] = eg_add(&g_ol_eg, (eop_t)op, 0, aa, bb);
            } else if (tok[0] == 'v' && tok[1] != '\0') {
                st[sp++] = eg_add_var(&g_ol_eg, atoi(tok + 1));
            } else {
                char *end = NULL;
                long long v = strtoll(tok, &end, 10);
                if (end == tok || *end != '\0') return 0;
                st[sp++] = eg_add_const(&g_ol_eg, v);
            }
            if (sp > 63) return 0;
        }
        if (sp != 1) return 0;
        roots[k] = st[0];
    }
    eg_saturate(&g_ol_eg, 8);
    if (eg_find(&g_ol_eg, roots[0]) == eg_find(&g_ol_eg, roots[1])) return 1;
    return eg_subtree_isomorphic(&g_ol_eg, roots[0], roots[1]);
}

/* ---- Layer seeds ------------------------------------------------------------ */
typedef struct {
    uint8_t  domain;
    uint16_t concept, structure;
    const char *term, *gloss;
} ol_seed_t;

static const ol_seed_t OL_ONTOLOGY[] = {
    /* Technical domains (0..4) */
    { 0, 1, 0, "code_ast",        "logic and code AST root" },
    { 0, 1, 1, "rpn_formula",     "RPN formula subtree" },
    { 2, 1, 0, "nl_anchor",       "multilingual anchor EN/VI/JA/KO" },
    { 2, 1, 1, "nl_vwire",        "V-Wire isomorphic surface" },
    { 3, 1, 0, "sdf_primitive",   "3D SDF primitive root" },
    { 3, 1, 1, "smin_blend",      "smooth-min blend operator" },
    { 4, 1, 0, "formant_voice",   "Klatt formant voice root" },
    { 4, 1, 1, "tone_vi_six",     "Vietnamese six-tone contour" },
    /* Life domain 1: bands 100/200/300/400/500 (pillar-3 mandated codes) */
    { 1, 100, 0, "lịch trình",        "schedule and personal memory band" },
    { 1, 100, 1, "hẹn giờ",           "timed reminder" },
    { 1, 100, 2, "ký ức cá nhân",     "personal memory journal" },
    { 1, 200, 0, "tài chính",         "finance band" },
    { 1, 200, 1, "chi tiêu",          "expense tracking" },
    { 1, 200, 2, "ngân sách",         "budget envelope" },
    { 1, 300, 0, "văn phong",         "style band" },
    { 1, 300, 1, "nguyên mẫu văn phong", "style prototype" },
    { 1, 300, 2, "sáng tác",          "composition and authoring" },
    { 1, 400, 0, "sức khỏe",          "health band" },
    { 1, 400, 1, "đồng cảm",          "empathy signal" },
    { 1, 400, 2, "nhịp sinh học",     "circadian rhythm" },
    { 1, 500, 0, "iot",               "IoT band" },
    { 1, 500, 1, "esp32",             "ESP32 MCU relay and sensors" },
    { 1, 500, 2, "phicomm r1",        "Phicomm R1 Linux speaker" },
};

typedef struct {
    uint8_t  domain;
    uint16_t concept;
    const char *term, *gloss, *rpn;
} ol_drq_t;

static const ol_drq_t OL_DRQ[] = {
    { 0, 10, "drq_điều_kiện", "conditional core concept",   "v0 0 +" },
    { 1, 10, "drq_kế_hoạch",  "planning core concept",      "v0 v1 * 1 *" },
    { 2, 10, "drq_ngữ_ý",     "semantic core concept",      "v0 v1 + 0 +" },
};

void ol_init(omni_lexicon_t *lx, const char *dag_store_path) {
    if (!lx) return;
    memset(lx, 0, sizeof(*lx));
    for (size_t i = 0; i < OL_MAX_ENTRIES; i++) lx->entries[i].merged_into = OL_NO_ENTRY;
    if (dag_store_path && dag_store_path[0])
        snprintf(lx->dag_path, sizeof(lx->dag_path), "%.511s", dag_store_path);
}

int ol_seed_all(omni_lexicon_t *lx) {
    if (!lx) return -1;
    if (lx->count > 0) return 0; /* already seeded (idempotent no-op) */

    /* L1 ontology: technical bands + life bands 1.100..1.500 */
    for (size_t i = 0; i < sizeof(OL_ONTOLOGY) / sizeof(OL_ONTOLOGY[0]); i++) {
        const ol_seed_t *s = &OL_ONTOLOGY[i];
        if (lex_append(lx, s->domain, s->concept, s->structure,
                       derive_param(s->term, ""), OL_LAYER_ONTOLOGY,
                       s->term, s->gloss, "", "", OL_NO_ENTRY) < 0)
            return -1;
    }

    /* L2 DRQ core concepts, formula pre-simplified through the E-Graph */
    for (size_t i = 0; i < sizeof(OL_DRQ) / sizeof(OL_DRQ[0]); i++) {
        const ol_drq_t *s = &OL_DRQ[i];
        char canon[OL_MAX_CANON];
        canon[0] = '\0';
        if (rpn_canonical(s->rpn, canon, sizeof(canon)) != 0)
            snprintf(canon, sizeof(canon), "%s", s->rpn);
        int stru = next_structure(lx, s->domain, s->concept);
        if (stru < 0) return -1;
        if (lex_append(lx, s->domain, s->concept, (uint16_t)stru,
                       derive_param(s->term, canon), OL_LAYER_DRQ,
                       s->term, s->gloss, canon, s->rpn, OL_NO_ENTRY) < 0)
            return -1;
    }

    /* L4 morphogenesis: deterministic variant seeds for every DRQ concept. */
    static const char *const MORPH_SUFFIX[2] = { "_b", "_c" };
    size_t base = lx->count;
    for (size_t i = 0; i < base; i++) {
        ol_entry_t *p = &lx->entries[i];
        if (p->layer != OL_LAYER_DRQ) continue;
        for (int k = 0; k < 2; k++) {
            int stru = next_structure(lx, p->domain, p->concept);
            if (stru < 0) return -1;
            char term[OL_MAX_TERM];
            snprintf(term, sizeof(term), "%s%s", p->term, MORPH_SUFFIX[k]);
            char gloss[OL_MAX_GLOSS];
            snprintf(gloss, sizeof(gloss), "%s variant %d", p->gloss, k + 1);
            int idx = lex_append(lx, p->domain, p->concept, (uint16_t)stru,
                                 derive_param(term, p->canon), OL_LAYER_MORPH,
                                 term, gloss, p->canon, p->rpn, (uint16_t)i);
            if (idx < 0) return -1;
        }
    }

    /* L3 DAG macro store: one leaf per entry, one composition per band
     * member (runs after morphogenesis so variants join the tree too). */
    if (lx->dag_path[0]) {
        uint32_t leaf[OL_MAX_ENTRIES];
        memset(leaf, 0, sizeof(leaf));
        for (size_t i = 0; i < lx->count; i++) {
            uint32_t id = 0;
            if (hdcmem_macro_append(lx->dag_path, (hdcmem_macro_t){ 0, 0 }, &id) != 0)
                return -1;
            leaf[i] = id;
            lx->entries[i].dag_id = id; /* roots keep their leaf id */
            lx->dag_nodes++;
        }
        for (size_t i = 0; i < lx->count; i++) {
            ol_entry_t *e = &lx->entries[i];
            if (e->structure == 0) continue; /* band root: leaf already stored */
            /* find band root (same domain+concept, structure 0) */
            size_t root = lx->count;
            for (size_t j = 0; j < lx->count; j++) {
                if (lx->entries[j].domain == e->domain &&
                    lx->entries[j].concept == e->concept &&
                    lx->entries[j].structure == 0) { root = j; break; }
            }
            if (root == lx->count) continue;
            hdcmem_macro_t comp = {
                (uint32_t)(leaf[root] + HDCMEM_MACRO_PRIMITIVES),
                (uint32_t)(leaf[i] + HDCMEM_MACRO_PRIMITIVES)
            };
            uint32_t id = 0;
            if (hdcmem_macro_append(lx->dag_path, comp, &id) != 0) return -1;
            e->dag_id = id; /* members point at their composition node */
            lx->dag_nodes++;
        }
    }
    return 0;
}

/* ---- Minting ---------------------------------------------------------------- */
int ol_mint(omni_lexicon_t *lx, uint8_t domain, uint16_t concept, uint8_t layer,
            const char *term, const char *gloss, const char *formula_rpn,
            uint16_t *idx_out) {
    if (!lx || !term || !term[0]) return -1;
    if (lx->count >= OL_MAX_ENTRIES) return -1;
    if (concept > 999u) return -1; /* domain uint8_t always < 256 */
    if (layer < OL_LAYER_ONTOLOGY || layer > OL_LAYER_PLA) return -1;

    char canon[OL_MAX_CANON];
    canon[0] = '\0';
    const char *rpn = "";
    if (formula_rpn && formula_rpn[0]) {
        if (rpn_canonical(formula_rpn, canon, sizeof(canon)) != 0) return -1;
        rpn = formula_rpn;
    }
    int stru = next_structure(lx, domain, concept);
    if (stru < 0) return -1;
    uint16_t param = derive_param(term, canon);
    int idx = lex_append(lx, domain, concept, (uint16_t)stru, param, layer,
                         term, gloss ? gloss : "", canon, rpn, OL_NO_ENTRY);
    if (idx < 0) return -1;
    lx->minted++;
    if (idx_out) *idx_out = (uint16_t)idx;
    return 0;
}

/* ---- Autophagy (self-eating duplicate merger) ------------------------------- */
size_t ol_autophagy(omni_lexicon_t *lx, size_t *pairs_checked) {
    if (!lx) return 0;
    size_t checked = 0, merged = 0;
    for (size_t i = 0; i < lx->count; i++) {
        if (!lx->entries[i].alive) continue;
        for (size_t j = i + 1; j < lx->count; j++) {
            if (!lx->entries[j].alive) continue;
            ol_entry_t *a = &lx->entries[i], *b = &lx->entries[j];
            checked++;
            int dup = 0;
            /* Exact definition match always merges (same meaning, two codes). */
            if (a->gloss[0] && strcmp(a->gloss, b->gloss) == 0) {
                dup = 1;
            } else {
                /* HDC 2048-bit similarity gate (>= 0.90 => hamming <= 204)
                 * THEN E-Graph subtree isomorphism of the minted formulas. */
                int ham = hdc_hamming(&a->hdc, &b->hdc);
                if (ham <= 204 && a->rpn[0] && b->rpn[0] &&
                    rpn_iso(a->rpn, b->rpn)) {
                    dup = 1;
                }
            }
            if (dup) {
                b->alive = 0;
                b->merged_into = (uint16_t)i;
                merged++;
            }
        }
    }
    lx->autophagy_merged += merged;
    if (pairs_checked) *pairs_checked = checked;
    return merged;
}

int ol_lookup_code(const omni_lexicon_t *lx, uint8_t domain, uint16_t con,
                   uint16_t stru, uint16_t par, size_t *idx_out) {
    if (!lx) return -1;
    for (size_t i = 0; i < lx->count; i++) {
        const ol_entry_t *e = &lx->entries[i];
        if (e->domain == domain && e->concept == con &&
            e->structure == stru && e->param == par) {
            if (idx_out) *idx_out = i;
            return 0;
        }
    }
    return -1;
}

/* ---- Layer 5: canonical manifest, PLA index, SLH-DSA signature ------------- */
size_t ol_index_bytes(const omni_lexicon_t *lx, char *out, size_t cap) {
    if (!lx || !out || cap == 0) return 0;
    size_t pos = 0;
    out[0] = '\0';
    for (size_t i = 0; i < lx->count; i++) {
        const ol_entry_t *e = &lx->entries[i];
        if (!e->alive) continue;
        int n = snprintf(out + pos, cap - pos,
                         "%u.%03u.%03u.%03u|%u|%s|%s|%s\n",
                         (unsigned)e->domain, (unsigned)e->concept,
                         (unsigned)e->structure, (unsigned)e->param,
                         (unsigned)e->layer, e->term, e->gloss, e->canon);
        if (n < 0 || (size_t)n >= cap - pos) break;
        pos += (size_t)n;
    }
    return pos;
}

static uint64_t pack_code(uint8_t domain, uint16_t con, uint16_t stru, uint16_t par) {
    return ((uint64_t)domain << 30) | ((uint64_t)con << 20) |
           ((uint64_t)stru << 10) | (uint64_t)par;
}

static size_t leb128_enc(uint64_t v, uint8_t *out, size_t cap) {
    size_t n = 0;
    do {
        uint8_t b = (uint8_t)(v & 0x7Fu);
        v >>= 7;
        if (v) b |= 0x80u;
        if (n >= cap) return 0;
        out[n++] = b;
    } while (v);
    return n;
}

static int leb128_dec(const uint8_t *in, size_t len, size_t *pos, uint64_t *v) {
    uint64_t acc = 0;
    unsigned shift = 0;
    while (*pos < len) {
        uint8_t b = in[(*pos)++];
        acc |= (uint64_t)(b & 0x7Fu) << shift;
        if (!(b & 0x80u)) { *v = acc; return 0; }
        shift += 7;
        if (shift > 63) return -1;
    }
    return -1;
}

static int cmp_u64(const void *a, const void *b) {
    uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
    return x < y ? -1 : (x > y ? 1 : 0);
}

size_t ol_pla_build(const omni_lexicon_t *lx, uint8_t *blob, size_t cap) {
    if (!lx || !blob || cap < 8) return 0;
    uint64_t codes[OL_MAX_ENTRIES];
    size_t n = 0;
    for (size_t i = 0; i < lx->count; i++) {
        const ol_entry_t *e = &lx->entries[i];
        if (!e->alive) continue;
        codes[n++] = pack_code(e->domain, e->concept, e->structure, e->param);
    }
    qsort(codes, n, sizeof(codes[0]), cmp_u64);
    size_t pos = 0;
    size_t hdr = leb128_enc((uint64_t)n, blob, cap);
    if (hdr == 0) return 0;
    pos = hdr;
    uint64_t prev = 0;
    for (size_t i = 0; i < n; i++) {
        uint64_t delta = codes[i] - prev;
        prev = codes[i];
        size_t w = leb128_enc(delta, blob + pos, cap - pos);
        if (w == 0) return 0;
        pos += w;
    }
    return pos;
}

int ol_pla_lookup(const uint8_t *blob, size_t len, uint64_t code, size_t *rank_out) {
    if (!blob || len == 0) return -1;
    size_t pos = 0;
    uint64_t n = 0;
    if (leb128_dec(blob, len, &pos, &n) != 0 || n > OL_MAX_ENTRIES) return -1;
    uint64_t codes[OL_MAX_ENTRIES];
    uint64_t prev = 0;
    for (uint64_t i = 0; i < n; i++) {
        uint64_t delta = 0;
        if (leb128_dec(blob, len, &pos, &delta) != 0) return -1;
        prev += delta;
        codes[i] = prev;
    }
    /* binary search over the decoded succinct index */
    size_t lo = 0, hi = (size_t)n;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2u;
        if (codes[mid] < code) lo = mid + 1u;
        else hi = mid;
    }
    if (lo >= (size_t)n || codes[lo] != code) return -1;
    if (rank_out) *rank_out = lo;
    return 0;
}

int ol_sign_index(const omni_lexicon_t *lx, const uint8_t seed48[48],
                  uint8_t pk_out[SLH_PK_BYTES], uint8_t sig_out[SLH_SIG_BYTES]) {
    if (!lx || !seed48 || !pk_out || !sig_out) return -1;
    static char idx[256u * 1024u];
    size_t n = ol_index_bytes(lx, idx, sizeof(idx));
    if (n == 0) return -1;
    static slh_pk_t pk;
    static slh_sk_t sk;
    static slh_sig_t sig;
    slh_keygen(seed48, &pk, &sk);
    if (slh_sign(&sk, NULL, (const uint8_t *)idx, n, &sig) != 0) return -1;
    memcpy(pk_out, pk.raw, SLH_PK_BYTES);
    memcpy(sig_out, sig.raw, SLH_SIG_BYTES);
    ct_memzero_pub(&sk, sizeof(sk));
    return 0;
}

int ol_verify_index(const omni_lexicon_t *lx, const uint8_t pk[SLH_PK_BYTES],
                    const uint8_t sig[SLH_SIG_BYTES]) {
    if (!lx || !pk || !sig) return 0;
    static char idx[256u * 1024u];
    size_t n = ol_index_bytes(lx, idx, sizeof(idx));
    if (n == 0) return 0;
    slh_pk_t p;
    slh_sig_t s;
    memcpy(p.raw, pk, SLH_PK_BYTES);
    memcpy(s.raw, sig, SLH_SIG_BYTES);
    return slh_verify(&p, (const uint8_t *)idx, n, &s) == 1;
}

/* ---- Persistence ------------------------------------------------------------ */
int ol_save(const omni_lexicon_t *lx, const char *path) {
    if (!lx || !path || !path[0]) return -1;
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    fprintf(f, "# vinext-omni-lexicon v9.0 count=%u\n", (unsigned)lx->count);
    fprintf(f, "v9counters minted=%u autophagy=%u dagnodes=%u\n",
            (unsigned)lx->minted, (unsigned)lx->autophagy_merged,
            (unsigned)lx->dag_nodes);
    for (size_t i = 0; i < lx->count; i++) {
        const ol_entry_t *e = &lx->entries[i];
        char hex[2u * (HDC_WORDS * 8u) + 1u];
        for (size_t w = 0; w < HDC_WORDS; w++)
            sprintf(hex + w * 16u, "%016llx", (unsigned long long)e->hdc.w[w]);
        int rc = fprintf(f, "%u|%u|%u|%u|%u|%u|%u|%u|%u|%s|%s|%s|%s|%s\n",
                         (unsigned)e->domain, (unsigned)e->concept,
                         (unsigned)e->structure, (unsigned)e->param,
                         (unsigned)e->layer, (unsigned)e->alive,
                         (unsigned)e->merged_into, (unsigned)e->dag_id,
                         (unsigned)e->morph_parent,
                         e->term, e->gloss, e->canon, e->rpn, hex);
        if (rc < 0) { fclose(f); return -1; }
    }
    fclose(f);
    return 0;
}

/* Feed one lexicon line (mutated in place, NUL-terminated, no trailing NL).
 * Shared by ol_load (FILE*) and ol_load_mem (in-memory buffer — v9.1 capsule
 * / sandbox hosts load seeds with zero file I/O). Returns 0 ok, -1 error. */
static int ol_feed_line(omni_lexicon_t *lx, char *line) {
    if (line[0] == '#' || line[0] == '\n' || line[0] == '\0') return 0;
    if (strncmp(line, "v9counters ", 11) == 0) {
        unsigned long long m = 0, a = 0, d = 0;
        if (sscanf(line, "v9counters minted=%llu autophagy=%llu dagnodes=%llu",
                   &m, &a, &d) == 3) {
            lx->minted = m;
            lx->autophagy_merged = a;
            lx->dag_nodes = d;
        }
        return 0;
    }
    if (lx->count >= OL_MAX_ENTRIES) return -1;
    char *fields[14];
    int nf = 0;
    char *p = line;
    fields[nf++] = p;
    while (*p && nf < 14) {
        if (*p == '|') { *p = '\0'; fields[nf++] = p + 1; }
        p++;
    }
    if (nf != 14) return -1;
    ol_entry_t *e = &lx->entries[lx->count];
    memset(e, 0, sizeof(*e));
    e->domain = (uint8_t)atoi(fields[0]);
    e->concept = (uint16_t)atoi(fields[1]);
    e->structure = (uint16_t)atoi(fields[2]);
    e->param = (uint16_t)atoi(fields[3]);
    e->layer = (uint8_t)atoi(fields[4]);
    e->alive = (uint8_t)atoi(fields[5]);
    e->merged_into = (uint16_t)atoi(fields[6]);
    e->dag_id = (uint32_t)atol(fields[7]);
    e->morph_parent = (uint16_t)atoi(fields[8]);
    snprintf(e->term, sizeof(e->term), "%s", fields[9]);
    snprintf(e->gloss, sizeof(e->gloss), "%s", fields[10]);
    snprintf(e->canon, sizeof(e->canon), "%s", fields[11]);
    snprintf(e->rpn, sizeof(e->rpn), "%s", fields[12]);
    if (strlen(fields[13]) != 2u * HDC_WORDS * 8u) return -1;
    for (size_t w = 0; w < HDC_WORDS; w++) {
        char chunk[17];
        memcpy(chunk, fields[13] + w * 16u, 16);
        chunk[16] = '\0';
        e->hdc.w[w] = strtoull(chunk, NULL, 16);
    }
    lx->count++;
    return 0;
}

int ol_load(omni_lexicon_t *lx, const char *path) {
    if (!lx || !path || !path[0]) return -1;
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    char line[2048];
    if (!fgets(line, sizeof(line), f)) { fclose(f); return -1; }
    if (strncmp(line, "# vinext-omni-lexicon", 21) != 0) { fclose(f); return -1; }
    memset(lx->entries, 0, sizeof(lx->entries));
    lx->count = 0;
    /* lx->dag_path is caller-owned and survives the reload. */
    while (fgets(line, sizeof(line), f)) {
        size_t len = strlen(line);
        while (len && (line[len - 1] == '\n' || line[len - 1] == '\r')) line[--len] = '\0';
        if (ol_feed_line(lx, line) != 0) { fclose(f); return -1; }
    }
    fclose(f);
    return 0;
}

/* v9.1: load a full lexicon image from a memory buffer (no filesystem). */
int ol_load_mem(omni_lexicon_t *lx, const char *buf, size_t len) {
    if (!lx || !buf || len < 21) return -1;
    if (strncmp(buf, "# vinext-omni-lexicon", 21) != 0) return -1;
    memset(lx->entries, 0, sizeof(lx->entries));
    lx->count = 0;
    size_t pos = 0;
    char line[2048];
    while (pos < len) {
        size_t n = 0;
        while (pos + n < len && buf[pos + n] != '\n' && n + 1 < sizeof(line))
            line[n] = buf[pos + n], n++;
        line[n] = '\0';
        pos += n;
        if (pos < len && buf[pos] == '\n') pos++;
        if (ol_feed_line(lx, line) != 0) return -1;
    }
    return 0;
}

size_t ol_to_json(const omni_lexicon_t *lx, char *out, size_t cap) {
    if (!lx || !out || cap == 0) return 0;
    size_t alive = 0, layers[6];
    memset(layers, 0, sizeof(layers));
    for (size_t i = 0; i < lx->count; i++) {
        const ol_entry_t *e = &lx->entries[i];
        if (e->alive) alive++;
        if (e->layer >= 1 && e->layer <= 5) layers[e->layer]++;
    }
    int n = snprintf(out, cap,
                     "{\"version\":\"9.0.0-omni\",\"entries\":%u,\"alive\":%u,"
                     "\"minted\":%u,\"autophagy_merged\":%u,\"dag_nodes\":%u,"
                     "\"layers\":{\"ontology\":%u,\"drq\":%u,\"morph\":%u},"
                     "\"pla_ready\":%s,\"slh_dsa_index\":%s}",
                     (unsigned)lx->count, (unsigned)alive,
                     (unsigned)lx->minted, (unsigned)lx->autophagy_merged,
                     (unsigned)lx->dag_nodes, (unsigned)layers[1],
                     (unsigned)layers[2], (unsigned)layers[4],
                     lx->count > 0 ? "true" : "false",
                     lx->count > 0 ? "true" : "false");
    if (n < 0) return 0;
    return (size_t)n >= cap ? cap - 1u : (size_t)n;
}
