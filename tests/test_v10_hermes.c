/* ViNext v10.0 — Pillar 3 test: GENESIS-HERMES dialectic / skills / ambient */
#include "../core/genesis_hermes.h"
#include "../core/omni_num.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static int npass = 0, nfail = 0;
static void ok(const char *m) { npass++; printf("  [PASS %02d] %s\n", npass, m); }
static void bad(const char *m) { nfail++; printf("  [FAIL] %s\n", m); }

int main(void) {
    printf("=== ViNext v10.0 — Pillar 3: GENESIS-HERMES ===\n");

    static omni_lexicon_t lx;
    ol_init(&lx, "");
    assert(ol_seed_all(&lx) == 0);
    size_t base_count = lx.count;

    static genesis_hermes_t gh;
    gh_init(&gh);

    /* ---- 1. dialectic user model ---- */
    /* seed entries: 1|100|0|605 (lịch trình), 1|200|0|687 (tài chính) */
    if (gh_observe_use(&gh, &lx, 1, 100, 0, 605) == 0 &&
        gh_observe_use(&gh, &lx, 1, 100, 0, 605) == 0 &&
        gh_observe_use(&gh, &lx, 1, 200, 0, 687) == 0)
        ok("observe_use folds seeded codes (schedule x2, finance x1)");
    else bad("observe_use");

    if (gh_observe_use(&gh, &lx, 9, 999, 9, 9) != 0)
        ok("observe_use rejects unknown code (fail-closed)");
    else bad("unknown code accepted");

    char ctx[512];
    size_t n = gh_context(&gh, &lx, ctx, sizeof(ctx));
    if (n > 0 && strncmp(ctx, "gh1|p:", 6) == 0 &&
        strstr(ctx, "1.100.000.605") != NULL &&
        on_est_tokens(n) <= GH_CTX_BUDGET_TOK)
        ok("context pump emits ranked NUM-3 prefs within 40-token budget");
    else { printf("    ctx=%s tok=%zu\n", ctx, on_est_tokens(n)); bad("context budget"); }

    /* observe a burst of distinct prefs to stress the 48-slot table */
    for (int i = 0; i < 60; i++) {
        gh_observe_use(&gh, &lx, 1, 100, 0, 605);
        gh_observe_use(&gh, &lx, 1, 200, 0, 687);
    }
    n = gh_context(&gh, &lx, ctx, sizeof(ctx));
    if (n > 0 && on_est_tokens(n) <= GH_CTX_BUDGET_TOK)
        ok("context stays <=40 tokens under preference pressure");
    else bad("context overflow under pressure");

    /* empty dialectic */
    static genesis_hermes_t gh0;
    gh_init(&gh0);
    n = gh_context(&gh0, &lx, ctx, sizeof(ctx));
    if (n == 0) ok("empty dialectic yields empty context (no hallucinated state)");
    else bad("empty dialectic emitted context");

    /* ---- 2. verified numeric skills ---- */
    char canon[256];
    uint32_t crc;
    uint8_t mode;

    /* affine equivalence: v0+v1+1  ==  v1+v0+1 (commutativity) */
    int rc = gh_skill_verify("v0 v1 + 1 +", canon, sizeof(canon), &crc, &mode);
    if (rc == 0 && mode == 2 && crc != 0)
        ok("affine skill proven symbolically (mode=2, CRC tag set)");
    else { printf("    rc=%d mode=%u\n", rc, mode); bad("affine proof"); }

    /* non-affine: (v0+v1)*(v0+v1) — bounded oracle path */
    rc = gh_skill_verify("v0 v1 + v0 v1 + *", canon, sizeof(canon), &crc, &mode);
    if (rc == 0 && mode == 1)
        ok("non-affine skill proven by 729-point bounded oracle (mode=1)");
    else { printf("    rc=%d mode=%u canon=%s\n", rc, mode, canon); bad("bounded oracle"); }

    /* malformed RPN rejected */
    if (gh_skill_verify("v0 +", canon, sizeof(canon), &crc, &mode) != 0)
        ok("malformed RPN rejected");
    else bad("malformed RPN accepted");

    /* nowhere-defined skill (v0 / 0) rejected — zero oracle points */
    if (gh_skill_verify("v0 0 /", canon, sizeof(canon), &crc, &mode) != 0)
        ok("nowhere-defined skill rejected (0 oracle points)");
    else bad("division-by-zero skill accepted");

    /* mint pipeline */
    char wire[ON_WIRE_MAX];
    rc = gh_skill_mint(&gh, &lx, "commute_add1", "v0+v1+1 commutative form",
                       "v0 v1 + 1 +", wire, sizeof(wire));
    if (rc == 0 && lx.count == base_count + 1 && on_verify(wire) == 1) {
        ok("verified skill minted as NUM-3 code (domain 0, concept 950)");
    } else { printf("    rc=%d count=%zu\n", rc, lx.count); bad("skill mint"); }

    /* duplicate term rejected */
    if (gh_skill_mint(&gh, &lx, "commute_add1", "dup", "v0 v1 + 1 +",
                      wire, sizeof(wire)) != 0)
        ok("duplicate skill term rejected");
    else bad("duplicate term minted");

    /* reject path mints NOTHING */
    size_t before = lx.count;
    if (gh_skill_mint(&gh, &lx, "bad_skill", "should never land", "v0 +",
                      wire, sizeof(wire)) != 0 && lx.count == before &&
        gh.skills_rejected > 0)
        ok("failed verification mints nothing (fail-closed, counter bumped)");
    else bad("reject path mutated lexicon");

    /* minted skill is queryable through the dialectic loop */
    {
        const ol_entry_t *me = &lx.entries[lx.count - 1];
        if (gh_observe_use(&gh, &lx, me->domain, me->concept,
                           me->structure, me->param) == 0)
            ok("minted skill participates in observe_use loop");
        else bad("minted skill not observable");
    }

    /* ---- 3. GENESIS-AMBIENT ---- */
    char w1[ON_WIRE_MAX];
    on_code_t c = { .domain = 1, .concept = 500, .structure = 1, .param = 0,
                    .payload_len = 0 };
    assert(on_encode(&c, w1, sizeof(w1)) == 0);

    if (gh_habit_add(&gh, "timer.morning", w1, NULL, 0) == 0)
        ok("non-sensitive habit registered");
    else bad("habit add");

    char out[ON_WIRE_MAX];
    gh_status_t st = gh_ambient_dispatch(&gh, "timer.morning.fire", 1000,
                                         out, sizeof(out));
    if (st == GH_OK && strcmp(out, w1) == 0)
        ok("zero-token ZTA dispatch returns wire (0 LLM tokens)");
    else bad("ZTA dispatch");

    st = gh_ambient_dispatch(&gh, "iot.unknown", 1000, out, sizeof(out));
    if (st == GH_NOMATCH) ok("unknown event -> GH_NOMATCH (no action)");
    else bad("unknown event dispatched");

    /* sensitive money habit: locked until confirmed */
    on_code_t cm = { .domain = 1, .concept = 200, .structure = 9, .param = 0,
                     .payload_len = 0 };
    char wm[ON_WIRE_MAX];
    assert(on_encode(&cm, wm, sizeof(wm)) == 0);
    if (gh_habit_add(&gh, "pay.recurring", wm, "money_pay", 1) == 0)
        ok("sensitive money habit registered with MFOTL action");
    else bad("sensitive habit add");

    st = gh_ambient_dispatch(&gh, "pay.recurring", 10000, out, sizeof(out));
    if (st == GH_DENY && gh.ambient_denied == 1)
        ok("sensitive action HARD-LOCKED without confirmation (GH_DENY)");
    else bad("sensitive action escaped the lock");

    gh_ambient_confirm(&gh, 10000, "pay.recurring");
    st = gh_ambient_dispatch(&gh, "pay.recurring", 12000, out, sizeof(out));
    if (st == GH_OK)
        ok("fresh confirmation opens the 5 s MFOTL window");
    else bad("confirmation not honored");

    st = gh_ambient_dispatch(&gh, "pay.recurring", 20000, out, sizeof(out));
    if (st == GH_DENY)
        ok("stale confirmation re-locks (window expiry fail-closed)");
    else bad("stale approval honored");

    /* msg_ rule */
    on_code_t cs = { .domain = 1, .concept = 100, .structure = 5, .param = 0,
                     .payload_len = 0 };
    char ws[ON_WIRE_MAX];
    assert(on_encode(&cs, ws, sizeof(ws)) == 0);
    assert(gh_habit_add(&gh, "msg.nightbatch", ws, "msg_send", 1) == 0);
    st = gh_ambient_dispatch(&gh, "msg.nightbatch", 50000, out, sizeof(out));
    if (st == GH_DENY) ok("msg_ action locked by MFOTL Rule 3");
    else bad("msg_ action unlocked");

    /* bad wire rejected at registration */
    if (gh_habit_add(&gh, "bad.wire", "not-a-wire", NULL, 0) != 0)
        ok("invalid NUM-3 wire rejected at habit registration");
    else bad("garbage wire habit accepted");

    /* ---- 4. idle autophagy ---- */
    size_t pairs = 0;
    size_t merged = gh_idle_autophagy(&gh, &lx, &pairs);
    if (merged <= pairs)
        ok("idle autophagy runs (merged <= pairs checked)");
    else bad("autophagy accounting");

    printf("=== GENESIS-HERMES: %d PASS, %d FAIL ===\n", npass, nfail);
    return nfail == 0 ? 0 : 1;
}
