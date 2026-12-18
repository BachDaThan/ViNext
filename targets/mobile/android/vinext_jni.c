/*
 * ViNext v3.1 — Android JNI Native Bridge (C11)
 * Compiles with Android NDK (arm64-v8a / armeabi-v7a / x86_64) via CMakeLists.txt,
 * and is syntax-checked in CI with -Wall -Wextra -Werror against standard jni.h ABI.
 */
#include <jni.h>
#include <stdint.h>
#include <stdio.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#if defined(__has_include)
#  if __has_include("../../../targets/phantom_reality.h")
#    include "../../../targets/tts_formant.h"
#    include "../../../targets/phantom_reality.h"
#    include "../../../ai_train/hdc_memory.h"
#    include "../../../graphics_physics/gp.h"
#    include "../../../security/crash_telemetry.h"
#  else
#    include "../shared/targets/tts_formant.h"
#    include "../shared/targets/phantom_reality.h"
#    include "../shared/ai_train/hdc_memory.h"
#    include "../shared/graphics_physics/gp.h"
#    include "../shared/security/crash_telemetry.h"
#  endif
#else
#  include "../../../targets/tts_formant.h"
#  include "../../../targets/phantom_reality.h"
#  include "../../../ai_train/hdc_memory.h"
#  include "../../../graphics_physics/gp.h"
#  include "../../../security/crash_telemetry.h"
#endif

JNIEXPORT jstring JNICALL
Java_ai_vinext_ViNextBridge_nativeVersion(JNIEnv *env, jclass cls) {
    (void)cls;
    return (*env)->NewStringUTF(env, "8.0.0-vinext-android");
}

JNIEXPORT jstring JNICALL
Java_ai_vinext_ViNextBridge_nativePhantomContract(JNIEnv *env, jclass cls) {
    (void)cls;
    vn_phantom_edition_contract_t contract = vn_phantom_launcher_contract();
    char json[160];
    int n = snprintf(json, sizeof(json),
                     "{\"abi\":\"0x%08x\",\"osEdition\":%u,\"launcherEdition\":%u,\"features\":%u}",
                     contract.abi_version, contract.os_edition,
                     contract.launcher_edition, contract.launcher_feature_mask);
    if (n <= 0 || (size_t)n >= sizeof(json)) return NULL;
    return (*env)->NewStringUTF(env, json);
}

JNIEXPORT jintArray JNICALL
Java_ai_vinext_ViNextBridge_nativeDeviceProfile(JNIEnv *env, jclass cls,
                                                jint device, jint width, jint height) {
    (void)cls;
    if (device < 0 || device >= VN_DEVICE_CLASS_COUNT || width <= 0 || width > UINT16_MAX ||
        height <= 0 || height > UINT16_MAX) return NULL;
    vn_device_profile_t profile;
    if (vn_device_profile((vn_device_class_t)device, (uint16_t)width,
                          (uint16_t)height, &profile) != 0) return NULL;
    jint values[7] = { (jint)profile.grid_columns, (jint)profile.minimum_target_px,
                       (jint)profile.safe_inset_x, (jint)profile.safe_inset_y,
                       (jint)profile.prefer_grid, (jint)profile.prefer_dpad_focus,
                       (jint)profile.input_mask };
    jintArray result = (*env)->NewIntArray(env, 7);
    if (result) (*env)->SetIntArrayRegion(env, result, 0, 7, values);
    return result;
}

JNIEXPORT jintArray JNICALL
Java_ai_vinext_ViNextBridge_nativeRouteInput(JNIEnv *env, jclass cls,
                                              jint device, jint input, jint action, jint code,
                                              jint x, jint y, jint axisX, jint axisY) {
    (void)cls;
    if (device < 0 || device >= VN_DEVICE_CLASS_COUNT || input < 0 || input > VN_INPUT_GAMEPAD ||
        action < 0 || action > VN_ACTION_AXIS || code < 0 || code > UINT16_MAX ||
        x < INT16_MIN || x > INT16_MAX || y < INT16_MIN || y > INT16_MAX ||
        axisX < INT8_MIN || axisX > INT8_MAX || axisY < INT8_MIN || axisY > INT8_MAX) return NULL;
    vn_ui_event_t event;
    int rc = vn_input_route((vn_device_class_t)device, (vn_input_type_t)input,
                            (vn_input_action_t)action, (uint16_t)code,
                            (int16_t)x, (int16_t)y, (int8_t)axisX, (int8_t)axisY, &event);
    if (rc < 0) return NULL;
    jint values[7] = { (jint)rc, (jint)event.type, (jint)event.x, (jint)event.y,
                       (jint)event.axis_x, (jint)event.axis_y, (jint)event.consumed };
    jintArray result = (*env)->NewIntArray(env, 7);
    if (result) (*env)->SetIntArrayRegion(env, result, 0, 7, values);
    return result;
}

