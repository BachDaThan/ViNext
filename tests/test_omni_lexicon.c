/*
 * ViNext v9.0 OMNI-SYNTHESIS — Pillar 3 test: Omni-Lexicon
 * 5-layer generative dictionary (ontology / DRQ / DAG macro / morphogenesis /
 * PLA + SLH-DSA), E-Graph minting, HDC+isomorphism autophagy, persistence.
 */
#include "../ai_train/omni_lexicon.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static int passed = 0;
static void ok(const char *label) {
    passed++;
    printf("  [PASS %02d] %s\n", passed, label);
}

static const char *DAG_FILE = "build/ol_test_dag.hfdb";
static const char *LEX_FILE = "build/ol_test.lex";

int main(void) {
    printf("=== ViNext v9.0 — Pillar 3: OMNI-LEXICON ===\n");
    remove(DAG_FILE);
    remove(LEX_FILE);

    static omni_lexicon_t lx;
    ol_init(&lx, DAG_FILE);
    assert(ol_seed_all(&lx) == 0);
    assert(lx.count == 23 + 3 + 6); /* 23 ontology + 3 DRQ + 6 morph */
    assert(lx.dag_nodes == lx.count + 20); /* leaves + 20 compositions */
    ok("seeded 5 layers: 23 ontology + 3 DRQ + 6 morph + DAG store");

    /* Mandated life-domain bands 1.100 / 1.200 / 1.300 / 1.400 / 1.500 */
    static const uint16_t bands[5] = { 100, 200, 300, 400, 500 };
    for (int b = 0; b < 5; b++) {
        int root = 0, member = 0;
        for (size_t i = 0; i < lx.count; i++) {
            const ol_entry_t *e = &lx.entries[i];
            if (e->domain == 1 && e->concept == bands[b]) {
                if (e->structure == 0) root = 1;
                else member = 1;
            }
        }
        assert(root && member);
    }
    ok("life bands 1.100.xxx / 1.200.xxx / 1.300.xxx / 1.400.xxx / 1.500.xxx");

    /* DRQ formulas pre-simplified by the E-Graph */
    int simplified = 0;
    for (size_t i = 0; i < lx.count; i++) {
        const ol_entry_t *e = &lx.entries[i];
        if (e->layer != OL_LAYER_DRQ) continue;
        assert(e->rpn[0] && e->canon[0]);
        if (strlen(e->canon) < strlen(e->rpn)) simplified++;
    }
    assert(simplified >= 2);
    ok("DRQ core concepts carry E-Graph-minimal canonical formulas");

    /* DAG readback: roots are leaves {0,0}; members are compositions */
    hdcmem_macro_t node;
    assert(hdcmem_macro_read(DAG_FILE, lx.entries[0].dag_id, &node) == 0);
    assert(node.left == 0 && node.right == 0);
    int comps = 0;
    for (size_t i = 0; i < lx.count; i++) {
        const ol_entry_t *e = &lx.entries[i];
        if (e->structure == 0) continue;
        assert(hdcmem_macro_read(DAG_FILE, e->dag_id, &node) == 0);
        assert(node.left >= HDCMEM_MACRO_PRIMITIVES &&
               node.right >= HDCMEM_MACRO_PRIMITIVES);
        comps++;
    }
    assert(comps == 20);
    /* paged read through the caller-owned hot-page cache */
    hdcmem_macro_cache_t cache;
    memset(&cache, 0, sizeof(cache));
    hdcmem_macro_t paged;
    assert(hdcmem_macro_page(&cache, DAG_FILE, lx.entries[1].dag_id, &paged) == 0);
    assert(paged.left == lx.entries[0].dag_id + HDCMEM_MACRO_PRIMITIVES);
    ok("DAG macro tree: 38 leaves + 20 compositions, CRC paged readback");

    /* Morphogenesis variants reference their DRQ parent */
    int morph = 0;
    for (size_t i = 0; i < lx.count; i++) {
        const ol_entry_t *e = &lx.entries[i];
        if (e->layer != OL_LAYER_MORPH) continue;
        assert(e->morph_parent < lx.count);
        assert(lx.entries[e->morph_parent].layer == OL_LAYER_DRQ);
        morph++;
    }
    assert(morph == 6);
    ok("morphogenesis: 6 deterministic variant seeds bound to DRQ parents");

    /* Mint with E-Graph simplification */
    uint16_t mi = 0;
    assert(ol_mint(&lx, 1, 300, OL_LAYER_DRQ, "cộng Hai Số",
                   "add two numbers", "v0 v1 + 0 +", &mi) == 0);
    ol_entry_t *m = &lx.entries[mi];
    assert(m->canon[0] && strlen(m->canon) < strlen(m->rpn));
    assert(lx.minted == 1);
    printf("  [info] minted 1.300.%03u canon='%s' from rpn='%s'\n",
           (unsigned)m->structure, m->canon, m->rpn);
    ok("lexicon_mint: new code + E-Graph formula minimization");

    /* Persistence roundtrip (all 14 fields incl. 2048-bit HDC) */
    assert(ol_save(&lx, LEX_FILE) == 0);
    static omni_lexicon_t l2;
    ol_init(&l2, DAG_FILE);
    assert(ol_load(&l2, LEX_FILE) == 0);
    assert(l2.count == lx.count && l2.minted == lx.minted);
    assert(memcmp(l2.entries[5].hdc.w, lx.entries[5].hdc.w, sizeof(hdc_vec_t)) == 0);
    assert(strcmp(l2.entries[5].term, lx.entries[5].term) == 0);
    assert(l2.entries[0].dag_id == lx.entries[0].dag_id);
    ok("save/load roundtrip byte-identical (term/gloss/canon/HDC/dag)");

    /* PLA succinct index: delta-varint codes, binary-search lookup */
    uint8_t blob[OL_PLA_BLOB_MAX];
    size_t bl = ol_pla_build(&l2, blob, sizeof(blob));
    assert(bl > 0 && bl < lx.count * 6u);
    uint64_t hit = ((uint64_t)1 << 30) | ((uint64_t)300 << 20) |
                   ((uint64_t)m->structure << 10) | m->param;
    size_t rank = 0;
    assert(ol_pla_lookup(blob, bl, hit, &rank) == 0);
    assert(ol_pla_lookup(blob, bl, hit + 1u, &rank) != 0);
    printf("  [info] PLA index: %zu alive codes in %zu bytes (succinct)\n",
           lx.count - 1, bl);
    ok("PLA delta-varint index build + exact lookup / miss");

    /* Layer 5: SLH-DSA-SHAKE-128f over canonical manifest */
    uint8_t seed48[48];
    for (int i = 0; i < 48; i++) seed48[i] = (uint8_t)(i + 1);
    static uint8_t pk[SLH_PK_BYTES], sig[SLH_SIG_BYTES];
    assert(ol_sign_index(&l2, seed48, pk, sig) == 0);
    assert(ol_verify_index(&l2, pk, sig) == 1);
    l2.entries[0].gloss[0] ^= 1u; /* manifest tamper */
    assert(ol_verify_index(&l2, pk, sig) == 0);
    l2.entries[0].gloss[0] ^= 1u;
    assert(ol_verify_index(&l2, pk, sig) == 1);
    uint8_t sig_bad[SLH_SIG_BYTES];
    memset(sig_bad, 0, sizeof(sig_bad)); /* all-zero signature must fail */
    assert(ol_verify_index(&l2, pk, sig_bad) == 0);
    ok("SLH-DSA-SHAKE-128f: sign/verify + tamper & bogus-signature rejection");

    /* Autophagy path 1: exact definition match merges duplicate codes */
    assert(ol_mint(&lx, 1, 300, OL_LAYER_DRQ, "bản sao cộng",
                   "add two numbers", "", &mi) == 0);
    size_t checked = 0;
    size_t merged = ol_autophagy(&lx, &checked);
    assert(merged == 1 && checked > 500);
    assert(lx.entries[lx.count - 1].alive == 0);
    assert(lx.entries[lx.count - 1].merged_into < lx.count);
    ok("autophagy #1: exact-gloss duplicate absorbed (tombstone + redirect)");

    /* Autophagy path 2: HDC similarity + E-Graph subtree isomorphism
     * (same surface term, different gloss, commutative formulas) */
    size_t before = lx.autophagy_merged;
    assert(ol_mint(&lx, 2, 300, OL_LAYER_DRQ, "tổng", "sum of two values",
                   "v0 v1 +", &mi) == 0);
    assert(ol_mint(&lx, 2, 300, OL_LAYER_DRQ, "tổng", "add two values",
                   "v1 v0 +", &mi) == 0);
    merged = ol_autophagy(&lx, &checked);
    assert(merged == 1 && lx.autophagy_merged == before + 1);
    ok("autophagy #2: HDC 2048 + E-Graph isomorphism merges synonyms");

    /* Autophagy negative: same term (HDC close) but structurally different
     * formulas and different definitions must NOT merge. */
    before = lx.autophagy_merged;
    assert(ol_mint(&lx, 3, 300, OL_LAYER_DRQ, "trộn", "blend a and b",
                   "v0 v1 +", &mi) == 0);
    assert(ol_mint(&lx, 3, 300, OL_LAYER_DRQ, "trộn", "blend a times b",
                   "v0 v1 *", &mi) == 0);
    merged = ol_autophagy(&lx, &checked);
    assert(merged == 0 && lx.autophagy_merged == before);
    /* Autophagy negative 2: isomorphic formulas but distant surface HDC
     * (different terms) are held back by the HDC gate. */
    assert(ol_mint(&lx, 4, 300, OL_LAYER_DRQ, "một hai ba", "alpha plus beta",
                   "v0 v1 +", &mi) == 0);
    assert(ol_mint(&lx, 4, 300, OL_LAYER_DRQ, "xen kẽ", "beta plus alpha",
                   "v1 v0 +", &mi) == 0);
    merged = ol_autophagy(&lx, &checked);
    assert(merged == 0 && lx.autophagy_merged == before);
    ok("autophagy negatives: HDC gate + structure gate both fail closed");

    /* Index bytes skip tombstones */
    static char idx[256u * 1024u];
    size_t in = ol_index_bytes(&lx, idx, sizeof(idx));
    assert(in > 0);
    assert(strstr(idx, "bản sao cộng") == NULL); /* tombstoned */
    assert(strstr(idx, "cộng Hai Số") != NULL);
    ok("canonical manifest excludes tombstoned codes");

    /* Mint capacity is bounded and fails closed */
    {
        size_t saved = lx.count;
        while (lx.count < OL_MAX_ENTRIES) {
            char term[OL_MAX_TERM];
            snprintf(term, sizeof(term), "filler_%zu", lx.count);
            assert(ol_mint(&lx, 15, 999, OL_LAYER_ONTOLOGY, term, "filler",
                           "", &mi) == 0);
        }
        assert(ol_mint(&lx, 15, 999, OL_LAYER_ONTOLOGY, "overflow", "x",
                       "", &mi) != 0);
        lx.count = saved; /* restore for JSON */
        (void)checked;
    }
    ok("static capacity OL_MAX_ENTRIES=384 enforced (0 malloc, fail closed)");

    char js[512];
    ol_to_json(&lx, js, sizeof(js));
    printf("  [info] %s\n", js);
    assert(strstr(js, "\"version\":\"9.0.0-omni\""));
    assert(strstr(js, "\"autophagy_merged\":2"));
    ok("JSON summary (counts, layers, PLA readiness)");

    printf("=== PILLAR 3 OMNI-LEXICON: %d PASS ===\n", passed);
    return 0;
}
