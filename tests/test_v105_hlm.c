#define _POSIX_C_SOURCE 200809L
/* ViNext v10.5 — HLM-DAG & Infinite Context Engine acceptance (C gate).
 *
 * Directive item5 (c): >=64 random leaves from events 1..5000 expand
 * byte-identical (SHA-256 proof), CRC tamper fail-closed, bi-temporal
 * no-drift — plus the RAM budget (<=8192 B), the <1 ms expand ceiling,
 * hot-5 + MFOTL constitution verbatim, and the activation wake window.
 *
 * Self-contained: no genesis/factions dependencies, own store paths
 * (build/hlm_test*), deterministic event mix. Links only the HDC stack,
 * SLH-DSA and the shared scratch arena.
 *
 * no-egress: gcc local, filesystem build/hlm_test* only.
 */
#include "../core/hlm_dag.h"
#include "../core/seed_atlas.h"          /* SA_HLM_* contract constants */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static int g_bad = 0;
#define CHECK(c, m) do { \
    if (!(c)) { fprintf(stderr, "FAIL: %s\n", m); g_bad++; } \
    else { printf("ok: %s\n", m); } \
} while (0)

static uint64_t now_ns(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec;
}

/* Deterministic long-session text (i%5 source mix), <=319 B. */
static uint32_t gen_event(uint32_t i, char *out, uint32_t cap, uint8_t *tag) {
    int r;
    switch (i % 5u) {
    case 0:
        *tag = (uint8_t)(i % 8u);
        r = snprintf(out, cap,
            "turn %u war cycle%u theme%u side=%u vs=%u win=%u score=%u:%u seq=%u",
            i, i % 12u, i % 4u, i % 4u, (i + 1u) % 4u, i % 4u,
            100u + (i % 97u), 80u + (i % 113u), i);
        break;
    case 1:
        *tag = (uint8_t)(i % 8u);
        r = snprintf(out, cap, "chapter%u claim%u holds mandate%u seq=%u",
                     i, i % 23u, i % 9u, i);
        break;
    case 2:
        *tag = 2u;
        r = snprintf(out, cap,
            "turn %u user: hlm expand page=%u ack=%u scope=%s seq=%u",
            i, i % SA_HLM_EVENTS, i % 7u, (i & 1u) ? "warm" : "cold", i);
        break;
    case 3:
        *tag = 3u;
        r = snprintf(out, cap,
            "src core/hlm_dag.c:%u: sa_scope_%s depth=%u ok=%u seq=%u",
            100u + (i % 800u), (i & 1u) ? "push" : "pop",
            (i / 8u) % 16u, (i % 13u) != 0u, i);
        break;
    default:
        *tag = (uint8_t)(i % 8u);
        r = snprintf(out, cap, "ev%u chronicle cycle%u event%u seq=%u",
                     i, i % 16u, i % 41u, i);
        break;
    }
    if (r <= 0) return 0u;
    return (uint32_t)(r < (int)cap ? r : (int)cap - 1);
}