JNIEXPORT jintArray JNICALL
Java_ai_vinext_ViNextBridge_nativeLanguageRoute(JNIEnv *env, jclass cls, jstring jtext) {
    (void)cls;
    if (!jtext) return NULL;
    const char *text = (*env)->GetStringUTFChars(env, jtext, NULL);
    if (!text) return NULL;
    vn_language_route_t route;
    int rc = vn_language_route(NULL, text, &route);
    (*env)->ReleaseStringUTFChars(env, jtext, text);
    if (rc != 0) return NULL;
    jint values[7] = { (jint)route.language, (jint)lrintf(route.confidence * 1000000.0f),
                       (jint)route.codepoints, (jint)route.decisive_script_codepoints,
                       (jint)route.accepted, (jint)lrintf(route.conformal_p_value * 1000000.0f),
                       (jint)route.conformal_candidates };
    jintArray result = (*env)->NewIntArray(env, 7);
    if (result) (*env)->SetIntArrayRegion(env, result, 0, 7, values);
    return result;
}

JNIEXPORT jshortArray JNICALL
Java_ai_vinext_ViNextBridge_nativeTtsSynthesize(JNIEnv *env, jclass cls,
                                                jstring jtext, jfloat f0, jfloat speed) {
    (void)cls;
    if (!jtext) return NULL;
    const char *text = (*env)->GetStringUTFChars(env, jtext, NULL);
    if (!text) return NULL;
    tts_cfg_t cfg;
    tts_default_cfg(&cfg);
    if (f0 > 40.0f && f0 < 500.0f) cfg.base_f0_hz = f0;
    if (speed > 0.3f && speed < 3.0f) cfg.speed = speed;
    int16_t *pcm = NULL;
    size_t n = 0;
    int rc = tts_synthesize_buf(text, &cfg, &pcm, &n);
    (*env)->ReleaseStringUTFChars(env, jtext, text);
    if (rc != 0 || !pcm) { free(pcm); return NULL; }
    jshortArray arr = (*env)->NewShortArray(env, (jsize)n);
    if (arr && n > 0) (*env)->SetShortArrayRegion(env, arr, 0, (jsize)n, (const jshort *)pcm);
    free(pcm);
    return arr;
}

JNIEXPORT jbyteArray JNICALL
Java_ai_vinext_ViNextBridge_nativeRenderSdfRgba(JNIEnv *env, jclass cls,
                                                jint w, jint h, jfloat yaw, jfloat pitch,
                                                jfloat dist, jfloat morph) {
    (void)cls;
    if (w <= 0 || h <= 0 || w > 1024 || h > 1024) return NULL;
    size_t sz = (size_t)w * (size_t)h * 4u;
    uint8_t *rgba = (uint8_t *)malloc(sz);
    if (!rgba) return NULL;
    sdf_render_rgba(rgba, (int)w, (int)h, yaw, pitch, dist, morph);
    jbyteArray arr = (*env)->NewByteArray(env, (jsize)sz);
    if (arr) (*env)->SetByteArrayRegion(env, arr, 0, (jsize)sz, (const jbyte *)rgba);
    free(rgba);
    return arr;
}

JNIEXPORT jstring JNICALL
Java_ai_vinext_ViNextBridge_nativeBuildCrashJson(JNIEnv *env, jclass cls,
                                                 jboolean optIn, jstring jdetail) {
    (void)cls;
    if (!optIn) return NULL;
    ct_snapshot_t snap;
    memset(&snap, 0, sizeof(snap));
    snap.magic = CT_SNAP_MAGIC; snap.version = CT_SNAP_VERSION;
    snap.exit_code = 1; snap.fault_var = 0;
    memcpy(snap.component, "android-jni", 12);
    if (jdetail) {
        const char *d = (*env)->GetStringUTFChars(env, jdetail, NULL);
        if (d) {
            size_t dl = strlen(d);
            if (dl >= sizeof(snap.detail)) dl = sizeof(snap.detail) - 1;
            memcpy(snap.detail, d, dl);
            (*env)->ReleaseStringUTFChars(env, jdetail, d);
        }
    }
    tt_init(&snap.trace);
    tt_exec_set(&snap.trace, 0, 1, "android_exception");
    char out[4096];
    if (ct_format_issue_json(1, &snap, out, sizeof(out), NULL) != CT_OK) return NULL;
    return (*env)->NewStringUTF(env, out);
}
