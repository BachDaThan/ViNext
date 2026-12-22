/*
 * ViNext v8.0 — Android JNI bridge for the native Phantom launcher.
 *
 * This file is Android platform glue only. All voice, language, memory, VAD,
 * governor, device-routing, and SDF behavior is delegated to the C11 APIs; the
 * launcher never inspects or modifies another app's process or memory.
 */
#include <jni.h>
#include <stdint.h>
#include <stdio.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <pthread.h>

#if defined(__has_include)
#  if __has_include("../../../targets/phantom_reality.h")
#    include "../../../targets/phantom_reality.h"
#    include "../../../security/crash_telemetry.h"
#    include "../../../security/artifact_verify.h"
#  else
#    include "../shared/targets/phantom_reality.h"
#    include "../shared/security/crash_telemetry.h"
#    include "../shared/security/artifact_verify.h"
#  endif
#else
#  include "../../../targets/phantom_reality.h"
#  include "../../../security/crash_telemetry.h"
#  include "../../../security/artifact_verify.h"
#endif

#define VN_ANDROID_TEXT_LIMIT       4096u
#define VN_ANDROID_SPEECH_TEXT_MAX   512u
#define VN_ANDROID_PCM_CAP          (16000u * 20u)
#define VN_ANDROID_MIC_PCM_CAP      (16000u * 10u)
#define VN_ANDROID_PAGE_RAM_CAP     VN_LANGUAGE_RESIDENT_RAM_CAP
#define VN_ANDROID_CAL_PREFIX       "VNLC1:"
#define VN_ANDROID_CAL_VALUES       (VN_LANGUAGE_COUNT * VN_LANGUAGE_CALIBRATION_CAP)
#define VN_ANDROID_CAL_BYTES        (VN_ANDROID_CAL_VALUES + 2u * VN_LANGUAGE_COUNT)
#define VN_ANDROID_REPORT_CAP       1024u

typedef struct {
    int16_t *samples;
    size_t capacity;
    size_t count;
    int overflow;
} pcm_capture_t;

typedef struct {
    hdcmem_db_t db;
    kpgr_t pager;
    uint8_t page_ram[VN_ANDROID_PAGE_RAM_CAP];
    ph_voice_mixer_t mixer;
    audio_spatializer_t spatializer;
    ph_thermal_gov_t governor;
    ph_audio_vad_t vad;
    vn_language_calibration_t language_calibration;
    char storage_dir[512];
    char last_dub_report[VN_ANDROID_REPORT_CAP];
    char last_speaker_report[160];
    int db_open;
    int pager_open;
    int initialized;
    int vad_configured;
} jni_runtime_t;

static jni_runtime_t g_runtime;
static pthread_mutex_t g_runtime_mutex = PTHREAD_MUTEX_INITIALIZER;

static int valid_language(jint value) {
    return value >= 0 && value < (jint)VN_LANGUAGE_COUNT;
}

static const char *language_code(jint value) {
    static const char *const codes[VN_LANGUAGE_COUNT] = {
        "vi", "en", "ja", "ko", "zh", "ar", "ru", "es"
    };
    return valid_language(value) ? codes[(unsigned)value] : "??";
}

static int pcm_capture_cb(const int16_t *samples, size_t count, void *ctx) {
    pcm_capture_t *capture = (pcm_capture_t *)ctx;
    if (!capture || (!samples && count != 0u) || count > capture->capacity - capture->count) {
        if (capture) capture->overflow = 1;
        return -1;
    }
    memcpy(capture->samples + capture->count, samples, count * sizeof(samples[0]));
    capture->count += count;
    return 0;
}

static int synthesize_role_text(const char *text, tts_voice_role_t role,
                                int16_t *output, size_t capacity, size_t *samples_out) {
    if (samples_out) *samples_out = 0u;
    if (!text || !output || !samples_out || role < TTS_ROLE_NARRATOR ||
        role > TTS_ROLE_SYSTEM_NOTIFICATION || role == TTS_ROLE_OFFSCREEN_DIALOGUE) return -1;
    if (!text[0]) return 0;
    pcm_capture_t capture = { output, capacity, 0u, 0 };
    tts_cfg_t config;
    tts_default_cfg(&config);
    if (tts_cfg_set_role(&config, role, NULL) != 0) return -1;
    size_t emitted = tts_synthesize_stream(text, &config, pcm_capture_cb, &capture);
    if (capture.overflow || emitted == 0u || capture.count == 0u) return -1;
    *samples_out = capture.count;
    return 0;
}

