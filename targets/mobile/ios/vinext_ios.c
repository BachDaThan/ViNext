/* ViNext v3.1 — iOS/macOS/tvOS C-ABI Bridge (strict C11) */
#include "vinext_ios.h"
#if defined(__has_include)
#  if __has_include("../../../targets/phantom_reality.h")
#    include "../../../targets/tts_formant.h"
#    include "../../../targets/phantom_reality.h"
#    include "../../../graphics_physics/gp.h"
#    include "../../../security/crash_telemetry.h"
#  else
#    include "../shared/targets/tts_formant.h"
#    include "../shared/targets/phantom_reality.h"
#    include "../shared/graphics_physics/gp.h"
#    include "../shared/security/crash_telemetry.h"
#  endif
#else
#  include "../../../targets/tts_formant.h"
#  include "../../../targets/phantom_reality.h"
#  include "../../../graphics_physics/gp.h"
#  include "../../../security/crash_telemetry.h"
#endif
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char *vinext_ios_version(void) { return "8.0.0-vinext-apple"; }

int vinext_ios_phantom_contract(char *out, size_t cap) {
    if (!out || cap == 0u) return -1;
    vn_phantom_edition_contract_t contract = vn_phantom_launcher_contract();
    int n = snprintf(out, cap,
                     "{\"abi\":\"0x%08x\",\"osEdition\":%u,\"launcherEdition\":%u,\"features\":%u}",
                     contract.abi_version, contract.os_edition,
                     contract.launcher_edition, contract.launcher_feature_mask);
    return n < 0 || (size_t)n >= cap ? -2 : 0;
}

int vinext_ios_device_profile(int device, int width, int height, int out_values[7]) {
    if (!out_values || device < 0 || device >= VN_DEVICE_CLASS_COUNT ||
        width <= 0 || width > UINT16_MAX || height <= 0 || height > UINT16_MAX) return -1;
    vn_device_profile_t profile;
    if (vn_device_profile((vn_device_class_t)device, (uint16_t)width,
                          (uint16_t)height, &profile) != 0) return -2;
    out_values[0] = (int)profile.grid_columns;
    out_values[1] = (int)profile.minimum_target_px;
    out_values[2] = (int)profile.safe_inset_x;
    out_values[3] = (int)profile.safe_inset_y;
    out_values[4] = (int)profile.prefer_grid;
    out_values[5] = (int)profile.prefer_dpad_focus;
    out_values[6] = (int)profile.input_mask;
    return 0;
}

int vinext_ios_route_input(int device, int input, int action, int code,
                           int x, int y, int axis_x, int axis_y, int out_values[7]) {
    if (!out_values || device < 0 || device >= VN_DEVICE_CLASS_COUNT ||
        input < VN_INPUT_TOUCH || input > VN_INPUT_GAMEPAD ||
        action < VN_ACTION_MOVE || action > VN_ACTION_AXIS ||
        code < 0 || code > UINT16_MAX || x < INT16_MIN || x > INT16_MAX ||
        y < INT16_MIN || y > INT16_MAX || axis_x < INT8_MIN || axis_x > INT8_MAX ||
        axis_y < INT8_MIN || axis_y > INT8_MAX) return -1;
    vn_ui_event_t event;
    int rc = vn_input_route((vn_device_class_t)device, (vn_input_type_t)input,
                            (vn_input_action_t)action, (uint16_t)code,
                            (int16_t)x, (int16_t)y, (int8_t)axis_x, (int8_t)axis_y, &event);
    if (rc < 0) return -2;
    out_values[0] = rc;
    out_values[1] = (int)event.type;
    out_values[2] = (int)event.x;
    out_values[3] = (int)event.y;
    out_values[4] = (int)event.axis_x;
    out_values[5] = (int)event.axis_y;
    out_values[6] = (int)event.consumed;
    return 0;
}

int vinext_ios_language_route(const char *utf8, int out_values[7]) {
    if (!utf8 || !out_values) return -1;
    vn_language_route_t route;
    if (vn_language_route(NULL, utf8, &route) != 0 || !isfinite(route.confidence)) return -2;
    out_values[0] = (int)route.language;
    out_values[1] = (int)lrintf(route.confidence * 1000000.0f);
    out_values[2] = (int)route.codepoints;
    out_values[3] = (int)route.decisive_script_codepoints;
    out_values[4] = (int)route.accepted;
    out_values[5] = (int)lrintf(route.conformal_p_value * 1000000.0f);
    out_values[6] = (int)route.conformal_candidates;
    return 0;
}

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
