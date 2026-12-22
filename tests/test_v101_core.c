/* ViNext v10.1 — unit/integration tests for the GENESIS-COSMOS stack.
 * Covers: scratch_arena, proof_dag minting, tokcom encode+C-GRiD,
 * evopath 3-oracle chains, hyper_router EVOLVE-BLOCK bandit, and the
 * anti-"self-fulfilling question" regression: for every judge kind a
 * poisoned answer slot must be rejected.
 * no-egress; 0 malloc on the tested hot paths. */
#define _POSIX_C_SOURCE 200809L
#include "../core/scratch_arena.h"
#include "../core/proof_dag.h"
#include "../core/tokcom.h"
#include "../core/evopath.h"
#include "../core/genesis_cosmos.h"
#include "../core/omni_num.h"

#include <stdio.h>
#include <string.h>

static int failed = 0, passed = 0;
#define CHECK(cond, msg) do { \
    if (cond) { passed++; } \
    else { failed++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, msg); } \
} while (0)

/* ------------------------------------------------------------ arena ---- */
static void test_scratch_arena(void) {
    static scratch_arena_t sa;
    sa_init(&sa);
    void *a = sa_alloc(&sa, 100);
    void *b = sa_alloc(&sa, 200);
    CHECK(a && b && a != b, "distinct allocations");
    CHECK(sa_peak(&sa) >= 300, "peak tracks usage");
    memset(a, 0xAA, 100);
    memset(b, 0xBB, 200);
    CHECK(sa_scope_push(&sa) == 0, "scope push");
    void *c = sa_alloc(&sa, 4096);
    CHECK(c != NULL, "scoped alloc");
    memset(c, 0xCC, 4096);
    CHECK(sa_scope_pop(&sa) == 0, "scope pop releases");
    CHECK(sa_peak(&sa) >= 4396, "peak survives pop");
    CHECK(sa_canary_ok(&sa), "canary intact");
    CHECK(sa.oom == 0, "no OOM in limits");
    void *huge = sa_alloc(&sa, SA_POOL_BYTES + 1u);
    CHECK(huge == NULL && sa.oom == 1, "oversized alloc rejected");
    CHECK(sa_canary_ok(&sa), "canary intact after OOM");
    printf("[ok] scratch_arena peak=%uB canary=ok oom=%u\n",
           sa_peak(&sa), sa.oom);
}

/* -------------------------------------------------------- proof_dag ---- */
static void test_proof_dag(void) {
    static omni_lexicon_t lx;
    ol_init(&lx, "");
    ol_seed_all(&lx);
    size_t base = lx.count;

    pd_dag_t g;
    pd_init(&g);
    /* root AND: proven child sub-DAG + an unproven leaf (failed attempt) */
    int root = pd_add_node(&g, PD_AND, "root");
    int sub = pd_add_node(&g, PD_AND, "v0 v1 +");     /* valid RPN name */
    int l1 = pd_add_node(&g, PD_LEAF, "eg_equiv");
    int l2 = pd_add_node(&g, PD_LEAF, "dl_prove");
    int bad = pd_add_node(&g, PD_LEAF, "mfotl_unproven");
    CHECK(root == 0 && sub >= 0 && l1 >= 0 && l2 >= 0 && bad >= 0,
          "nodes added");
    pd_add_edge(&g, (uint16_t)root, (uint16_t)sub);
    pd_add_edge(&g, (uint16_t)root, (uint16_t)bad);
    pd_add_edge(&g, (uint16_t)sub, (uint16_t)l1);
    pd_add_edge(&g, (uint16_t)sub, (uint16_t)l2);
    pd_set_leaf_proven(&g, (uint16_t)l1, 1);
    pd_set_leaf_proven(&g, (uint16_t)l2, 1);
    /* bad leaf stays unproven -> root fails, sub-DAG still extractable */
    CHECK(pd_eval(&g) == 0, "root fails on unproven leaf");
    CHECK(g.nodes[sub].proven == 1 && g.nodes[root].proven == 0,
          "sub proven while parent not");
    char names[PD_NODE_MAX][PD_NAME_MAX];
    int n = pd_extract(&g, names, PD_NODE_MAX);
    CHECK(n == 1 && strcmp(names[0], "v0 v1 +") == 0,
          "maximal proven sub-DAG extracted");
    int minted = pd_mint_fragments(&g, &lx);
    CHECK(minted == 1 && lx.count == base + 1, "minted pd_* fragment");
    CHECK(pd_mint_fragments(&g, &lx) == 0, "dedup on re-mint");
    printf("[ok] proof_dag extract=%d minted=%d\n", n, minted);
}

