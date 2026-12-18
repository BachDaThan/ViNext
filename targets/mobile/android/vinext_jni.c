/*
 * ViNext v3.1 — Android JNI Native Bridge (C11)
 * Compiles with Android NDK (arm64-v8a / armeabi-v7a / x86_64) via CMakeLists.txt,
 * and is syntax-checked in CI with -Wall -Wextra -Werror against standard jni.h ABI.
 */
#include <jni.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "../../../targets/tts_formant.h"
#include "../../../ai_train/hdc_memory.h"
#include "../../../graphics_physics/gp.h"
#include "../../../security/crash_telemetry.h"

JNIEXPORT jstring JNICALL
Java_ai_vinext_ViNextBridge_nativeVersion(JNIEnv *env, jclass cls) {
    (void)cls;
    return (*env)->NewStringUTF(env, "6.0.0-vinext-android");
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
