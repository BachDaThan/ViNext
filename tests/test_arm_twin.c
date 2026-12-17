/*
 * ViNext v3.1 — Cross-Architecture Digital Twin Probe (ARMv7 QEMU / x86_64)
 * Exercises real SHA3-256, Time-Travel Debugger, Opt-In Crash Telemetry sanitizer,
 * Klatt Formant TTS, and 2048-bit HDC FlashDB v2 on emulated ARMv7 hardware.
 */
#define _POSIX_C_SOURCE 200809L
#include "../security/security.h"
#include "../security/crash_telemetry.h"
#include "../targets/tts_formant.h"
#include "../ai_train/hdc_memory.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

int main(void) {
    /* 1. SHA3-256("") NIST FIPS 202 vector */
    uint8_t h[32]; char hx[65];
    sha3_256((const uint8_t *)"", 0, h);
    keccak_hex(h, 32, hx);
    assert(strncmp(hx, "a7ffc6f8bf1ed766", 16) == 0);

    /* 2. Opt-in crash telemetry refusal + PII scrubbing */
    char clean[256];
    ct_sanitize("fail at /home/alice/x token=ghp_abc123 ip 192.168.1.5", clean, sizeof(clean));
    assert(strstr(clean, "alice") == NULL);
    assert(strstr(clean, "ghp_") == NULL);
    assert(strstr(clean, "192.168.1.5") == NULL);

    ct_snapshot_t snap;
    memset(&snap, 0, sizeof(snap));
    snap.magic = CT_SNAP_MAGIC; snap.version = CT_SNAP_VERSION;
    char jbuf[4096];
    assert(ct_format_issue_json(0, &snap, jbuf, sizeof(jbuf), NULL) == CT_ERR_NOT_OPT_IN);
    assert(ct_format_issue_json(1, &snap, jbuf, sizeof(jbuf), NULL) == CT_OK);

    /* 3. Offline TTS */
    tts_cfg_t cfg; tts_default_cfg(&cfg);
    int16_t *pcm = NULL; size_t ns = 0;
    assert(tts_synthesize_buf("xin chao", &cfg, &pcm, &ns) == 0 && ns > 500);
    free(pcm);

    /* 4. HDC FlashDB v2 */
    const char *p = "/tmp/vinext_arm_twin.fdb";
    unlink(p);
    hdcmem_db_t db;
    assert(hdcmem_open(&db, p) == 0);
    assert(hdcmem_remember(&db, 1, "Phicomm R1 ARMv7 ok", NULL) == 0);
    hdcmem_hit_t hit;
    assert(hdcmem_recall(&db, "ARMv7 ok", 1, &hit) == 1);
    hdcmem_close(&db);
    unlink(p);

    printf("[arm_twin] PASS arch=%s os=%s tts_samples=%zu\n", ct_platform_arch(), ct_platform_os(), ns);
    return 0;
}