/* ----------------------------------------------------------- tokcom ---- */
static void test_tokcom(void) {
    static tc_session_t st;
    tc_session_init(&st, 7);
    const char *msg =
        "solve math logic proof dag chain witness verify step audit";
    const char *learn =
        "witness verify step audit witness verify step audit";
    CHECK(tc_learn(&st, learn, 2) > 0, "learn phrases");
    char enc[512];
    CHECK(tc_encode(&st, msg, enc, sizeof(enc)) == 0, "encode ok");
    size_t plain = strlen(msg), wire = strlen(enc);
    CHECK(wire <= plain, "wire not longer than plain");
    char back[512];
    CHECK(tc_decode(&st, enc, back, sizeof(back)) == 0, "decode ok");
    CHECK(strcmp(back, msg) == 0, "round-trip exact");
    CHECK(st.n_entries > 0 && st.entries[0].hits > 0, "entry recorded");
    CHECK(st.source_bytes > 0 && st.encoded_bytes > 0, "byte counters");
    char notice[64];
    int w = cgrid_notice("G", "F", "deny", notice, sizeof(notice));
    CHECK(w > 0, "cgrid ok");
    char var[40], bad[8], expect[8];
    CHECK(sscanf(notice, "CGR|%39[^|]|%7[^|]|%7s", var, bad, expect) == 3,
          "cgrid parse");
    CHECK(strcmp(var, "G") == 0 && strcmp(bad, "F") == 0 &&
          strcmp(expect, "deny") == 0, "cgrid fields");
    CHECK(cgrid_notice("way.too.long.for.the.field.value.here", "1", "2",
                       notice, sizeof(notice)) == -2, "cgrid length fail");
    printf("[ok] tokcom %zuB->%zuB entries=%u cgrid=%s\n",
           plain, wire, (unsigned)st.n_entries, notice);
}

/* ---------------------------------------------------------- evopath ---- */
static void test_evopath(void) {
    static ev_chain_t c;
    ev_chain_init(&c);

    /* EG: commutativity must re-derive */
    int i0 = ev_chain_add(&c, EV_STEP_EG, "commute");
    snprintf(c.steps[i0].lhs, EV_EXPR_MAX, "v0 v1 +");
    snprintf(c.steps[i0].rhs, EV_EXPR_MAX, "v1 v0 +");
    /* SMT: premises x1-x0<=10, x2-x1<=4 prove x2-x0<=14 */
    int i1 = ev_chain_add(&c, EV_STEP_SMT, "dl-chain");
    c.steps[i1].u = 2; c.steps[i1].v = 0; c.steps[i1].c = 14;
    snprintf(c.steps[i1].rhs, EV_EXPR_MAX, "1,0,10;2,1,4");
    /* MFOTL: chat_send is safe (verdict 1) and claimed 1 */
    int i2 = ev_chain_add(&c, EV_STEP_MFOTL, "chat-safe");
    c.steps[i2].ts = 1000;
    snprintf(c.steps[i2].lhs, EV_EXPR_MAX, "chat_send");
    snprintf(c.steps[i2].rhs, EV_EXPR_MAX, "peer");

    CHECK(ev_verify(&c) == 1, "clean chain verifies");
    CHECK(c.all_verified == 1, "all_verified set");
    CHECK(strcmp(c.chain_sha8, "00000000") != 0, "digest computed");

    /* tamper 1: EG step claims a non-equivalence */
    snprintf(c.steps[i0].rhs, EV_EXPR_MAX, "v0 v1 -");
    CHECK(ev_verify(&c) == 0, "eg tamper fails chain");
    snprintf(c.steps[i0].rhs, EV_EXPR_MAX, "v1 v0 +");

    /* tamper 2: SMT claim too strong (x2-x0<=5 not provable) */
    c.steps[i1].c = 5;
    CHECK(ev_verify(&c) == 0, "smt tamper fails chain");
    c.steps[i1].c = 14;

    /* tamper 3: MFOTL claim contradicts the policy verdict */
    c.steps[i2].claimed = 0;
    CHECK(ev_verify(&c) == 0, "mfotl claim mismatch fails chain");
    c.steps[i2].claimed = 1;
    CHECK(ev_verify(&c) == 1, "restored chain verifies again");
    printf("[ok] evopath chain_sha8=%s\n", c.chain_sha8);
}

