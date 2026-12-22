/* ViNext v10.0 — bench: token cost of OMNI encodings vs verbose baselines.
 * Prints one JSON object to stdout; scripts/bench_omni_tokens.mjs computes
 * token estimates (on_est_tokens = ceil(bytes/4)) and the report. */
#define _POSIX_C_SOURCE 200809L
#include "../targets/omni_actuator.h"
#include "../core/omni_narrative.h"
#include "../core/omni_num.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void scenario(const char *name, size_t baseline, size_t packed) {
    printf("{\"name\":\"%s\",\"baseline_bytes\":%zu,\"packed_bytes\":%zu}",
           name, baseline, packed);
}

int main(void) {
    printf("{\"scenarios\":[");

    /* ---- 1. App-control: Set-of-Mark (48 marks, full screen) --------- */
    {
        static oa_mark_t marks[48];
        for (int i = 0; i < 48; i++) {
            marks[i].id = (uint16_t)(200 + i * 3);
            marks[i].role = (uint8_t)(i % 4);
            marks[i].x = (int16_t)((i % 8) * 120);
            marks[i].y = (int16_t)((i / 8) * 90);
            marks[i].w = 110;
            marks[i].h = 46;
            if (i % 3 == 0) snprintf(marks[i].label, OA_LABEL_MAX, "btn%d", i);
        }
        /* verbose baseline: GUI-agent style JSON per element */
        size_t base = 2;
        for (int i = 0; i < 48; i++) {
            char b[256];
            int w = snprintf(b, sizeof(b),
                 "%s{\"id\":%u,\"role\":\"role_%u\",\"x\":%d,\"y\":%d,"
                 "\"width\":%u,\"height\":%u,\"label\":\"%s\",\"visible\":true}",
                 i ? "," : "", (unsigned)marks[i].id,
                 (unsigned)marks[i].role, (int)marks[i].x, (int)marks[i].y,
                 (unsigned)marks[i].w, (unsigned)marks[i].h,
                 marks[i].label);
            base += w > 0 ? (size_t)w : 0;
        }
        char som[OA_SOM_OUT * 4];
        size_t packed = 0;
        if (oa_som_encode(marks, 48, som, sizeof(som)) == 0)
            packed = strlen(som);
        scenario("app_som_screen", base, packed);
    }

    printf(",");
    /* ---- 2. App-control: OS-CATALYST action run (48 actions) --------- */
    {
        static oa_action_t acts[48];
        for (int i = 0; i < 48; i++) {
            if (i % 4 == 3) { acts[i].verb = OA_ACT_KEY; acts[i].a = 40 + (i % 3); }
            else if (i % 7 == 5) {
                acts[i].verb = OA_ACT_SWIPE;
                acts[i].a = i * 7; acts[i].b = 100; acts[i].c = i * 7;
                acts[i].d = 600;
            } else {
                acts[i].verb = OA_ACT_TAP;
                acts[i].a = 50 + (i * 13) % 900;
                acts[i].b = 80 + (i * 29) % 500;
            }
        }
        char naive[4096];
        size_t base = 0;
        for (int i = 0; i < 48; i++) {
            int w;
            switch (acts[i].verb) {
            case OA_ACT_TAP:
                w = snprintf(naive + base, sizeof(naive) - base,
                             "tap(%d,%d);", acts[i].a, acts[i].b); break;
            case OA_ACT_SWIPE:
                w = snprintf(naive + base, sizeof(naive) - base,
                             "swipe(%d,%d,%d,%d);", acts[i].a, acts[i].b,
                             acts[i].c, acts[i].d); break;
            default:
                w = snprintf(naive + base, sizeof(naive) - base,
                             "key(%d);", acts[i].a); break;
            }
            if (w > 0) base += (size_t)w;
        }
        char cat[OA_CAT_OUT];
        size_t packed = 0;
        if (oa_catalyst_encode(acts, 48, cat, sizeof(cat)) == 0)
            packed = strlen(cat);
        scenario("app_action_run", base, packed);
    }

    printf(",");
    /* ---- 3. Game-control: cloud pulse (delta vs full telemetry) ------ */
    {
        oa_game_state_t prev = { .hp = 87, .mana = 40, .enemy_hp = 60,
                                 .x = 440, .y = 610, .cd = {1, 0, 3},
                                 .flags = 0x2 };
        oa_game_state_t cur = prev;
        cur.hp = 74; cur.mana = 33; cur.enemy_hp = 41;
        cur.x = 452; cur.y = 618; cur.cd[1] = 2;
        char full[512];
        int w = snprintf(full, sizeof(full),
            "{\"hp\":%d,\"mana\":%d,\"enemy_hp\":%d,\"pos\":{\"x\":%d,\"y\":%d},"
            "\"cooldowns\":[%u,%u,%u],\"flags\":%u,\"timestamp\":%llu}",
            cur.hp, cur.mana, cur.enemy_hp, cur.x, cur.y,
            (unsigned)cur.cd[0], (unsigned)cur.cd[1], (unsigned)cur.cd[2],
            cur.flags, 1766246400ULL);
        size_t base = w > 0 ? (size_t)w : 0;
        char sum[128];
        size_t packed = 0;
        if (oa_tactical_summary(&cur, &prev, sum, sizeof(sum)) == 0)
            packed = strlen(sum);
        scenario("game_cloud_pulse", base, packed);
    }

    printf(",");
    /* ---- 4. Game-control: 60 Hz frame delta (velocity vs raw) -------- */
    {
        /* raw baseline: shipping the whole frame diff (32x32 grayscale) */
        size_t base = 32 * 32;
        /* packed: SAD motion record "sad|vx|vy" produced by the reflex */
        static uint8_t prev[32 * 32], cur[32 * 32];
        uint32_t r = 424242;
        for (int i = 0; i < 32 * 32; i++) {
            r = r * 1664525u + 1013904223u;
            prev[i] = (uint8_t)(r >> 24);
        }
        for (int y = 0; y < 30; y++)
            for (int x = 0; x < 29; x++)
                cur[y * 32 + x] = prev[(y + 2) * 32 + (x + 3)];
        int vx = 0, vy = 0;
        char packed_s[64];
        size_t packed = 0;
        if (oa_sad_velocity(prev, cur, 32, 32, &vx, &vy) == 0) {
            int pw = snprintf(packed_s, sizeof(packed_s), "sad|%d|%d", vx, vy);
            packed = pw > 0 ? (size_t)pw : 0;
        }
        scenario("game_frame_delta", base, packed);
    }

    printf(",");
    /* ---- 5. Long-fiction: story_state blob (C save vs JSON) ---------- */
    {
        static omni_narrative_t n;
        nrt_init(&n);
        nrt_set_chapter(&n, 120);
        static const char *names[24] = {
            "Alice", "Bob", "Mallory", "Ivy", "Dorian", "Sera", "Kaito",
            "Lena", "Omar", "Priya", "Rus", "Tara", "Ulf", "Vera", "Wes",
            "Xiu", "Yara", "Zane", "Bram", "Cleo", "Dax", "Edda", "Finn",
            "Gwen" };
        for (int i = 0; i < 24; i++) nrt_voice_enroll(&n, names[i],
            (const char *[]){ "giọng mẫu một", "giọng mẫu hai" }, 2);
        for (int i = 0; i < 120; i++) {
            nrt_assert(&n, names[i % 24], "knows", names[(i + 7) % 24]);
            nrt_set_chapter(&n, 1 + i);
        }
        for (int i = 0; i < 10; i++) nrt_plant(&n, names[i], 200 + i);
        const char *p = "/tmp/bench_story.hfdb";
        size_t base = 0;
        if (nrt_save(&n, p) == 0) {
            FILE *f = fopen(p, "rb");
            if (f) {
                fseek(f, 0, SEEK_END);
                base = (size_t)ftell(f);
                fclose(f);
            }
        }
        /* verbose baseline: JSON story-state equivalent */
        size_t bj = 64;
        for (uint32_t i = 0; i < n.n_triples; i++) {
            const nrt_triple_t *t = &n.triples[i];
            char b[320];
            int w = snprintf(b, sizeof(b),
                ",{\"s\":\"%s\",\"p\":\"%s\",\"o\":\"%s\",\"ch\":[%u,%u]}",
                t->subj, t->pred, t->obj,
                t->chapter_start, t->chapter_end == NRT_OPEN_END ? 999999u : t->chapter_end);
            bj += w > 0 ? (size_t)w : 0;
        }
        for (uint32_t i = 0; i < n.n_cast; i++)
            bj += 96;                       /* char record estimate (JSON) */
        for (uint32_t i = 0; i < n.n_ledger; i++)
            bj += 80;                       /* ledger record estimate (JSON) */
        for (uint32_t i = 0; i < n.n_cast; i++)
            if (n.cast[i].voice_enrolled) bj += 512 + 32; /* voice DNA hex */
        bj += n.mon.len * 130;              /* MFOTL events as JSON */
        scenario("fiction_story_state", bj, base);
    }

    printf(",");
    /* ---- 6. Long-fiction: chapter query (full dump vs answer) -------- */
    {
        static omni_narrative_t n;
        nrt_init(&n);
        nrt_set_chapter(&n, 500);
        for (int i = 0; i < 60; i++) {
            char s[24], o[24];
            snprintf(s, sizeof(s), "char%02d", i);
            snprintf(o, sizeof(o), "char%02d", (i + 13) % 60);
            nrt_assert(&n, s, "meets", o);
        }
        /* verbose baseline: dump the whole chapter's window entries */
        size_t base = 64;
        for (uint32_t i = 0; i < n.n_triples; i++) {
            const nrt_triple_t *t = &n.triples[i];
            char b[256];
            int w = snprintf(b, sizeof(b),
                "{\"s\":\"%s\",\"p\":\"%s\",\"o\":\"%s\",\"start\":%u,"
                "\"end\":%u,\"alive\":%d}\n",
                t->subj, t->pred, t->obj, t->chapter_start,
                t->chapter_end == NRT_OPEN_END ? 0u : t->chapter_end,
                nrt_query(&n, t->subj, t->pred, t->obj, 500));
            base += w > 0 ? (size_t)w : 0;
        }
        /* packed: single answer line */
        char ans[64];
        int hit = nrt_query(&n, "char05", "meets", "char18", 500);
        int aw = snprintf(ans, sizeof(ans), "%d|char05.meets.char18@500",
                          hit);
        size_t packed = aw > 0 ? (size_t)aw : 0;
        scenario("fiction_chapter_query", base, packed);
    }

    printf("]}\n");
    return 0;
}
