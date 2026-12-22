/* ViNext v10.0 — Pillar 5 test: OMNI-NARRATIVE + dynamic domain functor */
#include "../core/omni_narrative.h"
#include "../core/domain_functor.h"
#include "../core/omni_num.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static int npass = 0, nfail = 0;
static void ok(const char *m) { npass++; printf("  [PASS %02d] %s\n", npass, m); }
static void bad(const char *m) { nfail++; printf("  [FAIL] %s\n", m); }

int main(void) {
    printf("=== ViNext v10.0 — Pillar 5: OMNI-NARRATIVE ===\n");
    omni_narrative_t n;
    nrt_init(&n);

    /* ---- bi-temporal KG ---- */
    nrt_set_chapter(&n, 5);
    assert(nrt_assert(&n, "Alice", "knows", "Bob") == 0);
    if (nrt_query(&n, "Alice", "knows", "Bob", 5) == 1 &&
        nrt_query(&n, "Alice", "knows", "Bob", 9) == 1)
        ok("open window [5,inf) valid at ch5 and ch9");
    else bad("open window query");

    nrt_set_chapter(&n, 10);
    assert(nrt_close_triple(&n, "Alice", "knows", "Bob") == 0);
    if (nrt_query(&n, "Alice", "knows", "Bob", 7) == 1 &&
        nrt_query(&n, "Alice", "knows", "Bob", 10) == 0 &&
        nrt_query(&n, "Alice", "knows", "Bob", 12) == 0)
        ok("closed window [5,10) valid inside, invalid at/after end");
    else bad("closed window query");

    if (nrt_assert(&n, "|bad", "p", "o") != 0)
        ok("record separator in names rejected (fail-closed)");
    else bad("separator accepted");

    /* ---- anti-resurrection gate ---- */
    nrt_set_chapter(&n, 500);
    assert(nrt_assert(&n, "Alice", "lives_in", "Riverside") == 0);
    assert(nrt_kill(&n, "Alice", 500) == 0);
    if (nrt_query(&n, "Alice", "lives_in", "Riverside", 501) == 0)
        ok("death closes the character's open windows at ch500");
    else bad("dead window still open");

    if (nrt_gate_appear(&n, "Alice", 501) == 0 && n.gate_blocked == 1)
        ok("ch500 DEAD -> appearance at ch501 BLOCKED (DL UNSAT + MFOTL)");
    else bad("resurrection escaped the gate");

    if (nrt_gate_appear(&n, "Alice", 499) == 1)
        ok("appearance BEFORE death allowed (lifecycle SAT)");
    else bad("pre-death appearance blocked");

    if (nrt_kill(&n, "Alice", 500) != 0)
        ok("double-kill immutable (second kill rejected)");
    else bad("double kill accepted");

    if (nrt_resurrect(&n, "Alice", 490) != 0)
        ok("resurrection BEFORE death rejected (timeline impossible)");
    else bad("pre-death resurrect accepted");

    assert(nrt_resurrect(&n, "Alice", 510) == 0);
    if (nrt_gate_appear(&n, "Alice", 511) == 1)
        ok("approved comeback: appearance at ch511 allowed");
    else bad("approved comeback blocked");

    if (nrt_resurrect(&n, "Alice", 520) != 0)
        ok("resurrection is one-shot (second comeback rejected)");
    else bad("double resurrection accepted");

    /* exile gate */
    assert(nrt_exile(&n, "Mallory", 300) == 0);
    if (nrt_gate_appear(&n, "Mallory", 301) == 0)
        ok("EXILED character blocked after exile chapter");
    else bad("exiled character appeared");

    /* unknown character free pass */
    if (nrt_gate_appear(&n, "Nobody", 1) == 1)
        ok("never-died character appears freely");
    else bad("unknown character blocked");

    /* ---- foreshadowing ledger ---- */
    nrt_set_chapter(&n, 10);
    assert(nrt_plant(&n, "the locket", 100) == 0);
    if (nrt_plant(&n, "the locket", 120) != 0)
        ok("duplicate clue rejected");
    else bad("duplicate clue planted");
    if (nrt_plant(&n, "bad timing", 5) != 0)
        ok("payoff in the past rejected at plant time");
    else bad("past payoff planted");

    size_t resolved = 0;
    nrt_set_chapter(&n, 50);
    if (nrt_ledger_audit(&n, &resolved) == 0)
        ok("audit before payoff: 0 overdue");
    else bad("premature overdue");

    nrt_set_chapter(&n, 101);
    if (nrt_ledger_audit(&n, &resolved) == 1)
        ok("audit after missed payoff: 1 overdue (AI forgot the plant)");
    else bad("overdue not detected");

    assert(nrt_resolve(&n, "the locket") == 0);
    if (nrt_ledger_audit(&n, &resolved) == 0 && resolved == 1)
        ok("resolved clue leaves the overdue set");
    else bad("resolve accounting");

    /* ---- Voice DNA ---- */
    const char *alice_u[] = { "chào cậu, hôm nay trời đẹp",
                              "mình sẽ mang theo chiếc ổ khóa",
                              "gặp mình lúc bảy giờ nhé" };
    const char *bob_u[]   = { "báo cáo đã gửi sếp rồi",
                              "máy chủ gặp sự cố",
                              "tôi sẽ vá lỗi ngay" };
    const char *fake_u[]  = { "xin chào các bạn", "hôm nay trời mưa" };
    assert(nrt_voice_enroll(&n, "Alice", alice_u, 3) == 0);
    assert(nrt_voice_enroll(&n, "Bob", bob_u, 3) == 0);

    int d_same = nrt_voice_match(&n, "Alice", alice_u, 3);
    int d_diff = nrt_voice_match(&n, "Alice", bob_u, 3);
    if (d_same == 0 && d_diff > 700)
        ok("Voice DNA: identical set dist=0, foreign set dist>700");
    else { printf("    same=%d diff=%d\n", d_same, d_diff); bad("voice distance"); }

    int idx = nrt_voice_identify(&n, alice_u, 3, &d_same);
    if (idx >= 0 && strcmp(n.cast[idx].name, "Alice") == 0)
        ok("voice identify maps utterances to Alice");
    else bad("voice identify");
    idx = nrt_voice_identify(&n, fake_u, 2, &d_diff);
    if (idx == -1)
        ok("impostor voice fail-closed (no match above threshold)");
    else bad("impostor matched");

    /* ---- anti-AI-slop ---- */
    const char *clean = "Alice opens the door and walks into the rain. "
                        "She counts the steps to the bridge, then waits.";
    const char *slop =
        "In today's fast-paced world, it's important to note that the "
        "tapestry of destiny unfolds! Unlock the potential of magic! "
        "It was a dark and stormy night... A testament to courage!";
    int sc = nrt_slop_score(clean), ss = nrt_slop_score(slop);
    if (sc < NRT_SLOP_THRESHOLD && ss >= NRT_SLOP_THRESHOLD)
        ok("anti-slop: clean prose passes, cliché salad >= threshold");
    else { printf("    clean=%d slop=%d\n", sc, ss); bad("slop threshold"); }

    /* ---- persistence ---- */
    const char *path = "/tmp/story_state_test.hfdb";
    assert(nrt_save(&n, path) == 0);
    omni_narrative_t n2;
    nrt_init(&n2);
    if (nrt_load(&n2, path) == 0 && n2.n_triples == n.n_triples &&
        n2.n_cast == n.n_cast && n2.n_ledger == n.n_ledger &&
        n2.mon.len == n.mon.len)
        ok("story_state save/load round-trip (triples+cast+ledger+events)");
    else bad("round-trip mismatch");

    /* Alice was resurrected at ch510 -> ch700 legal; Mallory stays exiled */
    if (nrt_gate_appear(&n2, "Alice", 700) == 1 &&
        nrt_gate_appear(&n2, "Mallory", 700) == 0)
        ok("gate survives restart: resurrected Alice in, exiled Mallory out");
    else bad("gate lost across restart");

    /* corrupt the file: flip one byte in a body */
    FILE *f = fopen(path, "rb");
    assert(f);
    static char img[65536];
    size_t got = fread(img, 1, sizeof(img), f);
    fclose(f);
    img[got / 2] = (img[got / 2] == 'x') ? 'y' : 'x';
    f = fopen(path, "wb");
    assert(f);
    fwrite(img, 1, got, f);
    fclose(f);
    nrt_init(&n2);
    if (nrt_load(&n2, path) != 0)
        ok("corrupt story_state rejected fail-closed (SHA3 line tags)");
    else bad("corrupt state loaded");

    /* ================= dynamic domain functor 11..255 ================= */
    printf("=== Dynamic Domain Functor 11..255 ===\n");
    static omni_lexicon_t lx;
    ol_init(&lx, "");
    assert(ol_seed_all(&lx) == 0);

    df_spec_t spec;
    df_spec_init(&spec, "kiosk", 0);
    spec.n_states = 3;
    spec.terminal = 1u << 2;                   /* state 2 = GOAL (no exits) */
    assert(df_add_edge(&spec, 0, 1, 1) == 0);   /* idle -coin-> paid */
    assert(df_add_edge(&spec, 1, 2, 2) == 0);   /* paid -press-> serve */

    int8_t rank[DF_MAX_STATES];
    if (df_verify(&spec, rank) == 0 &&
        rank[0] != DF_RANK_NONE && rank[1] != DF_RANK_NONE &&
        rank[0] > rank[1])
        ok("verified: reach + goal-state + DL ranking (rank[0] > rank[1])");
    else { printf("    r0=%d r1=%d r2=%d\n", rank[0], rank[1], rank[2]);
           bad("spec verify"); }

    /* deadlock state rejected */
    df_spec_t dl;
    df_spec_init(&dl, "stuck", 0);
    dl.n_states = 2;
    assert(df_add_edge(&dl, 0, 1, 1) == 0);
    /* state 1 has no outgoing edge */
    if (df_verify(&dl, rank) == -3)
        ok("deadlock state rejected (-3)");
    else bad("deadlock accepted");

    /* forbidden reachable rejected */
    df_spec_t fb;
    df_spec_init(&fb, "trap", 0);
    fb.n_states = 2;
    fb.forbidden = 1;
    assert(df_add_edge(&fb, 0, 1, 1) == 0);
    assert(df_add_edge(&fb, 1, 2, 0) == 0);
    if (df_verify(&fb, rank) == -2)
        ok("reachable forbidden state rejected (-2)");
    else bad("forbidden state reachable");

    /* unreachable state rejected */
    df_spec_t un;
    df_spec_init(&un, "isle", 0);
    un.n_states = 2;
    assert(df_add_edge(&un, 0, 1, 0) == 0);     /* self-loop only */
    if (df_verify(&un, rank) == -1)
        ok("unreachable object rejected (-1, functor not total)");
    else bad("unreachable state accepted");

    /* cycle: rejected when acyclic required, accepted otherwise */
    df_spec_t cy;
    df_spec_init(&cy, "loop", 0);
    cy.n_states = 2;
    cy.require_acyclic = 1;
    assert(df_add_edge(&cy, 0, 1, 1) == 0);
    assert(df_add_edge(&cy, 1, 2, 0) == 0);
    if (df_verify(&cy, rank) == -5)
        ok("cyclic domain rejected when ranking required (-5)");
    else bad("cycle accepted under require_acyclic");
    cy.require_acyclic = 0;
    if (df_verify(&cy, rank) == 0)
        ok("cyclic domain allowed when ranking not required (rank=-1)");
    else bad("cyclic domain rejected without requirement");

    /* ingest: allocate + synthesize + audit + mint */
    uint8_t dom = 0;
    char vn[4096];
    if (df_ingest(&spec, &lx, &dom, vn, sizeof(vn)) == 0 &&
        dom >= DF_DOMAIN_MIN &&
        strstr(vn, "fn df_step") != NULL &&
        strstr(vn, "fn df_rank") != NULL)
        ok("df_ingest: verify + synthesize + audit + mint (dynamic domain)");
    else { printf("    dom=%u\n", dom); bad("df_ingest"); }

    if (dom >= 11 && dom <= 15)
        ok("allocator honors directive range 11..255 (legacy slots empty)");
    else bad("domain outside directive range");

    /* minted root wire decodes in the dynamic domain */
    {
        size_t last = lx.count - 1;
        const ol_entry_t *e = &lx.entries[last];
        on_code_t c = { .domain = e->domain, .concept = e->concept,
                        .structure = e->structure, .param = e->param,
                        .payload_len = 0 };
        char wire[ON_WIRE_MAX];
        if (on_encode(&c, wire, sizeof(wire)) == 0 && on_verify(wire) == 1) {
            on_code_t d2;
            if (on_decode(wire, &d2) == 0 && d2.domain >= 11)
                ok("dynamic-domain root wire decodes (domain >= 11)");
            else bad("wire decode");
        } else bad("wire encode");
    }

    /* allocation is stable: second ingest takes the NEXT domain */
    uint8_t dom2 = 0;
    df_spec_t spec2;
    df_spec_init(&spec2, "gate", 0);
    spec2.n_states = 2;
    assert(df_add_edge(&spec2, 0, 1, 1) == 0);
    assert(df_add_edge(&spec2, 1, 2, 0) == 0);
    if (df_ingest(&spec2, &lx, &dom2, vn, sizeof(vn)) == 0 && dom2 != dom)
        ok("second dynamic domain gets a fresh code (elitist, no clobber)");
    else bad("domain reuse");

    /* unverified spec cannot be ingested (fail-closed) */
    uint8_t dom3 = 0xFF;
    df_spec_t bad_spec;
    df_spec_init(&bad_spec, "broken", 0);
    bad_spec.n_states = 2;
    assert(df_add_edge(&bad_spec, 0, 1, 1) == 0);  /* state1 deadlock */
    if (df_ingest(&bad_spec, &lx, &dom3, vn, sizeof(vn)) != 0 && dom3 == 0xFF)
        ok("unverified spec refused (no domain burned, no code minted)");
    else bad("broken spec ingested");

    printf("=== OMNI-NARRATIVE: %d PASS, %d FAIL ===\n", npass, nfail);
    return nfail == 0 ? 0 : 1;
}