int main(void) {
    /* fresh store each run (own paths — never touches committed data) */
    remove("build/hlm_test.bin");
    remove("build/hlm_test.idx");
    remove("build/hlm_test.slhsig");
    remove("build/hlm_test_verbose.txt");
    remove("build/hlm_test_wire.txt");

    static hlm_state_t h;
    CHECK(hlm_init(&h, "build/hlm_test", 1) == 0, "init (corpus on)");

    /* ---- constitution verbatim (hot tier) ---- */
    static const char *laws[4] = {
        "escrow_solvency=0", "conservation=65536",
        "gini_cap=45", "miners_floor=90",
    };
    size_t want = strlen(laws[0]) + strlen(laws[1]) + strlen(laws[2]) +
                  strlen(laws[3]) + 3;                    /* ';' joins */
    CHECK(hlm_set_constitution(&h, laws, 4) == 0 &&
          h.const_len == (uint16_t)want, "constitution packed verbatim");

    /* ---- ingest the deterministic long session +3 probes ---- */
    char text[320];
    uint32_t base = 1769000000u;
    uint32_t ingested = 0;
    for (uint32_t i = 0; i + 3u < SA_HLM_EVENTS; i++) {
        uint8_t tag = (uint8_t)(i % 8u);
        uint32_t len = gen_event(i, text, sizeof text, &tag);
        if (len == 0 || hlm_ingest(&h, text, len, base + i * 1000u,
                                   base + i * 1000u + (i % 7u) * 10u,
                                   tag) != 0) {
            CHECK(0, "ingest accepted");
            break;
        }
        ingested++;
    }
    CHECK(ingested == SA_HLM_EVENTS - 3u, "5000 long-session events");
    CHECK(hlm_ingest(&h, "conflict_probe v1 x=1", 21,
                     base + 6000000u, base + 6000000u, 3u) == 0 &&
          hlm_ingest(&h, "conflict_probe v2 x=9", 21,
                     base + 6000020u, base + 6000020u, 3u) == 0 &&
          hlm_ingest(&h, "ev0 backfill correction", 24,
                     base + 500u, base + 6100000u, 0u) == 0,
          "bi-temporal probes ingested");
    hlm_flush(&h);

    /* wire dump DURING the write session (hot ring lives in RAM only) */
    CHECK(hlm_dump_context(&h, "build/hlm_test_wire.txt") == 0,
          "wire dump written");

    uint8_t root[32];
    CHECK(hlm_close(&h, root) == 0, "close + SLH sign");
    uint32_t peak_close = h.peak_bytes;
    /* bi-temporal counters are session-scoped: hlm_open memsets the
     * state, so freeze them at close (same contract as phase5c) */
    uint32_t bi_c = h.bi_conflicts, bi_b = h.bi_backfills,
             bi_d = h.bi_drifts;
    CHECK(h.n_events == SA_HLM_EVENTS, "event count == 5003");
    CHECK(h.n_groups == SA_HLM_GROUPS, "group count == 626");
    CHECK(h.hot_fidelity == HLM_HOT_TURNS, "hot turns == 5");
    CHECK(peak_close <= HLM_STATE_BUDGET,
          "peak RAM <= 8192 B (state + transient)");
    CHECK(h.codec_in > 0 && h.codec_out <= h.codec_in,
          "cold codec out <= in");

    /* descriptor root must equal the canonical recompute (JS mirrors it) */
    uint8_t root2[32];
    hlm_descriptor_root(h.n_events, h.n_groups, HLM_HOT_TURNS, root2);
    CHECK(memcmp(root, root2, 32) == 0, "descriptor root reproducible");

    /* SHA-256 known vectors (the proof hash used by gate c) */
    uint8_t d[32];
    static const uint8_t sha_empty[32] = {
        0xe3,0xb0,0xc4,0x42,0x98,0xfc,0x1c,0x14,0x9a,0xfb,0xf4,0xc8,0x99,0x6f,
        0xb9,0x24,0x27,0xae,0x41,0xe4,0x64,0x9b,0x93,0x4c,0xa4,0x95,0x99,0x1b,
        0x78,0x52,0xb8,0x55 };
    hlm_sha256((const uint8_t *)"", 0, d);
    CHECK(memcmp(d, sha_empty, 32) == 0, "sha256 empty-vector");

    /* ---- reopen + gate (c):64 random leaves byte-identical ---- */
    CHECK(hlm_open(&h, "build/hlm_test.bin") == 0, "reopen verified store");
    uint32_t rstate = 0x5EED1055u, sha_t = 0, sha_m = 0, bad = 0;
    uint64_t max_ns = 0;
    uint32_t probe_page = 7;
    static uint8_t orig[320], again[320];
    for (int t = 0; t < 64; t++) {
        rstate = rstate * 1103515245u + 12345u;
        uint32_t page = (rstate >> 16) % SA_HLM_EVENTS;
        if (t == 0) probe_page = page;
        size_t olen = 0, alen = 0;
        uint64_t t0 = now_ns();
        int er = hlm_expand(&h, page, (char *)orig, sizeof orig, &olen);
        uint64_t ns = now_ns() - t0;
        if (ns > max_ns) max_ns = ns;
        if (er != 1) { bad++; continue; }
        sha_t++;
        if (hlm_expand(&h, page, (char *)again, sizeof again, &alen) != 1 ||
            alen != olen || memcmp(orig, again, olen) != 0) {
            bad++;
            continue;
        }
        uint8_t h1[32], h2[32];
        hlm_sha256(orig, olen, h1);
        hlm_sha256(again, alen, h2);
        if (memcmp(h1, h2, 32) == 0) sha_m++;
        else bad++;
    }
    CHECK(bad == 0 && sha_t >= 64 && sha_m == sha_t,
          "64 random leaves byte-identical (SHA-256 proof)");
    CHECK(max_ns < 500000ull, "expand < 0.5 ms (gate: <1 ms)");
    printf("     expand max = %llu ns\n", (unsigned long long)max_ns);

    /* ---- activation wakes the top2-3 leaves ---- */
    uint32_t leaves[8];
    uint32_t nleaf = 0;
    hlm_activate(&h, "widen oracle funding", leaves, 8, &nleaf);
    CHECK(nleaf >= 2 && nleaf <= 3, "activation wakes 2-3 leaves");
    CHECK(h.leaves_woke >= 2 && h.leaves_woke <= 3, "leaves_woke window");

    /* ---- bi-temporal audit: conflicts + backfill, zero drift ---- */
    CHECK(bi_c >= 1, "bi-temporal conflict detected (at close)");
    CHECK(bi_b >= 1, "backfill (late event-time) detected (at close)");
    CHECK(bi_d == 0, "bi-temporal zero drift");

    /* ---- event-byte tamper: reopen passes, expand fail-closed ---- */
    hlm_detach(&h);
    {
        FILE *f = fopen("build/hlm_test.bin", "r+b");
        if (!f) { CHECK(0, "tamper open"); return 1; }
        long off = (long)HLM_HDR_BYTES +
                   (long)probe_page * (long)HLM_SLOT_BYTES + 60;
        fseek(f, off, SEEK_SET);
        int c = fgetc(f);
        fseek(f, off, SEEK_SET);
        fputc(c ^ 0x40, f);
        fclose(f);
        CHECK(hlm_open(&h, "build/hlm_test.bin") == 0,
              "event tamper: header/idx/slh still verify");
        size_t tl = 0;
        int r = hlm_expand(&h, probe_page, (char *)orig, sizeof orig, &tl);
        CHECK(r == 0 && h.tamper_rejected >= 1,
              "event tamper: expand fail-closed on CRC");
        f = fopen("build/hlm_test.bin", "r+b");
        fseek(f, off, SEEK_SET);
        fputc(c, f);
        fclose(f);
        hlm_detach(&h);
        CHECK(hlm_open(&h, "build/hlm_test.bin") == 0, "restore + reopen");
        CHECK(hlm_expand(&h, probe_page, (char *)orig, sizeof orig, &tl) == 1,
              "restore: expand byte-identical again");
    }

    /* ---- index tamper: reopen must fail closed ---- */
    hlm_detach(&h);
    {
        FILE *f = fopen("build/hlm_test.idx", "r+b");
        if (!f) { CHECK(0, "idx tamper open"); return 1; }
        fseek(f, 10, SEEK_SET);
        int c = fgetc(f);
        fseek(f, 10, SEEK_SET);
        fputc(c ^ 0x08, f);
        fclose(f);
        CHECK(hlm_open(&h, "build/hlm_test.bin") == -1,
              "index tamper: reopen fail-closed");
        f = fopen("build/hlm_test.idx", "r+b");
        fseek(f, 10, SEEK_SET);
        fputc(c, f);
        fclose(f);
        CHECK(hlm_open(&h, "build/hlm_test.bin") == 0, "index restore");
    }

    /* ---- wire corpus contract: hot + constitution + warm lines ---- */
    {
        FILE *f = fopen("build/hlm_test_wire.txt", "rb");
        CHECK(f != NULL, "wire file exists");
        if (f) {
            char line[512];
            int hot = 0, cons = 0, warm = 0;
            while (fgets(line, sizeof line, f)) {
                if (strncmp(line, "H|", 2) == 0) hot++;
                else if (strncmp(line, "C|", 2) == 0) cons++;
                else if (strncmp(line, "W|", 2) == 0) warm++;
            }
            fclose(f);
            CHECK(hot == HLM_HOT_TURNS, "wire carries hot-5 verbatim");
            CHECK(cons == 1, "wire carries MFOTL constitution");
            CHECK(warm == (int)SA_HLM_GROUPS, "wire carries all warm nodes");
        }
    }

    /* ---- Black-Swan #1: truncated store write -> reopen fail-closed -- */
    hlm_detach(&h);
    {
        /* back up the index, then truncate it mid-file */
        FILE *f = fopen("build/hlm_test.idx", "rb");
        if (!f) { CHECK(0, "idx backup open"); return 1; }
        fseek(f, 0, SEEK_END);
        long sz = ftell(f);
        fseek(f, 0, SEEK_SET);
        static uint8_t bak[65536];
        if (sz <= 0 || sz > (long)sizeof bak) { fclose(f); CHECK(0, "idx size"); return 1; }
        if (fread(bak, 1, (size_t)sz, f) != (size_t)sz) { fclose(f); CHECK(0, "idx read"); return 1; }
        fclose(f);
        f = fopen("build/hlm_test.idx", "r+b");
        if (!f) { CHECK(0, "idx truncate open"); return 1; }
        if (ftruncate(fileno(f), sz / 2) != 0) { fclose(f); CHECK(0, "ftruncate"); return 1; }
        fclose(f);
        CHECK(hlm_open(&h, "build/hlm_test.bin") == -1,
              "truncated index: reopen fail-closed");
        f = fopen("build/hlm_test.idx", "r+b");
        if (!f) { CHECK(0, "idx restore open"); return 1; }
        if (fwrite(bak, 1, (size_t)sz, f) != (size_t)sz) { fclose(f); CHECK(0, "idx write"); return 1; }
        fclose(f);
        CHECK(hlm_open(&h, "build/hlm_test.bin") == 0, "truncation restore");
    }

    /* ---- Black-Swan #2: oversized-event flood -> bounded, rejected ---- */
    {
        static hlm_state_t hf;
        remove("build/hlm_flood.bin");
        remove("build/hlm_flood.idx");
        remove("build/hlm_flood.slhsig");
        remove("build/hlm_flood_verbose.txt");
        CHECK(hlm_init(&hf, "build/hlm_flood", 0) == 0, "flood store init");
        static char big[HLM_EVENT_MAX + 64];
        memset(big, 'A', sizeof big);
        CHECK(hlm_ingest(&hf, big, sizeof big, 1, 1, 0) == -1,
              "oversized event (>320 B) rejected fail-closed");
        /* count flood: ingest until the fixed capacity refuses */
        char line[64];
        uint32_t accepted = 0, refused = 0;
        for (uint32_t i = 0; i < HLM_MAX_EVENTS + 8u; i++) {
            int n = snprintf(line, sizeof line, "flood%u seq", i);
            if (hlm_ingest(&hf, line, (size_t)n, 10u + i, 10u + i, 1u) == 0)
                accepted++;
            else
                refused++;
        }
        CHECK(accepted == HLM_MAX_EVENTS && refused >= 8,
              "event-count flood stops at fixed capacity (no growth)");
        hlm_detach(&hf);
    }

    /* peak re-checked after full cycle (open resets the watermark) */
    CHECK(hlm_peak_bytes(&h) <= HLM_STATE_BUDGET, "post-open peak <= 8192");

    hlm_detach(&h);
    printf(g_bad ? "=== HLM SMOKE: %d FAIL ===\n" : "=== HLM SMOKE: ALL PASS ===\n",
           g_bad);
    return g_bad ? 1 : 0;
}