static int calibration_b64_encode(const uint8_t *input, size_t input_len,
                                  char *output, size_t output_cap) {
    static const char alphabet[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    if (!input || !output) return -1;
    size_t out = 0;
    for (size_t i = 0; i < input_len; i += 3u) {
        uint32_t value = (uint32_t)input[i] << 16;
        size_t remaining = input_len - i;
        if (remaining > 1u) value |= (uint32_t)input[i + 1u] << 8;
        if (remaining > 2u) value |= input[i + 2u];
        if (out + 4u >= output_cap) return -1;
        output[out++] = alphabet[(value >> 18) & 63u];
        output[out++] = alphabet[(value >> 12) & 63u];
        output[out++] = remaining > 1u ? alphabet[(value >> 6) & 63u] : '=';
        output[out++] = remaining > 2u ? alphabet[value & 63u] : '=';
    }
    output[out] = '\0';
    return (int)out;
}

static int calibration_b64_value(unsigned char c) {
    if (c >= 'A' && c <= 'Z') return (int)(c - 'A');
    if (c >= 'a' && c <= 'z') return (int)(c - 'a') + 26;
    if (c >= '0' && c <= '9') return (int)(c - '0') + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

static int calibration_b64_decode(const char *input, uint8_t *output,
                                  size_t output_cap, size_t *output_len) {
    if (!input || !output || !output_len) return -1;
    size_t input_len = strlen(input);
    if ((input_len & 3u) != 0u) return -1;
    size_t out = 0;
    for (size_t i = 0; i < input_len; i += 4u) {
        int a = calibration_b64_value((unsigned char)input[i]);
        int b = calibration_b64_value((unsigned char)input[i + 1u]);
        int c = input[i + 2u] == '=' ? 0 : calibration_b64_value((unsigned char)input[i + 2u]);
        int d = input[i + 3u] == '=' ? 0 : calibration_b64_value((unsigned char)input[i + 3u]);
        if (a < 0 || b < 0 || c < 0 || d < 0 ||
            (input[i + 2u] == '=' && input[i + 3u] != '=')) return -1;
        uint32_t value = ((uint32_t)a << 18) | ((uint32_t)b << 12) |
                         ((uint32_t)c << 6) | (uint32_t)d;
        size_t bytes = input[i + 2u] == '=' ? 1u : (input[i + 3u] == '=' ? 2u : 3u);
        if (bytes > output_cap - out) return -1;
        output[out++] = (uint8_t)(value >> 16);
        if (bytes > 1u) output[out++] = (uint8_t)(value >> 8);
        if (bytes > 2u) output[out++] = (uint8_t)value;
    }
    *output_len = out;
    return 0;
}

static void calibration_pack(const vn_language_calibration_t *calibration,
                             uint8_t packed[VN_ANDROID_CAL_BYTES]) {
    size_t at = 0;
    for (size_t language = 0; language < VN_LANGUAGE_COUNT; language++) {
        for (size_t i = 0; i < VN_LANGUAGE_CALIBRATION_CAP; i++) {
            float value = calibration->nonconformity[language][i];
            if (!isfinite(value) || value < 0.0f) value = 0.0f;
            if (value > 1.0f) value = 1.0f;
            packed[at++] = (uint8_t)lrintf(value * 255.0f);
        }
    }
    for (size_t language = 0; language < VN_LANGUAGE_COUNT; language++)
        packed[at++] = calibration->counts[language];
    for (size_t language = 0; language < VN_LANGUAGE_COUNT; language++)
        packed[at++] = calibration->next[language];
}

static int calibration_unpack(const uint8_t packed[VN_ANDROID_CAL_BYTES],
                               vn_language_calibration_t *calibration) {
    if (!packed || !calibration) return -1;
    vn_language_calibration_init(calibration);
    size_t at = 0;
    for (size_t language = 0; language < VN_LANGUAGE_COUNT; language++) {
        for (size_t i = 0; i < VN_LANGUAGE_CALIBRATION_CAP; i++)
            calibration->nonconformity[language][i] = (float)packed[at++] / 255.0f;
    }
    for (size_t language = 0; language < VN_LANGUAGE_COUNT; language++) {
        calibration->counts[language] = packed[at++];
        if (calibration->counts[language] > VN_LANGUAGE_CALIBRATION_CAP) return -1;
    }
    for (size_t language = 0; language < VN_LANGUAGE_COUNT; language++) {
        calibration->next[language] = packed[at++];
        if (calibration->next[language] >= VN_LANGUAGE_CALIBRATION_CAP) return -1;
    }
    return 0;
}

static int restore_language_calibration_locked(void) {
    if (!g_runtime.db_open) return -1;
    for (size_t i = g_runtime.db.count; i > 0u; i--) {
        const hdcmem_entry_t *entry = &g_runtime.db.entries[i - 1u];
        if (entry->deleted || entry->kind != MEM_PREF ||
            strncmp(entry->text, VN_ANDROID_CAL_PREFIX, sizeof(VN_ANDROID_CAL_PREFIX) - 1u) != 0)
            continue;
        uint8_t packed[VN_ANDROID_CAL_BYTES];
        size_t decoded = 0;
        const char *encoded = entry->text + sizeof(VN_ANDROID_CAL_PREFIX) - 1u;
        if (calibration_b64_decode(encoded, packed, sizeof(packed), &decoded) == 0 &&
            decoded == sizeof(packed) &&
            calibration_unpack(packed, &g_runtime.language_calibration) == 0) return 0;
    }
    vn_language_calibration_init(&g_runtime.language_calibration);
    return 0;
}

static int persist_language_calibration_locked(void) {
    uint8_t packed[VN_ANDROID_CAL_BYTES];
    char record[HDCMEM_MAX_TEXT];
    size_t prefix_len = sizeof(VN_ANDROID_CAL_PREFIX) - 1u;
    if (!g_runtime.db_open) return -1;
    calibration_pack(&g_runtime.language_calibration, packed);
    memcpy(record, VN_ANDROID_CAL_PREFIX, prefix_len);
    int encoded_len = calibration_b64_encode(packed, sizeof(packed),
                                               record + prefix_len,
                                               sizeof(record) - prefix_len);
    if (encoded_len < 0 || prefix_len + (size_t)encoded_len >= sizeof(record)) return -1;
    uint32_t new_id = 0;
    if (hdcmem_remember(&g_runtime.db, MEM_PREF, record, &new_id) != 0) return -1;
    for (size_t i = 0; i < g_runtime.db.count; i++) {
        const hdcmem_entry_t *entry = &g_runtime.db.entries[i];
        uint32_t old_id = entry->id;
        int old_calibration = old_id != new_id && !entry->deleted && entry->kind == MEM_PREF &&
            strncmp(entry->text, VN_ANDROID_CAL_PREFIX, prefix_len) == 0;
        if (old_calibration) (void)hdcmem_forget(&g_runtime.db, old_id);
    }
    return 0;
}

static void close_runtime_locked(void) {
    if (g_runtime.pager_open) kpgr_close(&g_runtime.pager);
    if (g_runtime.db_open) hdcmem_close(&g_runtime.db);
    memset(&g_runtime, 0, sizeof(g_runtime));
}

static int initialize_runtime_locked(const char *storage_dir) {
    if (!storage_dir || !storage_dir[0]) return -1;
    size_t dir_len = strlen(storage_dir);
    while (dir_len > 1u && storage_dir[dir_len - 1u] == '/') dir_len--;
    if (dir_len == 0u || dir_len >= sizeof(g_runtime.storage_dir) - 40u) return -1;
    char normalized[sizeof(g_runtime.storage_dir)];
    memcpy(normalized, storage_dir, dir_len);
    normalized[dir_len] = '\0';
    if (g_runtime.initialized && strcmp(g_runtime.storage_dir, normalized) == 0) return 0;
    if (g_runtime.initialized || g_runtime.db_open || g_runtime.pager_open) close_runtime_locked();

    int n = snprintf(g_runtime.storage_dir, sizeof(g_runtime.storage_dir), "%s", normalized);
    if (n <= 0 || (size_t)n >= sizeof(g_runtime.storage_dir)) {
        close_runtime_locked();
        return -1;
    }
    char db_path[512], pager_path[512];
    n = snprintf(db_path, sizeof(db_path), "%s/phantom_flashdb.v2", normalized);
    if (n <= 0 || (size_t)n >= sizeof(db_path)) { close_runtime_locked(); return -1; }
    n = snprintf(pager_path, sizeof(pager_path), "%s/phantom_language.kpgr", normalized);
    if (n <= 0 || (size_t)n >= sizeof(pager_path)) { close_runtime_locked(); return -1; }

    if (hdcmem_open(&g_runtime.db, db_path) != 0) { close_runtime_locked(); return -2; }
    g_runtime.db_open = 1;
    if (kpgr_open(&g_runtime.pager, pager_path, g_runtime.page_ram,
                  sizeof(g_runtime.page_ram), sizeof(g_runtime.page_ram)) != 0) {
        close_runtime_locked();
        return -3;
    }
    g_runtime.pager_open = 1;
    if (vn_language_seed_install(&g_runtime.pager) != 0) { close_runtime_locked(); return -4; }
    if (ph_voice_mixer_init(&g_runtime.mixer) != 0) { close_runtime_locked(); return -5; }
    audio_spatializer_init(&g_runtime.spatializer, 16000u);
    ph_gov_init(&g_runtime.governor, 41.0);
    ph_audio_vad_init(&g_runtime.vad, 420u, PH_VAD_SILENCE_FRAMES_DEFAULT, 3u);
    g_runtime.vad_configured = 1;
    if (restore_language_calibration_locked() != 0) { close_runtime_locked(); return -6; }
    g_runtime.last_dub_report[0] = '\0';
    g_runtime.last_speaker_report[0] = '\0';
    g_runtime.initialized = 1;
    return 0;
}

static jboolean spatial_parameters(jfloat pan, jfloat depth) {
    return (jboolean)(isfinite(pan) && isfinite(depth) && pan >= -1.0f && pan <= 1.0f &&
                      depth >= 0.5f && depth <= 20.0f);
}

static size_t spatialize_world_locked(const int16_t *mono, size_t frames,
                                      jfloat pan, jfloat depth, int16_t *stereo) {
    if (!mono || !stereo || frames == 0u || frames > SIZE_MAX / 2u ||
        !spatial_parameters(pan, depth)) return 0u;
    const float fov = 60.0f;
    const int viewport_width = 320;
    const int viewport_height = 180;
    float half_fov = fov * 3.14159265358979323846f / 360.0f;
    float world_x = pan * depth * tanf(half_fov) *
                    ((float)viewport_width / (float)viewport_height);
    vec3_t camera = { 0.0f, 0.0f, 0.0f };
    vec3_t character = { world_x, 0.0f, -depth };
    return ph_voice_spatialize_world(&g_runtime.spatializer, mono, frames,
                                     character, camera, fov, viewport_width,
                                     viewport_height, stereo, frames * 2u);
}

static jshortArray new_short_array(JNIEnv *env, const int16_t *samples, size_t count) {
    if (count > (size_t)INT_MAX || (count > 0u && !samples)) return NULL;
    jshortArray result = (*env)->NewShortArray(env, (jsize)count);
    if (result && count > 0u)
        (*env)->SetShortArrayRegion(env, result, 0, (jsize)count, (const jshort *)samples);
    return result;
}

static jintArray new_int_array(JNIEnv *env, const jint *values, jsize count) {
    if (count < 0 || (count > 0 && !values)) return NULL;
    jintArray result = (*env)->NewIntArray(env, count);
    if (result && count > 0) (*env)->SetIntArrayRegion(env, result, 0, count, values);
    return result;
}

static int copy_java_shorts(JNIEnv *env, jshortArray input, size_t max_samples,
                            int16_t **samples_out, size_t *count_out) {
    if (!input || !samples_out || !count_out) return -1;
    jsize length = (*env)->GetArrayLength(env, (jarray)input);
    if (length < 256 || (size_t)length > max_samples) return -1;
    int16_t *samples = (int16_t *)malloc((size_t)length * sizeof(samples[0]));
    if (!samples) return -1;
    (*env)->GetShortArrayRegion(env, input, 0, length, (jshort *)samples);
    *samples_out = samples;
    *count_out = (size_t)length;
    return 0;
}

static void format_dub_report_locked(int status, const vn_translation_result_t *translation) {
    const char *state = status == VN_TRANSLATE_OK ? "DUBBED" :
                        status == VN_TRANSLATE_SAFE_SILENCE ? "SAFE_SILENCE" : "ERROR";
    if (!translation) {
        (void)snprintf(g_runtime.last_dub_report, sizeof(g_runtime.last_dub_report),
                       "%s|translation metadata unavailable", state);
        return;
    }
    const char *message = status == VN_TRANSLATE_SAFE_SILENCE
        ? "no supported phrase or conformal route was rejected"
        : status == VN_TRANSLATE_OK ? translation->target : "native translation or synthesis failed";
    (void)snprintf(g_runtime.last_dub_report, sizeof(g_runtime.last_dub_report),
                   "%s|%s->%s|confidence=%.2f|%s",
                   state, language_code((jint)translation->source_language),
                   language_code((jint)translation->target_language),
                   (double)translation->conformal_confidence, message);
}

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

JNIEXPORT jint JNICALL
Java_ai_vinext_ViNextBridge_nativeInitialize(JNIEnv *env, jclass cls, jstring jstorage_dir) {
    (void)cls;
    if (!jstorage_dir) return -1;
    const char *storage_dir = (*env)->GetStringUTFChars(env, jstorage_dir, NULL);
    if (!storage_dir) return -1;
    pthread_mutex_lock(&g_runtime_mutex);
    int rc = initialize_runtime_locked(storage_dir);
    pthread_mutex_unlock(&g_runtime_mutex);
    (*env)->ReleaseStringUTFChars(env, jstorage_dir, storage_dir);
    return (jint)rc;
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
    return new_int_array(env, values, 7);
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
    return new_int_array(env, values, 7);
}

JNIEXPORT jintArray JNICALL
Java_ai_vinext_ViNextBridge_nativeLanguageRoute(JNIEnv *env, jclass cls, jstring jtext) {
    (void)cls;
    if (!jtext) return NULL;
    const char *text = (*env)->GetStringUTFChars(env, jtext, NULL);
    if (!text) return NULL;
    size_t len = strlen(text);
    if (len == 0u || len > VN_ANDROID_TEXT_LIMIT) {
        (*env)->ReleaseStringUTFChars(env, jtext, text);
        return NULL;
    }
    pthread_mutex_lock(&g_runtime_mutex);
    vn_language_route_t route;
    int rc = g_runtime.initialized
        ? vn_language_route_calibrated(&g_runtime.pager, text,
                                       &g_runtime.language_calibration, &route)
        : -1;
    pthread_mutex_unlock(&g_runtime_mutex);
    (*env)->ReleaseStringUTFChars(env, jtext, text);
    if (rc != 0) return NULL;
    jint values[7] = { (jint)route.language, (jint)lrintf(route.confidence * 1000000.0f),
                       (jint)route.codepoints, (jint)route.decisive_script_codepoints,
                       (jint)route.accepted, (jint)lrintf(route.conformal_p_value * 1000000.0f),
                       (jint)route.conformal_candidates };
    return new_int_array(env, values, 7);
}

JNIEXPORT jint JNICALL
Java_ai_vinext_ViNextBridge_nativeCalibrateLanguage(JNIEnv *env, jclass cls,
                                                     jstring jtext, jint true_language) {
    (void)cls;
    if (!jtext || !valid_language(true_language)) return -1;
    const char *text = (*env)->GetStringUTFChars(env, jtext, NULL);
    if (!text) return -1;
    size_t len = strlen(text);
    if (len == 0u || len > VN_ANDROID_TEXT_LIMIT) {
        (*env)->ReleaseStringUTFChars(env, jtext, text);
        return -2;
    }
    pthread_mutex_lock(&g_runtime_mutex);
    vn_language_route_t route;
    int rc = g_runtime.initialized ? vn_language_route(&g_runtime.pager, text, &route) : -3;
    if (rc == 0)
        rc = vn_language_calibration_add(&g_runtime.language_calibration,
                                         route.class_scores, (vn_language_t)true_language);
    if (rc == 0) rc = persist_language_calibration_locked();
    pthread_mutex_unlock(&g_runtime_mutex);
    (*env)->ReleaseStringUTFChars(env, jtext, text);
    return (jint)rc;
}

JNIEXPORT jintArray JNICALL
Java_ai_vinext_ViNextBridge_nativeLanguageCalibrationStatus(JNIEnv *env, jclass cls) {
    (void)cls;
    jint values[VN_LANGUAGE_COUNT];
    pthread_mutex_lock(&g_runtime_mutex);
    if (!g_runtime.initialized) { pthread_mutex_unlock(&g_runtime_mutex); return NULL; }
    for (size_t i = 0; i < VN_LANGUAGE_COUNT; i++)
        values[i] = (jint)g_runtime.language_calibration.counts[i];
    pthread_mutex_unlock(&g_runtime_mutex);
    return new_int_array(env, values, (jsize)VN_LANGUAGE_COUNT);
}

JNIEXPORT jint JNICALL
Java_ai_vinext_ViNextBridge_nativePhrasebookCount(JNIEnv *env, jclass cls) {
    (void)env; (void)cls;
    return (jint)vn_phrasebook_count();
}

JNIEXPORT jstring JNICALL
Java_ai_vinext_ViNextBridge_nativePhrasebookEntries(JNIEnv *env, jclass cls,
                                                     jint source, jint target) {
    (void)cls;
    if (!valid_language(source) || !valid_language(target)) return NULL;
    char output[16384];
    size_t pos = 0u;
    output[0] = '\0';
    size_t count = vn_phrasebook_count();
    for (size_t i = 0; i < count; i++) {
        vn_translation_result_t entry;
        if (vn_phrasebook_entry(i, (vn_language_t)source, (vn_language_t)target, &entry) != VN_TRANSLATE_OK)
            continue;
        int n = snprintf(output + pos, sizeof(output) - pos, "%s\t%s\n",
                         entry.source, entry.target);
        if (n < 0 || (size_t)n >= sizeof(output) - pos) return NULL;
        pos += (size_t)n;
    }
    return (*env)->NewStringUTF(env, output);
}

JNIEXPORT jstring JNICALL
Java_ai_vinext_ViNextBridge_nativeTranslatePhrase(JNIEnv *env, jclass cls,
                                                   jstring jtext, jint source, jint target) {
    (void)cls;
    if (!jtext || !valid_language(source) || !valid_language(target)) return NULL;
    const char *text = (*env)->GetStringUTFChars(env, jtext, NULL);
    if (!text) return NULL;
    vn_translation_result_t result;
    int rc = vn_translate_conformal(text, (vn_language_t)source, (vn_language_t)target, &result);
    (*env)->ReleaseStringUTFChars(env, jtext, text);
    char output[VN_TRANSLATION_TEXT_MAX + 32u];
    if (rc == VN_TRANSLATE_OK)
        (void)snprintf(output, sizeof(output), "OK\t%s", result.target);
    else if (rc == VN_TRANSLATE_SAFE_SILENCE)
        (void)snprintf(output, sizeof(output), "SAFE_SILENCE\t");
    else
        (void)snprintf(output, sizeof(output), "ERROR\t");
    return (*env)->NewStringUTF(env, output);
}

JNIEXPORT jint JNICALL
Java_ai_vinext_ViNextBridge_nativeSetLanguageLock(JNIEnv *env, jclass cls,
                                                   jstring japp_id, jint source, jint target) {
    (void)cls;
    if (!japp_id || !valid_language(source) || !valid_language(target)) return -1;
    const char *app_id = (*env)->GetStringUTFChars(env, japp_id, NULL);
    if (!app_id) return -1;
    pthread_mutex_lock(&g_runtime_mutex);
    int rc = g_runtime.initialized
        ? vn_language_lock_set(&g_runtime.db, app_id, (vn_language_t)source,
                               (vn_language_t)target, NULL)
        : -2;
    pthread_mutex_unlock(&g_runtime_mutex);
    (*env)->ReleaseStringUTFChars(env, japp_id, app_id);
    return (jint)rc;
}

JNIEXPORT jintArray JNICALL
Java_ai_vinext_ViNextBridge_nativeGetLanguageLock(JNIEnv *env, jclass cls, jstring japp_id) {
    (void)cls;
    if (!japp_id) return NULL;
    const char *app_id = (*env)->GetStringUTFChars(env, japp_id, NULL);
    if (!app_id) return NULL;
    vn_language_t source, target;
    pthread_mutex_lock(&g_runtime_mutex);
    int rc = g_runtime.initialized
        ? vn_language_lock_get(&g_runtime.db, app_id, &source, &target)
        : -1;
    pthread_mutex_unlock(&g_runtime_mutex);
    (*env)->ReleaseStringUTFChars(env, japp_id, app_id);
    if (rc != 0) return NULL;
    jint values[2] = { (jint)source, (jint)target };
    return new_int_array(env, values, 2);
}

JNIEXPORT jint JNICALL
Java_ai_vinext_ViNextBridge_nativeClearLanguageLock(JNIEnv *env, jclass cls, jstring japp_id) {
    (void)cls;
    if (!japp_id) return -1;
    const char *app_id = (*env)->GetStringUTFChars(env, japp_id, NULL);
    if (!app_id) return -1;
    pthread_mutex_lock(&g_runtime_mutex);
    int rc = g_runtime.initialized ? vn_language_lock_clear(&g_runtime.db, app_id) : -1;
    pthread_mutex_unlock(&g_runtime_mutex);
    (*env)->ReleaseStringUTFChars(env, japp_id, app_id);
    return (jint)rc;
}

JNIEXPORT jshortArray JNICALL
Java_ai_vinext_ViNextBridge_nativeTtsSynthesize(JNIEnv *env, jclass cls,
                                                jstring jtext, jfloat f0, jfloat speed) {
    (void)cls;
    if (!jtext) return NULL;
    const char *text = (*env)->GetStringUTFChars(env, jtext, NULL);
    if (!text) return NULL;
    size_t text_len = strlen(text);
    if (text_len == 0u || text_len > VN_ANDROID_SPEECH_TEXT_MAX) {
        (*env)->ReleaseStringUTFChars(env, jtext, text);
        return NULL;
    }
    int16_t *pcm = (int16_t *)malloc(VN_ANDROID_PCM_CAP * sizeof(pcm[0]));
    if (!pcm) { (*env)->ReleaseStringUTFChars(env, jtext, text); return NULL; }
    pcm_capture_t capture = { pcm, VN_ANDROID_PCM_CAP, 0u, 0 };
    tts_cfg_t cfg;
    tts_default_cfg(&cfg);
    if (isfinite(f0) && f0 > 40.0f && f0 < 500.0f) cfg.base_f0_hz = f0;
    if (isfinite(speed) && speed > 0.3f && speed < 3.0f) cfg.speed = speed;
    size_t emitted = tts_synthesize_stream(text, &cfg, pcm_capture_cb, &capture);
    (*env)->ReleaseStringUTFChars(env, jtext, text);
    jshortArray result = NULL;
    if (!capture.overflow && capture.count > 0u && emitted > 0u)
        result = new_short_array(env, pcm, capture.count);
    free(pcm);
    return result;
}

JNIEXPORT jint JNICALL
Java_ai_vinext_ViNextBridge_nativeSetMixerGain(JNIEnv *env, jclass cls,
                                                jint role, jfloat gain) {
    (void)env; (void)cls;
    if (role < TTS_ROLE_NARRATOR || role > TTS_ROLE_SYSTEM_NOTIFICATION ||
        !isfinite(gain) || gain < 0.0f || gain > 2.0f) return -1;
    pthread_mutex_lock(&g_runtime_mutex);
    int rc = g_runtime.initialized
        ? ph_voice_mixer_set_gain(&g_runtime.mixer, (tts_voice_role_t)role, gain)
        : -2;
    pthread_mutex_unlock(&g_runtime_mutex);
    return (jint)rc;
}

JNIEXPORT jshortArray JNICALL
Java_ai_vinext_ViNextBridge_nativeMixVoiceChannels(JNIEnv *env, jclass cls,
                                                   jstring jnarrator, jstring jthought,
                                                   jshortArray joffscreen, jstring jsystem,
                                                   jfloat pan, jfloat depth) {
    (void)cls;
    if (!jnarrator || !jthought || !jsystem || !spatial_parameters(pan, depth)) return NULL;
    const char *narrator = (*env)->GetStringUTFChars(env, jnarrator, NULL);
    const char *thought = (*env)->GetStringUTFChars(env, jthought, NULL);
    const char *system = (*env)->GetStringUTFChars(env, jsystem, NULL);
    if (!narrator || !thought || !system) {
        if (narrator) (*env)->ReleaseStringUTFChars(env, jnarrator, narrator);
        if (thought) (*env)->ReleaseStringUTFChars(env, jthought, thought);
        if (system) (*env)->ReleaseStringUTFChars(env, jsystem, system);
        return NULL;
    }
    if (strlen(narrator) > VN_ANDROID_SPEECH_TEXT_MAX ||
        strlen(thought) > VN_ANDROID_SPEECH_TEXT_MAX ||
        strlen(system) > VN_ANDROID_SPEECH_TEXT_MAX ||
        (!narrator[0] && !thought[0] && !system[0] && !joffscreen)) {
        (*env)->ReleaseStringUTFChars(env, jnarrator, narrator);
        (*env)->ReleaseStringUTFChars(env, jthought, thought);
        (*env)->ReleaseStringUTFChars(env, jsystem, system);
        return NULL;
    }

    int16_t *channels[4] = { NULL, NULL, NULL, NULL };
    int16_t *mono = (int16_t *)malloc(VN_ANDROID_PCM_CAP * sizeof(mono[0]));
    int16_t *stereo = (int16_t *)malloc(VN_ANDROID_PCM_CAP * 2u * sizeof(stereo[0]));
    int16_t *offscreen_input = NULL;
    size_t offscreen_samples = 0u;
    size_t generated[4] = { 0u, 0u, 0u, 0u };
    int synthesis_rc = 0;
    for (size_t i = 0; i < 4u; i++) {
        channels[i] = (int16_t *)calloc(VN_ANDROID_PCM_CAP, sizeof(channels[i][0]));
        if (!channels[i]) synthesis_rc = -1;
    }
    if (mono && stereo && synthesis_rc == 0) {
        if (synthesize_role_text(narrator, TTS_ROLE_NARRATOR, channels[0],
                                 VN_ANDROID_PCM_CAP, &generated[0]) != 0 ||
            synthesize_role_text(thought, TTS_ROLE_INTERNAL_THOUGHT, channels[1],
                                 VN_ANDROID_PCM_CAP, &generated[1]) != 0 ||
            synthesize_role_text(system, TTS_ROLE_SYSTEM_NOTIFICATION, channels[3],
                                 VN_ANDROID_PCM_CAP, &generated[3]) != 0) synthesis_rc = -1;
    }
    if (joffscreen && synthesis_rc == 0 &&
        copy_java_shorts(env, joffscreen, VN_ANDROID_MIC_PCM_CAP,
                         &offscreen_input, &offscreen_samples) != 0) synthesis_rc = -1;
    (*env)->ReleaseStringUTFChars(env, jnarrator, narrator);
    (*env)->ReleaseStringUTFChars(env, jthought, thought);
    (*env)->ReleaseStringUTFChars(env, jsystem, system);

    jshortArray result = NULL;
    pthread_mutex_lock(&g_runtime_mutex);
    if (g_runtime.initialized && synthesis_rc == 0) {
        size_t frame_count = generated[0];
        if (generated[1] > frame_count) frame_count = generated[1];
        if (generated[3] > frame_count) frame_count = generated[3];
        if (offscreen_samples > frame_count) frame_count = offscreen_samples;
        int route_status = 1;
        if (offscreen_input) {
            char speaker_id[HDCMEM_SPEAKER_ID_MAX + 1u];
            float similarity = 0.0f;
            route_status = ph_voice_route_offscreen(&g_runtime.db, offscreen_input,
                offscreen_samples, 16000u, channels[2], VN_ANDROID_PCM_CAP,
                speaker_id, sizeof(speaker_id), &similarity);
            if (route_status != 1) {
                (void)snprintf(g_runtime.last_speaker_report, sizeof(g_runtime.last_speaker_report),
                               "NO_MATCH|similarity=%.3f|off-screen mix rejected",
                               (double)similarity);
            }
        }
        if (route_status == 1 && frame_count > 0u && frame_count <= VN_ANDROID_PCM_CAP) {
            const int16_t *inputs[4] = { NULL, NULL, NULL, NULL };
            if (generated[0] > 0u) inputs[0] = channels[0];
            if (generated[1] > 0u) inputs[1] = channels[1];
            if (offscreen_input) inputs[2] = channels[2];
            if (generated[3] > 0u) inputs[3] = channels[3];
            size_t mixed = ph_voice_mixer_mix(&g_runtime.mixer, inputs, frame_count,
                                              mono, VN_ANDROID_PCM_CAP);
            if (mixed == frame_count) {
                size_t stereo_count = spatialize_world_locked(mono, mixed, pan, depth, stereo);
                if (stereo_count == mixed * 2u) result = new_short_array(env, stereo, stereo_count);
            }
        }
    }
    pthread_mutex_unlock(&g_runtime_mutex);
    free(offscreen_input);
    for (size_t i = 0; i < 4u; i++) free(channels[i]);
    free(mono); free(stereo);
    return result;
}

JNIEXPORT jshortArray JNICALL
Java_ai_vinext_ViNextBridge_nativeSynthesizeVoice(JNIEnv *env, jclass cls,
                                                  jstring jtext, jint role,
                                                  jfloat f0, jfloat speed,
                                                  jfloat pan, jfloat depth) {
    (void)cls;
    if (!jtext || role < TTS_ROLE_NARRATOR || role > TTS_ROLE_SYSTEM_NOTIFICATION ||
        role == TTS_ROLE_OFFSCREEN_DIALOGUE || !spatial_parameters(pan, depth)) return NULL;
    const char *text = (*env)->GetStringUTFChars(env, jtext, NULL);
    if (!text) return NULL;
    size_t text_len = strlen(text);
    if (text_len == 0u || text_len > VN_ANDROID_SPEECH_TEXT_MAX) {
        (*env)->ReleaseStringUTFChars(env, jtext, text);
        return NULL;
    }
    int16_t *raw = (int16_t *)malloc(VN_ANDROID_PCM_CAP * sizeof(raw[0]));
    int16_t *mono = (int16_t *)malloc(VN_ANDROID_PCM_CAP * sizeof(mono[0]));
    int16_t *stereo = (int16_t *)malloc(VN_ANDROID_PCM_CAP * 2u * sizeof(stereo[0]));
    if (!raw || !mono || !stereo) {
        free(raw); free(mono); free(stereo);
        (*env)->ReleaseStringUTFChars(env, jtext, text);
        return NULL;
    }
    pcm_capture_t capture = { raw, VN_ANDROID_PCM_CAP, 0u, 0 };
    tts_cfg_t cfg;
    tts_default_cfg(&cfg);
    if (isfinite(f0) && f0 > 40.0f && f0 < 500.0f) cfg.base_f0_hz = f0;
    if (isfinite(speed) && speed > 0.3f && speed < 3.0f) cfg.speed = speed;
    int cfg_rc = tts_cfg_set_role(&cfg, (tts_voice_role_t)role, NULL);
    size_t emitted = cfg_rc == 0 ? tts_synthesize_stream(text, &cfg, pcm_capture_cb, &capture) : 0u;
    (*env)->ReleaseStringUTFChars(env, jtext, text);

    jshortArray result = NULL;
    pthread_mutex_lock(&g_runtime_mutex);
    if (g_runtime.initialized && cfg_rc == 0 && emitted > 0u && capture.count > 0u && !capture.overflow) {
        const int16_t *channels[4] = { NULL, NULL, NULL, NULL };
        channels[(unsigned)role] = raw;
        size_t mixed = ph_voice_mixer_mix(&g_runtime.mixer, channels, capture.count,
                                          mono, VN_ANDROID_PCM_CAP);
        if (mixed == capture.count) {
            size_t stereo_count = spatialize_world_locked(mono, mixed, pan, depth, stereo);
            if (stereo_count == mixed * 2u) result = new_short_array(env, stereo, stereo_count);
        }
    }
    pthread_mutex_unlock(&g_runtime_mutex);
    free(raw); free(mono); free(stereo);
    return result;
}

JNIEXPORT jshortArray JNICALL
Java_ai_vinext_ViNextBridge_nativeDubForApp(JNIEnv *env, jclass cls,
                                             jstring japp_id, jstring jtext,
                                             jint persona, jint context, jint role,
                                             jfloat pan, jfloat depth) {
    (void)cls;
    if (!japp_id || !jtext || persona < 0 || persona >= (jint)VN_VOICE_PERSONA_COUNT ||
        context < VN_MEDIA_GAME || context > VN_MEDIA_CALL ||
        role < TTS_ROLE_NARRATOR || role > TTS_ROLE_SYSTEM_NOTIFICATION ||
        role == TTS_ROLE_OFFSCREEN_DIALOGUE || !spatial_parameters(pan, depth)) return NULL;
    const char *app_id = (*env)->GetStringUTFChars(env, japp_id, NULL);
    const char *text = (*env)->GetStringUTFChars(env, jtext, NULL);
    if (!app_id || !text) {
        if (app_id) (*env)->ReleaseStringUTFChars(env, japp_id, app_id);
        if (text) (*env)->ReleaseStringUTFChars(env, jtext, text);
        return NULL;
    }
    size_t text_len = strlen(text);
    if (text_len == 0u || text_len >= VN_TRANSLATION_TEXT_MAX || strlen(app_id) > 95u) {
        (*env)->ReleaseStringUTFChars(env, japp_id, app_id);
        (*env)->ReleaseStringUTFChars(env, jtext, text);
        return NULL;
    }
    int16_t *raw = (int16_t *)malloc(VN_ANDROID_PCM_CAP * sizeof(raw[0]));
    int16_t *mono = (int16_t *)malloc(VN_ANDROID_PCM_CAP * sizeof(mono[0]));
    int16_t *stereo = (int16_t *)malloc(VN_ANDROID_PCM_CAP * 2u * sizeof(stereo[0]));
    if (!raw || !mono || !stereo) {
        free(raw); free(mono); free(stereo);
        (*env)->ReleaseStringUTFChars(env, japp_id, app_id);
        (*env)->ReleaseStringUTFChars(env, jtext, text);
        return NULL;
    }
    jshortArray result = NULL;
    pthread_mutex_lock(&g_runtime_mutex);
    if (g_runtime.initialized) {
        size_t sample_count = 0u;
        vn_translation_result_t translation;
        memset(&translation, 0, sizeof(translation));
        int status = vn_translate_and_dub_calibrated(&g_runtime.pager, app_id,
            &g_runtime.db, (size_t)persona, (vn_media_context_t)context,
            &g_runtime.language_calibration, text, raw, VN_ANDROID_PCM_CAP,
            &sample_count, &translation);
        format_dub_report_locked(status, &translation);
        if (status == VN_TRANSLATE_OK && sample_count > 0u && sample_count <= VN_ANDROID_PCM_CAP) {
            const int16_t *channels[4] = { NULL, NULL, NULL, NULL };
            channels[(unsigned)role] = raw;
            size_t mixed = ph_voice_mixer_mix(&g_runtime.mixer, channels, sample_count,
                                              mono, VN_ANDROID_PCM_CAP);
            if (mixed == sample_count) {
                size_t stereo_count = spatialize_world_locked(mono, mixed, pan, depth, stereo);
                if (stereo_count == mixed * 2u) result = new_short_array(env, stereo, stereo_count);
            }
        }
    } else {
        (void)snprintf(g_runtime.last_dub_report, sizeof(g_runtime.last_dub_report),
                       "ERROR|native runtime is not initialized");
    }
    pthread_mutex_unlock(&g_runtime_mutex);
    free(raw); free(mono); free(stereo);
    (*env)->ReleaseStringUTFChars(env, japp_id, app_id);
    (*env)->ReleaseStringUTFChars(env, jtext, text);
    return result;
}

JNIEXPORT jstring JNICALL
Java_ai_vinext_ViNextBridge_nativeLastDubReport(JNIEnv *env, jclass cls) {
    (void)cls;
    char report[VN_ANDROID_REPORT_CAP];
    pthread_mutex_lock(&g_runtime_mutex);
    (void)snprintf(report, sizeof(report), "%s", g_runtime.last_dub_report);
    pthread_mutex_unlock(&g_runtime_mutex);
    return (*env)->NewStringUTF(env, report);
}

JNIEXPORT jint JNICALL
Java_ai_vinext_ViNextBridge_nativeEnrollSpeaker(JNIEnv *env, jclass cls,
                                                 jstring jidentity, jshortArray jpcm) {
    (void)cls;
    if (!jidentity || !jpcm) return -1;
    const char *identity = (*env)->GetStringUTFChars(env, jidentity, NULL);
    if (!identity) return -1;
    int16_t *pcm = NULL;
    size_t samples = 0u;
    int rc = copy_java_shorts(env, jpcm, VN_ANDROID_MIC_PCM_CAP, &pcm, &samples);
    if (rc == 0) {
        pthread_mutex_lock(&g_runtime_mutex);
        uint32_t record_id = 0u;
        rc = g_runtime.initialized
            ? hdcmem_speaker_enroll(&g_runtime.db, identity, pcm, samples, 16000u, &record_id)
            : -2;
        pthread_mutex_unlock(&g_runtime_mutex);
        if (rc == 0 && record_id > (uint32_t)INT_MAX) rc = -3;
        else if (rc == 0) rc = (int)record_id;
    }
    free(pcm);
    (*env)->ReleaseStringUTFChars(env, jidentity, identity);
    return (jint)rc;
}

JNIEXPORT jshortArray JNICALL
Java_ai_vinext_ViNextBridge_nativeMatchSpeaker(JNIEnv *env, jclass cls,
                                                jshortArray jpcm, jfloat pan, jfloat depth) {
    (void)cls;
    if (!jpcm || !spatial_parameters(pan, depth)) return NULL;
    int16_t *input = NULL;
    size_t samples = 0u;
    if (copy_java_shorts(env, jpcm, VN_ANDROID_MIC_PCM_CAP, &input, &samples) != 0) return NULL;
    int16_t *routed = (int16_t *)malloc(samples * sizeof(routed[0]));
    int16_t *mixed = (int16_t *)malloc(samples * sizeof(mixed[0]));
    int16_t *stereo = (int16_t *)malloc(samples * 2u * sizeof(stereo[0]));
    if (!routed || !mixed || !stereo) {
        free(input); free(routed); free(mixed); free(stereo);
        return NULL;
    }
    jshortArray result = NULL;
    pthread_mutex_lock(&g_runtime_mutex);
    if (g_runtime.initialized) {
        char speaker_id[HDCMEM_SPEAKER_ID_MAX + 1u];
        float similarity = 0.0f;
        int rc = ph_voice_route_offscreen(&g_runtime.db, input, samples, 16000u,
                                          routed, samples, speaker_id, sizeof(speaker_id),
                                          &similarity);
        if (rc == 1) {
            (void)snprintf(g_runtime.last_speaker_report, sizeof(g_runtime.last_speaker_report),
                           "MATCH|%s|similarity=%.3f|heuristic profile, not authentication",
                           speaker_id, (double)similarity);
            const int16_t *channels[4] = { NULL, NULL, routed, NULL };
            size_t mixed_count = ph_voice_mixer_mix(&g_runtime.mixer, channels, samples,
                                                    mixed, samples);
            if (mixed_count == samples) {
                size_t stereo_count = spatialize_world_locked(mixed, samples, pan, depth, stereo);
                if (stereo_count == samples * 2u) result = new_short_array(env, stereo, stereo_count);
            }
        } else if (rc == 0) {
            (void)snprintf(g_runtime.last_speaker_report, sizeof(g_runtime.last_speaker_report),
                           "NO_MATCH|similarity=%.3f|unknown voices fail closed",
                           (double)similarity);
        } else {
            (void)snprintf(g_runtime.last_speaker_report, sizeof(g_runtime.last_speaker_report),
                           "ERROR|invalid microphone PCM or HDC profile data");
        }
    }
    pthread_mutex_unlock(&g_runtime_mutex);
    free(input); free(routed); free(mixed); free(stereo);
    return result;
}

JNIEXPORT jstring JNICALL
Java_ai_vinext_ViNextBridge_nativeLastSpeakerMatch(JNIEnv *env, jclass cls) {
    (void)cls;
    char report[160];
    pthread_mutex_lock(&g_runtime_mutex);
    (void)snprintf(report, sizeof(report), "%s", g_runtime.last_speaker_report);
    pthread_mutex_unlock(&g_runtime_mutex);
    return (*env)->NewStringUTF(env, report);
}

JNIEXPORT jint JNICALL
Java_ai_vinext_ViNextBridge_nativeRemember(JNIEnv *env, jclass cls, jstring jtext) {
    (void)cls;
    if (!jtext) return -1;
    const char *text = (*env)->GetStringUTFChars(env, jtext, NULL);
    if (!text) return -1;
    size_t len = strlen(text);
    int rc = -1;
    if (len > 0u && len < HDCMEM_MAX_TEXT) {
        pthread_mutex_lock(&g_runtime_mutex);
        uint32_t id = 0u;
        rc = g_runtime.initialized ? hdcmem_remember(&g_runtime.db, MEM_USER, text, &id) : -2;
        if (rc == 0) rc = id <= (uint32_t)INT_MAX ? (int)id : -3;
        pthread_mutex_unlock(&g_runtime_mutex);
    }
    (*env)->ReleaseStringUTFChars(env, jtext, text);
    return (jint)rc;
}

JNIEXPORT jstring JNICALL
Java_ai_vinext_ViNextBridge_nativeRecall(JNIEnv *env, jclass cls, jstring jquery) {
    (void)cls;
    if (!jquery) return NULL;
    const char *query = (*env)->GetStringUTFChars(env, jquery, NULL);
    if (!query) return NULL;
    char output[5u * (HDCMEM_MAX_TEXT + 64u) + 1u];
    size_t pos = 0u;
    output[0] = '\0';
    pthread_mutex_lock(&g_runtime_mutex);
    if (g_runtime.initialized) {
        hdcmem_hit_t hits[8];
        size_t count = hdcmem_recall(&g_runtime.db, query, 8u, hits);
        for (size_t i = 0; i < count && pos + 8u < sizeof(output); i++) {
            if (hits[i].index >= g_runtime.db.count) continue;
            const hdcmem_entry_t *entry = &g_runtime.db.entries[hits[i].index];
            if (entry->deleted || strncmp(entry->text, VN_ANDROID_CAL_PREFIX,
                sizeof(VN_ANDROID_CAL_PREFIX) - 1u) == 0 ||
                strncmp(entry->text, "VN_LANG_LOCK|", 13u) == 0 ||
                strncmp(entry->text, "SES|", 4u) == 0) continue;
            int n = snprintf(output + pos, sizeof(output) - pos, "%u\t%u\t%.3f\t",
                             entry->id, (unsigned)entry->kind, (double)hits[i].similarity);
            if (n < 0 || (size_t)n >= sizeof(output) - pos) break;
            pos += (size_t)n;
            for (size_t j = 0; j < entry->text_len && pos + 2u < sizeof(output); j++) {
                unsigned char c = (unsigned char)entry->text[j];
                output[pos++] = c == '\n' || c == '\r' || c == '\t' || c < 0x20u ? ' ' : (char)c;
            }
            output[pos++] = '\n';
            output[pos] = '\0';
        }
    }
    pthread_mutex_unlock(&g_runtime_mutex);
    (*env)->ReleaseStringUTFChars(env, jquery, query);
    return (*env)->NewStringUTF(env, output);
}

JNIEXPORT jint JNICALL
Java_ai_vinext_ViNextBridge_nativeForgetMemory(JNIEnv *env, jclass cls, jint id) {
    (void)env; (void)cls;
    if (id <= 0) return -1;
    pthread_mutex_lock(&g_runtime_mutex);
    int rc = g_runtime.initialized ? hdcmem_forget(&g_runtime.db, (uint32_t)id) : -2;
    pthread_mutex_unlock(&g_runtime_mutex);
    return (jint)rc;
}

JNIEXPORT jint JNICALL
Java_ai_vinext_ViNextBridge_nativeCompactMemory(JNIEnv *env, jclass cls) {
    (void)env; (void)cls;
    pthread_mutex_lock(&g_runtime_mutex);
    int rc = g_runtime.initialized ? hdcmem_compact(&g_runtime.db) : -1;
    pthread_mutex_unlock(&g_runtime_mutex);
    return (jint)rc;
}

JNIEXPORT jstring JNICALL
Java_ai_vinext_ViNextBridge_nativeSessionActivate(JNIEnv *env, jclass cls,
                                                   jstring jsession_id, jstring jprofile) {
    (void)cls;
    if (!jsession_id || !jprofile) return NULL;
    const char *session_id = (*env)->GetStringUTFChars(env, jsession_id, NULL);
    const char *profile = (*env)->GetStringUTFChars(env, jprofile, NULL);
    if (!session_id || !profile) {
        if (session_id) (*env)->ReleaseStringUTFChars(env, jsession_id, session_id);
        if (profile) (*env)->ReleaseStringUTFChars(env, jprofile, profile);
        return NULL;
    }
    size_t profile_len = strlen(profile);
    if (profile_len > HDCMEM_SESSION_PROFILE_MAX_BYTES) {
        (*env)->ReleaseStringUTFChars(env, jsession_id, session_id);
        (*env)->ReleaseStringUTFChars(env, jprofile, profile);
        return NULL;
    }
    char response[HDCMEM_SESSION_PROFILE_MAX_BYTES + 16u];
    uint8_t restored[HDCMEM_SESSION_PROFILE_MAX_BYTES];
    uint16_t restored_len = 0u;
    int reset = 0;
    pthread_mutex_lock(&g_runtime_mutex);
    int rc = g_runtime.initialized
        ? ph_session_activate(&g_runtime.pager, &g_runtime.db, session_id,
                              profile, (uint16_t)profile_len,
                              restored, sizeof(restored), &restored_len, &reset)
        : -1;
    pthread_mutex_unlock(&g_runtime_mutex);
    (*env)->ReleaseStringUTFChars(env, jsession_id, session_id);
    (*env)->ReleaseStringUTFChars(env, jprofile, profile);
    if (rc != 0) return NULL;
    int head = snprintf(response, sizeof(response), "%d\n", reset ? 1 : 0);
    if (head < 0 || (size_t)head + restored_len >= sizeof(response)) return NULL;
    if (restored_len > 0u) memcpy(response + (size_t)head, restored, restored_len);
    response[(size_t)head + restored_len] = '\0';
    return (*env)->NewStringUTF(env, response);
}

JNIEXPORT jintArray JNICALL
Java_ai_vinext_ViNextBridge_nativeGovernorUpdate(JNIEnv *env, jclass cls,
                                                  jfloat device_temp, jfloat battery_temp,
                                                  jfloat ambient_temp, jfloat sunlight_lux,
                                                  jfloat battery_pct, jint steps) {
    (void)cls;
    if (!isfinite(device_temp) || !isfinite(battery_temp) || !isfinite(ambient_temp) ||
        !isfinite(sunlight_lux) || !isfinite(battery_pct) || battery_pct < 0.0f ||
        battery_pct > 100.0f || sunlight_lux < 0.0f || steps < 1 || steps > 100000) return NULL;
    pthread_mutex_lock(&g_runtime_mutex);
    if (!g_runtime.initialized) { pthread_mutex_unlock(&g_runtime_mutex); return NULL; }
    for (jint i = 0; i < steps; i++)
        ph_gov_step_battery(&g_runtime.governor, (double)device_temp, (double)battery_temp,
                            (double)ambient_temp, (double)sunlight_lux, (double)battery_pct);
    jint values[4] = {
        (jint)lrintf(g_runtime.governor.freq_scale * 1000000.0f),
        (jint)lrintf(g_runtime.governor.fps_cap * 1000.0f),
        (jint)lrintf(g_runtime.governor.sharpen_scale * 1000000.0f),
        (jint)g_runtime.governor.throttled
    };
    pthread_mutex_unlock(&g_runtime_mutex);
    return new_int_array(env, values, 4);
}

JNIEXPORT jint JNICALL
Java_ai_vinext_ViNextBridge_nativeVadReset(JNIEnv *env, jclass cls,
                                            jint threshold, jint silence_frames,
                                            jint wake_hangover_frames) {
    (void)env; (void)cls;
    if (threshold < 1 || threshold > 32767 || silence_frames < 1 || silence_frames > 10000 ||
        wake_hangover_frames < 1 || wake_hangover_frames > 10000) return -1;
    pthread_mutex_lock(&g_runtime_mutex);
    if (!g_runtime.initialized) { pthread_mutex_unlock(&g_runtime_mutex); return -2; }
    ph_audio_vad_init(&g_runtime.vad, (uint32_t)threshold,
                      (uint32_t)silence_frames, (uint32_t)wake_hangover_frames);
    g_runtime.vad_configured = 1;
    pthread_mutex_unlock(&g_runtime_mutex);
    return 0;
}

JNIEXPORT jintArray JNICALL
Java_ai_vinext_ViNextBridge_nativeVadProcess(JNIEnv *env, jclass cls, jshortArray jpcm) {
    (void)cls;
    if (!jpcm) return NULL;
    jsize length = (*env)->GetArrayLength(env, (jarray)jpcm);
    if (length < 1 || length > (jsize)(AUDIO_RT_BLOCK_CAP * 16u)) return NULL;
    int16_t samples[AUDIO_RT_BLOCK_CAP * 16u];
    (*env)->GetShortArrayRegion(env, jpcm, 0, length, (jshort *)samples);
    pthread_mutex_lock(&g_runtime_mutex);
    if (!g_runtime.initialized || !g_runtime.vad_configured) {
        pthread_mutex_unlock(&g_runtime_mutex);
        return NULL;
    }
    int state = ph_audio_vad_process(&g_runtime.vad, samples, (size_t)length, NULL, NULL, NULL);
    jint values[6] = { (jint)state, (jint)g_runtime.vad.sleeping,
                       (jint)g_runtime.vad.frames_below_threshold,
                       (jint)g_runtime.vad.frames_above_wake_threshold,
                       (jint)g_runtime.vad.sleep_transitions,
                       (jint)g_runtime.vad.wake_transitions };
    pthread_mutex_unlock(&g_runtime_mutex);
    return state < 0 ? NULL : new_int_array(env, values, 6);
}

JNIEXPORT jbyteArray JNICALL
Java_ai_vinext_ViNextBridge_nativeRenderSdfRgba(JNIEnv *env, jclass cls,
                                                jint w, jint h, jfloat yaw, jfloat pitch,
                                                jfloat dist, jfloat morph) {
    (void)cls;
    if (w <= 0 || h <= 0 || w > 512 || h > 384 || !isfinite(yaw) || !isfinite(pitch) ||
        !isfinite(dist) || !isfinite(morph) || pitch < -1.55f || pitch > 1.55f ||
        dist < 1.0f || dist > 12.0f || morph < -2.0f || morph > 2.0f) return NULL;
    size_t pixels = (size_t)w * (size_t)h;
    if (pixels > (size_t)INT_MAX / 4u) return NULL;
    size_t sz = pixels * 4u;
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
        const char *detail = (*env)->GetStringUTFChars(env, jdetail, NULL);
        if (detail) {
            size_t len = strlen(detail);
            if (len >= sizeof(snap.detail)) len = sizeof(snap.detail) - 1u;
            memcpy(snap.detail, detail, len);
            (*env)->ReleaseStringUTFChars(env, jdetail, detail);
        }
    }
    tt_init(&snap.trace);
    tt_exec_set(&snap.trace, 0, 1, "android_exception");
    char output[4096];
    if (ct_format_issue_json(1, &snap, output, sizeof(output), NULL) != CT_OK) return NULL;
    return (*env)->NewStringUTF(env, output);
}

JNIEXPORT jint JNICALL Java_ai_vinext_ViNextBridge_nativeVerifyArtifact(
    JNIEnv *env, jclass type, jbyteArray payload, jbyteArray signature, jbyteArray key, jboolean ota) {
    (void)type;
    if (!payload || !key || (*env)->GetArrayLength(env, key) != SLH_PK_BYTES) return -1;
    jsize len = (*env)->GetArrayLength(env, payload);
    if (len <= 0 || (size_t)len > (ota ? VN_OTA_MAX_BYTES : VN_MODULE_MAX_BYTES) ||
        (!ota && (!signature || (*env)->GetArrayLength(env, signature) != VN_MODULE_SIGNATURE_BYTES))) return -1;
    uint8_t *bytes = (uint8_t *)malloc((size_t)len);
    if (!bytes) return -1;
    slh_pk_t trusted;
    (*env)->GetByteArrayRegion(env, key, 0, SLH_PK_BYTES, (jbyte *)trusted.raw);
    (*env)->GetByteArrayRegion(env, payload, 0, len, (jbyte *)bytes);
    if ((*env)->ExceptionCheck(env)) { free(bytes); return -1; }
    int ok;
    if (ota) ok = vn_ota_verify_envelope(bytes, (size_t)len, &trusted);
    else {
        uint8_t envelope[VN_MODULE_SIGNATURE_BYTES];
        (*env)->GetByteArrayRegion(env, signature, 0, sizeof(envelope), (jbyte *)envelope);
        if ((*env)->ExceptionCheck(env)) { free(bytes); return -1; }
        ok = vn_module_verify(bytes, (size_t)len, envelope, sizeof(envelope), &trusted);
    }
    free(bytes);
    return ok;
}

/* ---------------------------------------------------------------------------
 * v9.0 OMNI-BRIDGE: clipboard / notification NUM-3 + SOMA-PULSE decode.
 * Returns a JSON descriptor, or null when the input is neither wire format.
 * {"kind":"num3","domain":..,"concept":..,"structure":..,"param":..,
 *  "tokens_est":..,"tier":..} | {"kind":"soma",...fields...} | null
 * ------------------------------------------------------------------------ */
static jstring ph_clip_to_jstring(JNIEnv *env, const char *text, int notification) {
    ph_clip_info_t info;
    int rc = notification ? ph_notification_decode(text, &info)
                          : ph_clipboard_decode(text, &info);
    if (rc != 0) return NULL;
    char out[512];
    int n;
    if (info.kind == PH_CLIP_NUM3) {
        n = snprintf(out, sizeof(out),
                     "{\"kind\":\"num3\",\"domain\":%d,\"concept\":%d,"
                     "\"structure\":%d,\"param\":%d,\"tokens_est\":%llu,\"tier\":%d}",
                     info.domain, info.concept, info.structure, info.param,
                     (unsigned long long)info.tokens_est, info.tier);
    } else if (info.kind == PH_CLIP_SOMA) {
        n = snprintf(out, sizeof(out),
                     "{\"kind\":\"soma\",\"soph\":%d,\"temp_centi\":%d,"
                     "\"energy_permille\":%d,\"heart_bpm\":%d,\"pressure_mmhg\":%d,"
                     "\"frag_permille\":%d,\"battery_permille\":%d}",
                     info.soph, info.temp_centi, info.energy_permille, info.heart_bpm,
                     info.pressure_mmhg, info.frag_permille, info.battery_permille);
    } else {
        return NULL;
    }
    if (n < 0 || (size_t)n >= sizeof(out)) return NULL;
    return (*env)->NewStringUTF(env, out);
}

JNIEXPORT jstring JNICALL
Java_ai_vinext_ViNextBridge_nativeDecodeClipboard(JNIEnv *env, jclass cls, jstring jtext) {
    (void)cls;
    if (!jtext) return NULL;
    const char *text = (*env)->GetStringUTFChars(env, jtext, NULL);
    if (!text) return NULL;
    jstring out = ph_clip_to_jstring(env, text, 0);
    (*env)->ReleaseStringUTFChars(env, jtext, text);
    return out;
}

JNIEXPORT jstring JNICALL
Java_ai_vinext_ViNextBridge_nativeDecodeNotification(JNIEnv *env, jclass cls, jstring jtext) {
    (void)cls;
    if (!jtext) return NULL;
    const char *text = (*env)->GetStringUTFChars(env, jtext, NULL);
    if (!text) return NULL;
    jstring out = ph_clip_to_jstring(env, text, 1);
    (*env)->ReleaseStringUTFChars(env, jtext, text);
    return out;
}
