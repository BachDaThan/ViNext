/* ViNext v3.1 — iOS/macOS/tvOS C-ABI Bridge (strict C11) */
#include "vinext_ios.h"
#include "../../../targets/tts_formant.h"
#include "../../../graphics_physics/gp.h"
#include "../../../security/crash_telemetry.h"
#include <stdlib.h>
#include <string.h>

const char *vinext_ios_version(void) { return "8.0.0-vinext-apple"; }

size_t vinext_ios_tts(const char *utf8, float f0_hz, float speed, int16_t *out, size_t cap) {
    if (!utf8 || !out || cap == 0) return 0;
    tts_cfg_t cfg;
    tts_default_cfg(&cfg);
    if (f0_hz > 40.0f && f0_hz < 500.0f) cfg.base_f0_hz = f0_hz;
    if (speed > 0.3f && speed < 3.0f) cfg.speed = speed;
    int16_t *pcm = NULL;
    size_t n = 0;
    if (tts_synthesize_buf(utf8, &cfg, &pcm, &n) != 0 || !pcm) { free(pcm); return 0; }
    size_t cp = n < cap ? n : cap;
    memcpy(out, pcm, cp * sizeof(int16_t));
    free(pcm);
    return cp;
}

int vinext_ios_render_sdf(uint8_t *rgba, int w, int h, float yaw, float pitch, float dist, float morph) {
    if (!rgba || w <= 0 || h <= 0 || w > 1024 || h > 1024) return -1;
    sdf_render_rgba(rgba, w, h, yaw, pitch, dist, morph);
    return 0;
}

int vinext_ios_crash_json(int opt_in, const char *detail, char *out, size_t cap) {
    if (!opt_in) return CT_ERR_NOT_OPT_IN;
    ct_snapshot_t snap;
    memset(&snap, 0, sizeof(snap));
    snap.magic = CT_SNAP_MAGIC; snap.version = CT_SNAP_VERSION;
    snap.exit_code = 1; snap.fault_var = 0;
    memcpy(snap.component, "ios-swift", 10);
    if (detail) {
        size_t dl = strlen(detail);
        if (dl >= sizeof(snap.detail)) dl = sizeof(snap.detail) - 1;
        memcpy(snap.detail, detail, dl);
    }
    tt_init(&snap.trace);
    tt_exec_set(&snap.trace, 0, 1, "ios_exception");
    return ct_format_issue_json(1, &snap, out, cap, NULL);
}
