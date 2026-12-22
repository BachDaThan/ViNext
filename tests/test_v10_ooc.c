/* ViNext v10.1 — Out-of-Core discipline test (directive item 1):
 *   - a 1,000-chapter story pushed entirely to FlashDB v2 (hdcmem),
 *     retrieved via semantic recall and rendered through a <=4 KB
 *     static context page (hdcmem_format_context),
 *   - Kolmogorov Pager serving >=512 keys with a strictly bounded
 *     <=8 KB payload RAM window (32 slots x 256 B), LRU-evicting on
 *     overflow — no malloc anywhere on the hot path.
 * no-egress; files live under build/ and are removed on success. */
#define _POSIX_C_SOURCE 200809L
#include "../ai_train/hdc_memory.h"
#include "../ai_train/kolmogorov_pager.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failed = 0, passed = 0;
#define CHECK(cond, msg) do { \
    if (cond) { passed++; } \
    else { failed++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, msg); } \
} while (0)

#define CHAPTERS      1000u
#define PAGE_CAP      4096u          /* 4 KB static context page          */
#define POOL_BYTES    8192u          /* <=8 KB pager payload window       */
#define SLOT_BYTES    256u           /* 32 x 256 = 8192                  */

static void test_flashdb_story(void) {
    const char *db_path = "build/ooc_story.db";
    remove(db_path);
    static hdcmem_db_t db;
    CHECK(hdcmem_open(&db, db_path) == 0, "flashdb open");
    uint32_t first_id = 0, last_id = 0;
    char text[256];
    int remembered = 0;
    for (uint32_t i = 0; i < CHAPTERS; i++) {
        snprintf(text, sizeof(text),
                 "Chuong %u: nhan vat di tim minh chung kho bau "
                 "cua thanh pho Den, bi loi nguyen so phan danh cho "
                 "nhung ai khong doc het truyen", i + 1u);
        uint32_t id = 0;
        if (hdcmem_remember(&db, 0, text, &id) == 0) {
            remembered++;
            if (i == 0) first_id = id;
            last_id = id;
        }
    }
    CHECK(remembered == (int)CHAPTERS, "all 1000 chapters remembered");
    CHECK(last_id >= first_id && remembered > 0, "ids assigned");

    hdcmem_hit_t hits[8];
    size_t nh = hdcmem_recall(&db, "thanh pho Den minh chung", 5, hits);
    CHECK(nh > 0, "semantic recall returns hits");
    CHECK(hits[0].similarity > 0.0f, "top hit has similarity");

    /* 4 KB static page: never exceeds the cap (out-of-core rendering) */
    static char page[PAGE_CAP];
    size_t written = hdcmem_format_context(&db, "thanh pho Den", 5,
                                           page, PAGE_CAP);
    CHECK(written > 0 && written < PAGE_CAP, "context page <=4KB");
    CHECK(strlen(page) < PAGE_CAP, "page NUL-terminated within cap");

    uint32_t macro_count = 0;
    (void)hdcmem_macro_count(db_path, &macro_count);   /* API present */
    hdcmem_close(&db);
    remove(db_path);
    printf("[ok] flashdb story=%u chapters recall=%zu page=%zuB\n",
           remembered, nh, written);
}

static void test_pager_window(void) {
    const char *store = "build/ooc_pager.kpgr";
    remove(store);
    static kpgr_t p;
    static uint8_t pool[POOL_BYTES];
    CHECK(kpgr_open(&p, store, pool, POOL_BYTES, SLOT_BYTES) == 0,
          "pager open");
    CHECK(p.ram_cap == POOL_BYTES && p.slot_size == SLOT_BYTES,
          "caller-bounded window");
    CHECK((uint32_t)p.num_slots * p.slot_size <= POOL_BYTES,
          "slots fit inside 8KB");

    char key[32], desc[64], payload[192];
    uint8_t mode = 0;
    uint32_t comp = 0;
    int put_ok = 0;
    /* KPGR_MAX_INDEX = 512: fill the whole index */
    for (uint32_t i = 0; i < KPGR_MAX_INDEX; i++) {
        snprintf(key, sizeof(key), "seed%04u", i);
        snprintf(desc, sizeof(desc), "chapter seed %u of the story arc", i);
        snprintf(payload, sizeof(payload),
                 "{\"chapter\":%u,\"arc\":\"hero-return\",\"beats\":%u}",
                 i, i % 17u);
        if (kpgr_put(&p, key, desc, (const uint8_t *)payload,
                     (uint32_t)strlen(payload) + 1u, &mode, &comp) == 0)
            put_ok++;
    }
    CHECK(put_ok == KPGR_MAX_INDEX, "512 keys persisted to flash");
    CHECK(p.count == KPGR_MAX_INDEX, "index full");
    CHECK(p.flash_bytes_written > 0 && p.flash_write_ops > 0,
          "flash telemetry");

    /* fetch must hit the bounded window and respect LRU eviction */
    snprintf(key, sizeof(key), "seed%04u", 7u);
    uint32_t len = 0;
    const uint8_t *raw = kpgr_fetch(&p, key, &len);
    CHECK(raw != NULL && len > 0, "fetch hit");
    if (raw) {
        CHECK(strstr((const char *)raw, "\"chapter\":7") != NULL,
              "payload content correct");
    }
    CHECK(p.ram_used <= POOL_BYTES, "RAM window never exceeds 8KB");
    /* churn: 33 distinct keys through 32 slots forces eviction */
    uint64_t ev_before = p.evictions;
    for (uint32_t i = 0; i < 33u; i++) {
        snprintf(key, sizeof(key), "seed%04u", 100u + i);
        len = 0;
        (void)kpgr_fetch(&p, key, &len);
    }
    CHECK(p.evictions > ev_before, "LRU evicts beyond 32 slots");
    CHECK(p.ram_used <= POOL_BYTES, "window bounded during churn");

    char stats[512];
    size_t n = kpgr_stats_json(&p, stats, sizeof(stats));
    CHECK(n > 0 && strstr(stats, "hits") != NULL, "stats json");
    kpgr_close(&p);
    remove(store);
    printf("[ok] pager keys=%u ram_used<=%u evictions=%llu stats=%zuB\n",
           (unsigned)p.count, (unsigned)p.ram_cap,
           (unsigned long long)p.evictions, n);
}

int main(void) {
    printf("=== v10.1 out-of-core suite ===\n");
    test_flashdb_story();
    test_pager_window();
    printf("V101_OOC_RESULT passed=%d failed=%d\n", passed, failed);
    return failed == 0 ? 0 : 1;
}