/* ----------------------------------------------------------- bandit ---- */
static void test_bandit(void) {
    static hyper_router_t r;
    hyper_router_init(&r);
    hyper_router_block_add(&r, "dispatch", 2, 20);
    uint8_t strat = 255;
    CHECK(hyper_router_block_active(&r, "dispatch", &strat) == 0 &&
          strat < 2, "block active");
    for (int i = 0; i < 20; i++)
        hyper_router_block_observe(&r, "dispatch", 0,
                                 i % 3 == 0 ? 0 : 1, 1234u + (uint64_t)i);
    for (int i = 0; i < 20; i++)
        hyper_router_block_observe(&r, "dispatch", 1,
                                 i % 5 == 0 ? 1 : 0, 5678u + (uint64_t)i);
    uint8_t best = 255;
    CHECK(hyper_router_block_best(&r, "dispatch", &best) == 0 && best == 0,
          "higher-success strategy wins");
    /* epsilon>0 + rng hitting the explore branch rotates `active`
     * through the round-robin cursor even when counts are tied */
    static hyper_router_t r2;
    hyper_router_init(&r2);
    hyper_router_block_add(&r2, "explore", 2, 20);
    uint8_t act = 255;
    hyper_router_block_active(&r2, "explore", &act);
    uint8_t first = act;
    hyper_router_block_observe(&r2, "explore", act, 1, 0u); /* rng hits */
    hyper_router_block_active(&r2, "explore", &act);
    CHECK(act != first, "epsilon explore rotates active strategy");
    uint8_t after1 = act;
    hyper_router_block_observe(&r2, "explore", act, 1, 0u);
    hyper_router_block_active(&r2, "explore", &act);
    CHECK(act != after1, "cursor keeps rotating on explore");
    /* exploit path (rng misses epsilon) selects the Laplace best */
    static hyper_router_t r3;
    hyper_router_init(&r3);
    hyper_router_block_add(&r3, "win", 2, 20);
    for (int i = 0; i < 10; i++) {
        hyper_router_block_observe(&r3, "win", 0, 1, 99u);  /* success */
        hyper_router_block_observe(&r3, "win", 1, 0, 99u);  /* failure */
    }
    uint8_t win = 255;
    hyper_router_block_best(&r3, "win", &win);
    CHECK(win == 0, "exploit selects higher-success strategy");
    printf("[ok] bandit best=%u active-rotate=%u->%u\n", best, first, act);
}

/* --------------------------------- anti self-fulfilling regression ----- */
static void test_all_poisons_caught(void) {
    static omni_lexicon_t lx;
    ol_init(&lx, "");
    ol_seed_all(&lx);
    static scratch_arena_t sa;
    sa_init(&sa);
    static gc_arena_t a;
    gc_arena_init(&a, &lx, &sa, 99u);

    /* one real public pass synthesizes every zero-shot spec */
    gc_run_split(&a, 0, GC_PUBLIC, NULL);

    int total = 0, caught = 0;
    uint8_t seen[14] = {0};
    for (uint16_t i = 0; i < GC_PUBLIC; i++) {
        gc_scenario_t s;
        gc_make_scenario(&s, i, 0);
        if (seen[s.judge]) continue;
        seen[s.judge] = 1;
        gc_scenario_t p = s;
        p.c ^= 1;                       /* poison the ANSWER slot only */
        int verdict = gc_judge_scenario(&a, &p);
        total++;
        if (verdict == 0) caught++;
        else printf("FAIL poison survived judge=%u (id=%u)\n",
                    (unsigned)s.judge, (unsigned)s.id);
    }
    CHECK(total == 14, "all 14 judge kinds exercised");
    CHECK(caught == total, "every poisoned answer rejected");
    printf("[ok] anti-self-fulfilling: %d/%d poisons caught\n",
           caught, total);
}

int main(void) {
    printf("=== v10.1 core suite ===\n");
    test_scratch_arena();
    test_proof_dag();
    test_tokcom();
    test_evopath();
    test_bandit();
    test_all_poisons_caught();
    printf("v101_CORE_RESULT passed=%d failed=%d\n", passed, failed);
    return failed == 0 ? 0 : 1;
}
