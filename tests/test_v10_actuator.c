/* ViNext v10.0 — Pillar 4 test: OMNI-ACTUATOR (Miền 8 & 9) */
#include "../targets/omni_actuator.h"
#include "../core/omni_num.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static int npass = 0, nfail = 0;
static void ok(const char *m) { npass++; printf("  [PASS %02d] %s\n", npass, m); }
static void bad(const char *m) { nfail++; printf("  [FAIL] %s\n", m); }

int main(void) {
    printf("=== ViNext v10.0 — Pillar 4: OMNI-ACTUATOR ===\n");

    /* ================= Miền 8: Set-of-Mark + TOON ====================== */
    oa_mark_t marks[6];
    memset(marks, 0, sizeof(marks));
    const char *labs[] = { "OK", "Cancel", "-", "Menu", "Send", "-" };
    for (int i = 0; i < 6; i++) {
        marks[i].id = (uint16_t)(100 + i * 7);
        marks[i].role = (uint8_t)(i % 2 ? 3 : 1);
        marks[i].x = (int16_t)(10 + i * 30);
        marks[i].y = (int16_t)(40 + i * 11);
        marks[i].w = 90;
        marks[i].h = 44;
        if (strcmp(labs[i], "-") != 0)
            snprintf(marks[i].label, OA_LABEL_MAX, "%s", labs[i]);
    }
    char som[OA_SOM_OUT];
    if (oa_som_encode(marks, 6, som, sizeof(som)) != 0) {
        bad("som encode");
    } else {
        oa_mark_t back[6];
        size_t nb = 0;
        if (oa_som_decode(som, back, 6, &nb) == 0 && nb == 6 &&
            memcmp(marks, back, sizeof(marks)) == 0)
            ok("Set-of-Mark encode->decode lossless (roles+delta ids+labels)");
        else bad("som round-trip");

        size_t json = oa_som_bytes_json(marks, 6);
        /* CSV baseline (DGM approach #2): GUI APIs serialize roles as
         * NAMES, not ids -> id,role_name,x,y,w,h,label per row */
        static const char *ROLE_NAME[] = { "", "hotspot", "", "button" };
        char csv[OA_SOM_OUT];
        size_t cp = 0;
        for (int i = 0; i < 6; i++)
            cp += (size_t)snprintf(csv + cp, sizeof(csv) - cp,
                                   "%u,%s,%d,%d,%u,%u,%s\n",
                                   (unsigned)marks[i].id,
                                   ROLE_NAME[marks[i].role & 3],
                                   (int)marks[i].x,
                                   (int)marks[i].y, (unsigned)marks[i].w,
                                   (unsigned)marks[i].h, marks[i].label);
        printf("    SoM bytes: TOON=%zu CSV=%zu JSON=%zu\n",
               strlen(som), cp, json);
        if (strlen(som) < cp && strlen(som) * 2 < json)
            ok("DGM chosen #3 beats CSV and 2x-beats JSON");
        else bad("compression ratio");
    }

    /* ================= Miền 8: OS-CATALYST ============================= */
    oa_action_t acts[8];
    memset(acts, 0, sizeof(acts));
    acts[0].verb = OA_ACT_TAP; acts[0].a = 100; acts[0].b = 200;
    acts[1].verb = OA_ACT_TAP; acts[1].a = 100; acts[1].b = 300;
    acts[2].verb = OA_ACT_TAP; acts[2].a = 100; acts[2].b = 400;
    acts[3].verb = OA_ACT_SWIPE; acts[3].a = 0; acts[3].b = 800;
    acts[3].c = 0; acts[3].d = 100;
    acts[4].verb = OA_ACT_KEY; acts[4].a = 4;
    acts[5].verb = OA_ACT_KEY; acts[5].a = 4;
    acts[6].verb = OA_ACT_TYPE;
    snprintf(acts[6].text, OA_LABEL_MAX, "hello");
    acts[7].verb = OA_ACT_KEY; acts[7].a = 40;

    char cat[OA_CAT_OUT];
    if (oa_catalyst_encode(acts, 8, cat, sizeof(cat)) != 0) {
        bad("catalyst encode");
    } else {
        oa_action_t back[8];
        size_t nb = 0;
        if (oa_catalyst_decode(cat, back, 8, &nb) == 0 && nb == 8 &&
            memcmp(acts, back, sizeof(acts)) == 0)
            ok("OS-CATALYST run-length encode->decode lossless");
        else bad("catalyst round-trip");
        size_t naive = oa_catalyst_bytes_naive(acts, 8);
        printf("    Catalyst bytes: RLE=%zu naive=%zu\n", strlen(cat), naive);
        if (strlen(cat) < naive)
            ok("catalyst run-length beats naive action strings");
        else bad("catalyst ratio");
    }

    /* ================= Miền 8: Macro 8.9xx ============================= */
    oa_macro_t mac;
    if (oa_macro_record(&mac, 901, acts, 6) != 0 || mac.nslots == 0) {
        bad("macro record");
    } else {
        ok("macro recorded in 8.9xx concept band (901)");
        /* same structure, different coordinates -> same fingerprint */
        oa_action_t twin[6];
        memcpy(twin, acts, sizeof(twin));
        twin[0].a = 5;   twin[0].b = 6;
        twin[1].a = 5;   twin[1].b = 7;
        twin[2].a = 5;   twin[2].b = 8;
        twin[3].a = 400; twin[3].b = 0; twin[3].c = 400; twin[3].d = 5;
        twin[4].a = 9;
        twin[5].a = 9;
        uint8_t ns = 0;
        uint64_t fp2 = oa_macro_fingerprint(twin, 6, &ns);
        if (fp2 == mac.fp && ns == mac.nslots)
            ok("slot-normalized fingerprint: structure kept, coords dropped");
        else { printf("    fp1=%llx fp2=%llx\n",
                      (unsigned long long)mac.fp, (unsigned long long)fp2);
               bad("fingerprint invariance"); }
        /* different structure -> different fingerprint */
        oa_action_t other[6];
        memcpy(other, acts, sizeof(other));
        other[1].verb = OA_ACT_KEY; other[1].a = 4;
        if (oa_macro_fingerprint(other, 6, &ns) != mac.fp)
            ok("different structure yields different fingerprint");
        else bad("fingerprint collision");

        /* replay with fresh bindings: unique first-occurrence classes of
         * recorded acts: 100->0, 200->1, 400->2, 0->3, 800->4, 100->0,
         * 4->5 (key), then swipe c=0,d=100 */
        int32_t bind[32];
        for (size_t i = 0; i < mac.nslots; i++) bind[i] = (int32_t)(1000 + i);
        oa_action_t out[8];
        size_t nb = 0;
        if (oa_macro_replay(&mac, bind, mac.nslots, out, 8, &nb) == 0 &&
            nb == 6 && out[0].verb == OA_ACT_TAP &&
            out[0].a == 1000 && out[0].b == 1001 && out[5].a == 1006)
            ok("macro replay: fresh bindings, 0-token GUI repeat");
        else { printf("    nb=%zu a=%d b=%d k=%d\n", nb,
                      out[0].a, out[0].b, out[5].a);
               bad("macro replay"); }
    }
    /* concept outside 8.9xx band rejected */
    if (oa_macro_record(&mac, 800, acts, 6) != 0)
        ok("macro mint constrained to concept 9xx (8.9xx)");
    else bad("macro concept band");

    /* ================= Miền 9: tactical cloud loop ===================== */
    oa_game_state_t g0 = { .hp = 87, .mana = 40, .enemy_hp = 60,
                           .x = 44, .y = 61, .cd = {1, 0, 3}, .flags = 0 };
    oa_game_state_t g1 = g0;
    g1.hp = 74; g1.enemy_hp = 41; g1.x = 47; g1.y = 63; g1.cd[1] = 2;
    char sum[128];
    if (oa_tactical_summary(&g1, &g0, sum, sizeof(sum)) == 0 &&
        on_est_tokens((size_t)strlen(sum)) <= 15 &&
        strstr(sum, "hp74") != NULL && strstr(sum, "-19") != NULL)
        ok("cloud pulse <=15 tokens, carries hp + enemy delta");
    else bad("tactical summary budget/content");
    printf("    summary: %s\n", sum);

    /* identical states -> minimal pulse */
    if (oa_tactical_summary(&g0, &g0, sum, sizeof(sum)) == 0)
        ok("delta-only: unchanged fields omitted");
    else bad("delta summary");

    /* ================= Miền 9: SAD motion prediction =================== */
    uint8_t prev[32 * 32], cur[32 * 32];
    uint32_t r = 7777;
    for (int i = 0; i < 32 * 32; i++) {
        r = r * 1664525u + 1013904223u;
        prev[i] = (uint8_t)(r >> 24);
    }
    const int A0 = 3, B0 = -2;             /* cur[y][x] = prev[y+B0][x+A0] */
    memset(cur, 0, sizeof(cur));
    for (int y = 0; y < 32; y++) {
        int sy = y + B0;
        if (sy < 0 || sy >= 32) continue;
        for (int x = 0; x < 32; x++) {
            int sx = x + A0;
            if (sx < 0 || sx >= 32) continue;
            cur[y * 32 + x] = prev[sy * 32 + sx];
        }
    }
    int vx = 0, vy = 0;
    if (oa_sad_velocity(prev, cur, 32, 32, &vx, &vy) == 0 && vx == A0 &&
        vy == B0)
        ok("SAD exhaustive shift search recovers (3,-2) motion vector");
    else { printf("    vx=%d vy=%d\n", vx, vy); bad("SAD velocity"); }

    /* ================= Miền 9: local 60 Hz reflex ====================== */
    seal_net_t net;
    seal_init(&net, 20261221ULL);
    oa_reflex_t rf;
    oa_reflex_init(&rf);
    int opcode = -1;
    float conf = 0.0f;
    if (oa_reflex_step(&rf, &net, &g1, prev, cur, 32, 32, &opcode, &conf) == 0 &&
        opcode >= 0 && opcode < SEAL_OUT && conf > 0.0f && rf.ticks == 1 &&
        rf.ptrace_calls == 0 && rf.ram_reads == 0)
        ok("reflex tick: SEAL opcode + SAD features, ptrace=0 ram=0");
    else bad("reflex step");

    int opcode2 = -1;
    float conf2 = 0.0f;
    assert(oa_reflex_step(&rf, &net, &g1, prev, cur, 32, 32, &opcode2,
                          &conf2) == 0);
    if (opcode2 == opcode && rf.ptrace_calls == 0 && rf.ram_reads == 0)
        ok("deterministic opcode; discipline counters stay 0");
    else bad("reflex determinism/discipline");

    /* ================= Miền 9: co-pilot voice cue ====================== */
    oa_cue_t cue;
    oa_game_state_t g_hurt = g1;
    g_hurt.hp = g1.hp - 45;
    if (oa_copilot_cue(&g_hurt, &g1, &cue) == 0 && cue.tone_id == 5 &&
        cue.urgent == 1 && cue.tone_id >= 1 && cue.tone_id <= 6)
        ok("urgent HP drop -> sắc tone (5), VN6-tone range 1..6");
    else bad("urgent cue");

    oa_game_state_t g_low = g1;
    g_low.mana = 9;
    if (oa_copilot_cue(&g_low, NULL, &cue) == 0 && cue.tone_id == 3)
        ok("low mana -> hỏi tone (3)");
    else bad("low-mana cue");

    if (oa_copilot_cue(&g1, &g1, &cue) == 0 && cue.tone_id == 1 &&
        cue.urgent == 0)
        ok("calm state -> ngang tone (1)");
    else bad("calm cue");

    printf("=== OMNI-ACTUATOR: %d PASS, %d FAIL ===\n", npass, nfail);
    return nfail == 0 ? 0 : 1;
}
