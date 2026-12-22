#include "../targets/phantom_reality.h"
#include "../targets/phantom_edition.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TEST_PCM_CAP (16000u * 20u)

static int16_t g_pcm[TEST_PCM_CAP];
static size_t g_pcm_count;
static int g_sleep_calls;
static int g_wake_calls;
static uint32_t g_scrub_stop_calls;
static uint32_t g_scrub_last_epoch;

static void count_sleep(void *ctx) { (void)ctx; g_sleep_calls++; }
static void count_wake(void *ctx) { (void)ctx; g_wake_calls++; }
static void count_scrub_stop(void *ctx, uint32_t epoch) {
    (void)ctx;
    g_scrub_stop_calls++;
    g_scrub_last_epoch = epoch;
}

static int capture_pcm(const int16_t *samples, size_t count, void *ctx) {
    (void)ctx;
    if (!samples || count > TEST_PCM_CAP - g_pcm_count) return -1;
    memcpy(g_pcm + g_pcm_count, samples, count * sizeof(samples[0]));
    g_pcm_count += count;
    return 0;
}

static void test_edition_and_voice(void) {
    vn_phantom_edition_contract_t contract = vn_phantom_launcher_contract();
    assert(contract.abi_version == VN_PHANTOM_EDITION_ABI);
    assert(contract.os_edition == VN_PHANTOM_OS_EDITION);
    assert(contract.launcher_edition == VN_PHANTOM_LAUNCHER_EDITION);
    assert(contract.launcher_feature_mask == VN_PHANTOM_FEATURE_MASK);
    assert(vn_voice_seed_count() == VN_VOICE_PERSONA_COUNT);

    for (size_t i = 0; i < vn_voice_seed_count(); i++) {
        size_t bytes = 0;
        const vn_voice_seed_t *seed = vn_voice_seed_get(i, &bytes);
        assert(seed && seed->canonical_id != 0 && bytes == seed->payload_bytes);
        assert(isfinite(seed->base_f0_hz) && seed->base_f0_hz >= 60.0f);
    }
    assert(vn_voice_seed_get(VN_VOICE_PERSONA_COUNT, NULL) == NULL);

    vn_voice_adaptation_t adaptation;
    vn_voice_adaptation_init(&adaptation, 0);
    assert(adaptation.canonical_id == vn_voice_seed_get(0, NULL)->canonical_id);
    g_pcm_count = 0;
    size_t emitted = vn_voice_synthesize_stream(0, VN_MEDIA_VIDEO, VN_EMOTION_WARM,
                                                &adaptation, "Hello there! Xin chào.",
                                                capture_pcm, NULL);
    assert(emitted > 0 && emitted == g_pcm_count && g_pcm_count > 512u);

    vn_voice_gate_report_t gate;
    assert(vn_voice_metamorphic_gate(0, g_pcm, g_pcm_count, 16000u, &gate) == 1);
    assert(gate.passed && gate.checks_passed == gate.checks_total);
    assert(gate.pitch_hz >= 55.0f && gate.pitch_hz <= 500.0f);

    adaptation.canonical_id++;
    assert(vn_voice_synthesize_stream(0, VN_MEDIA_GAME, VN_EMOTION_NEUTRAL,
                                      &adaptation, "blocked", NULL, NULL) == 0);

    tts_cfg_t cfg;
    tts_default_cfg(&cfg);
    const char *samples[] = {
        "こんにちは。", "안녕하세요.", "你好。", "مرحبا.", "привет.", "hola, gracias!"
    };
    for (size_t i = 0; i < sizeof(samples) / sizeof(samples[0]); i++) {
        int16_t *pcm = NULL;
        size_t count = 0;
        assert(tts_synthesize_buf(samples[i], &cfg, &pcm, &count) == 0);
        assert(pcm && count > 128u);
        free(pcm);
    }
    const char invalid_utf8[] = { (char)0xc0, (char)0x80, '\0' };
    int16_t *bad_pcm = NULL;
    size_t bad_count = 0;
    assert(tts_synthesize_buf(invalid_utf8, &cfg, &bad_pcm, &bad_count) != 0);
    assert(bad_pcm == NULL && bad_count == 0);
    puts("[phantom] edition contract, persona TTS, acoustic gate, and bounded script routing PASS");
}

static void test_voice_channels(void) {
    ph_voice_mixer_t *mixer = (ph_voice_mixer_t *)calloc(1, sizeof(*mixer));
    assert(mixer && ph_voice_mixer_init(mixer) == 0);
    assert(mixer->channels[TTS_ROLE_INTERNAL_THOUGHT].reverb_mix > 0.0f);
    assert(mixer->channels[TTS_ROLE_SYSTEM_NOTIFICATION].reverb_mix == 0.0f);
    assert(ph_voice_mixer_set_gain(mixer, TTS_ROLE_SYSTEM_NOTIFICATION, 0.5f) == 0);
    assert(ph_voice_mixer_set_gain(mixer, TTS_ROLE_NARRATOR, 3.0f) != 0);

    tts_cfg_t character, thought_cfg;
    tts_default_cfg(&character);
    character.base_f0_hz = 186.0f;
    character.formant_scale = 1.04f;
    character.emotion_contour = 0.55f;
    thought_cfg = character;
    assert(tts_cfg_set_role(&thought_cfg, TTS_ROLE_INTERNAL_THOUGHT, &character) == 0);
    assert(thought_cfg.role == TTS_ROLE_INTERNAL_THOUGHT && thought_cfg.base_f0_hz == 186.0f);
    assert(thought_cfg.formant_scale == character.formant_scale && thought_cfg.volume < character.volume);
    tts_cfg_t notification_cfg;
    tts_default_cfg(&notification_cfg);
    assert(tts_cfg_set_role(&notification_cfg, TTS_ROLE_SYSTEM_NOTIFICATION, NULL) == 0);
    assert(notification_cfg.role == TTS_ROLE_SYSTEM_NOTIFICATION && notification_cfg.base_f0_hz == 218.0f);
    assert(notification_cfg.breathiness == 0.0f && notification_cfg.volume < character.volume);

    ph_voice_channel_t thought, offscreen;
    assert(ph_voice_channel_init(&thought, TTS_ROLE_INTERNAL_THOUGHT) == 0);
    g_pcm_count = 0;
    size_t emitted = ph_voice_channel_synthesize(&thought, &character, "I am thinking quietly.",
                                                 capture_pcm, NULL);
    assert(emitted > 0u && emitted == g_pcm_count && thought.samples_processed == emitted);
    assert(thought.reverb_cursor != 0u);

    assert(ph_voice_channel_init(&offscreen, TTS_ROLE_OFFSCREEN_DIALOGUE) == 0);
    g_pcm_count = 0;
    assert(ph_voice_channel_synthesize(&offscreen, &character, "do not recreate", capture_pcm, NULL) == 0u);
    assert(g_pcm_count == 0u);

    int16_t narrator[64], thoughts[64], dialogue[64], notification[64], mixed[64];
    for (size_t i = 0; i < 64u; i++) {
        narrator[i] = 3000;
        thoughts[i] = 2000;
        dialogue[i] = -1000;
        notification[i] = 1000;
    }
    const int16_t *inputs[4] = { narrator, thoughts, dialogue, notification };
    assert(ph_voice_mixer_mix(mixer, inputs, 64u, mixed, 64u) == 64u);
    assert(mixer->mixed_samples == 64u);
    int nonzero = 0;
    for (size_t i = 0; i < 64u; i++) if (mixed[i] != 0) nonzero = 1;
    assert(nonzero);
    int16_t solo[64];
    for (size_t i = 0; i < 64u; i++) solo[i] = 1000;
    const int16_t *isolated_inputs[4] = { NULL, NULL, NULL, solo };
    assert(ph_voice_mixer_mix(mixer, isolated_inputs, 64u, mixed, 64u) == 64u);
    for (size_t i = 0; i < 64u; i++) assert(mixed[i] == 380); /* notification gain x fader */
    isolated_inputs[3] = NULL;
    isolated_inputs[2] = dialogue;
    assert(ph_voice_mixer_mix(mixer, isolated_inputs, 64u, mixed, 64u) == 64u);
    assert(memcmp(mixed, dialogue, sizeof(dialogue)) == 0); /* off-screen source remains exact */
    free(mixer);
    puts("[phantom] four isolated voice channels, character-locked thought reverb, and mixer PASS");
}

static void test_device_profiles(void) {
    vn_device_profile_t profile;
    assert(vn_device_profile(VN_DEVICE_SMART_TV, 1920u, 1080u, &profile) == 0);
    assert(profile.grid_columns == 8u && profile.minimum_target_px >= 48u);
    assert(profile.prefer_dpad_focus && (profile.input_mask & VN_INPUT_MASK(VN_INPUT_TV_DPAD)));
    assert(vn_device_profile(VN_DEVICE_PHONE, 390u, 844u, &profile) == 0);
    assert(profile.grid_columns == 1u && (profile.input_mask & VN_INPUT_MASK(VN_INPUT_TOUCH)));
    assert(vn_device_profile(VN_DEVICE_CLASS_COUNT, 1920u, 1080u, &profile) != 0);

    vn_ui_event_t event;
    assert(vn_input_route(VN_DEVICE_SMART_TV, VN_INPUT_TV_DPAD, VN_ACTION_DOWN,
                          VN_KEYCODE_REMOTE_LEFT, 0, 0, 0, 0, &event) == 1);
    assert(event.type == VN_UI_EVENT_NAV_LEFT && event.consumed);
    assert(vn_input_route(VN_DEVICE_SMART_TV, VN_INPUT_TOUCH, VN_ACTION_UP,
                          0, 12, 24, 0, 0, &event) == 0);
    assert(event.type == VN_UI_EVENT_NONE && !event.consumed);
    assert(vn_input_route(VN_DEVICE_PHONE, VN_INPUT_GAMEPAD, VN_ACTION_DOWN,
                          VN_GAMEPAD_BUTTON_A, 0, 0, 0, 0, &event) == 1);
    assert(event.type == VN_UI_EVENT_ACTIVATE && event.consumed);
    puts("[phantom] adaptive device profiles and normalized input routing PASS");
}

static void test_media_wallpaper(void) {
    enum { W = 16, H = 16, PIXELS = W * H };
    uint8_t previous[PIXELS], current[PIXELS], next[PIXELS], output[PIXELS];
    memset(previous, 110, sizeof(previous));
    memset(current, 100, sizeof(current));
    memset(next, 90, sizeof(next));
    memcpy(output, current, sizeof(output));
    vn_privacy_rect_t rect = { 8u, 8u, 8u, 8u, 1u };
    vn_media_privacy_t privacy = { 0u, &rect, 1u };
    mfotl_mon_t monitor;
    mfotl_init(&monitor);
    vn_media_restore_workspace_t *workspace = calloc(1, sizeof(*workspace));
    assert(workspace);
    vn_media_restore_report_t report;
    assert(vn_media_restore_gray(previous, current, next, W, H, &privacy,
                                 &monitor, 1000u, output, workspace, &report) == 0);
    assert(report.protected_blocks == 1u && report.protected_pixels == 64u);
    assert(report.pino_blocks == 3u && report.excluded_by_mfotl == 0u);
    assert(memcmp(output + 8u * W + 8u, current + 8u * W + 8u, 8u) == 0);

    memcpy(output, current, sizeof(output));
    privacy.global_flags = MFOTL_MEDIA_PASSWORD;
    assert(vn_media_restore_gray(previous, current, next, W, H, &privacy,
                                 &monitor, 1000u, output, workspace, &report) == -2);
    assert(report.excluded_by_mfotl && memcmp(output, current, sizeof(output)) == 0);
    privacy.global_flags = 0u;
    rect.x = 15u;
    assert(vn_media_restore_gray(previous, current, next, W, H, &privacy,
                                 &monitor, 1000u, output, workspace, &report) == -1);
    free(workspace);

    int16_t in[128], enhanced[128];
    for (size_t i = 0; i < 128u; i++) in[i] = (int16_t)(9000.0 * sin(2.0 * 3.141592653589793 * 440.0 * (double)i / 16000.0));
    float gain_db = 0.0f;
    assert(vn_audio_bandwidth_enhance_bitnet(in, enhanced, 128u, 16000u, &gain_db) == 128u);
    assert(isfinite(gain_db));

    uint8_t rgba[NTC_TEX * NTC_TEX * 4u], decoded[NTC_TEX * NTC_TEX * 4u];
    for (size_t i = 0; i < sizeof(rgba); i += 4u) {
        rgba[i] = (uint8_t)((i / 4u) & 0xffu);
        rgba[i + 1u] = (uint8_t)((i / 16u) & 0xffu);
        rgba[i + 2u] = (uint8_t)(255u - rgba[i]);
        rgba[i + 3u] = 255u;
    }
    vn_wallpaper_t wallpaper;
    memset(&wallpaper, 0, sizeof(wallpaper));
    assert(vn_wallpaper_add(&wallpaper, rgba, 7u, 1, 1) == 0);
    assert(!vn_wallpaper_audio_is_muted(&wallpaper));
    assert(vn_wallpaper_decode(&wallpaper, decoded) == 0);
    size_t raw = 0, packed = 0;
    size_t reduction = vn_wallpaper_vram_reduction_pct(&wallpaper, &raw, &packed);
    assert(raw == sizeof(rgba) && packed > 0u && packed < raw && reduction > 0u);
    assert(vn_wallpaper_lifecycle(&wallpaper, VN_WALLPAPER_APP_SWITCH) == 0);
    assert(vn_wallpaper_is_frozen(&wallpaper) && vn_wallpaper_audio_is_muted(&wallpaper));
    assert(vn_wallpaper_lifecycle(&wallpaper, VN_WALLPAPER_RESUME) == 0);
    assert(!vn_wallpaper_is_frozen(&wallpaper) && !vn_wallpaper_audio_is_muted(&wallpaper));
    assert(vn_wallpaper_toggle_audio(&wallpaper, 0) == 0 && vn_wallpaper_audio_is_muted(&wallpaper));
    puts("[phantom] privacy-gated restoration, BitNet audio, and NTC wallpaper lifecycle PASS");
}

static void test_live_audio_thermal_history_and_sessions(void) {
    int16_t silence[160] = { 0 };
    int16_t voice[160];
    for (size_t i = 0; i < 160u; i++) voice[i] = 6000;
    ph_audio_vad_t vad;
    ph_audio_vad_init(&vad, 120u, 3u, 2u);
    g_sleep_calls = g_wake_calls = 0;
    assert(ph_audio_vad_process(&vad, silence, 160u, count_sleep, count_wake, NULL) == 0);
    assert(ph_audio_vad_process(&vad, silence, 160u, count_sleep, count_wake, NULL) == 0);
    assert(ph_audio_vad_process(&vad, silence, 160u, count_sleep, count_wake, NULL) == 1);
    assert(vad.sleeping && vad.sleep_transitions == 1u && g_sleep_calls == 1);
    assert(ph_audio_vad_process(&vad, voice, 160u, count_sleep, count_wake, NULL) == 1);
    assert(ph_audio_vad_process(&vad, voice, 160u, count_sleep, count_wake, NULL) == 0);
    assert(!vad.sleeping && vad.wake_transitions == 1u && g_wake_calls == 1);

    ph_sharpen_pid_t pid;
    ph_sharpen_pid_init(&pid);
    float at_target = ph_sharpen_pid_step(&pid, 39.0, 80.0);
    float hot = ph_sharpen_pid_step(&pid, 41.0, 80.0);
    assert(fabsf(at_target - 0.82f) < 0.001f && hot < at_target && pid.steps == 2u);
    assert(ph_sharpen_pid_step(&pid, 47.0, 80.0) == 0.0f);
    ph_thermal_gov_t gov;
    ph_gov_init(&gov, 41.0);
    ph_gov_step_battery(&gov, 40.0, 39.0, 25.0, 0.0, 80.0);
    assert(fabsf(gov.sharpen_scale - 0.82f) < 0.001f && gov.battery_pid.target_temp_c == 39.0);
    uint8_t low[16] = { 0, 255, 255, 0, 255, 0, 0, 255,
                        255, 0, 0, 255, 0, 255, 255, 0 };
    uint8_t soft[64], sharp[64];
    ph_superres_2x_governed(low, 4, 4, soft, 0.0f);
    ph_superres_2x_governed(low, 4, 4, sharp, 1.0f);
    assert(memcmp(soft, sharp, sizeof(soft)) != 0);
    audio_spatializer_t world_spatial;
    audio_spatializer_init(&world_spatial, 16000u);
    int16_t world_mono[32], world_stereo[64];
    for (size_t i = 0; i < 32u; i++) world_mono[i] = 8000;
    assert(ph_voice_spatialize_world(&world_spatial, world_mono, 32u,
                                     (vec3_t){ 2.0f, 0.0f, -5.0f },
                                     (vec3_t){ 0.0f, 0.0f, 0.0f },
                                     90.0f, 100, 100, world_stereo, 64u) == 64u);
    assert(world_stereo[1] > world_stereo[0]);
    assert(ph_voice_spatialize_world(&world_spatial, world_mono, 32u,
                                     (vec3_t){ 0.0f, 0.0f, 2.0f },
                                     (vec3_t){ 0.0f, 0.0f, 0.0f },
                                     90.0f, 100, 100, world_stereo, 64u) == 0u);

    int16_t *history_store = (int16_t *)malloc((size_t)PH_AUDIO_HISTORY_CAP * sizeof(int16_t));
    assert(history_store);
    ph_audio_history_t history;
    assert(ph_audio_history_init(&history, PH_AUDIO_HISTORY_RATE, history_store,
                                 PH_AUDIO_HISTORY_CAP) == 0);
    const int16_t short_samples[] = { 11, 22, 33, 44 };
    assert(ph_audio_history_append(&history, short_samples, 4u) == 4u);
    int16_t readback[8] = { 0 };
    assert(ph_audio_history_read(&history, 0u, readback, 8u) == 4u);
    assert(memcmp(short_samples, readback, sizeof(short_samples)) == 0);
    size_t long_count = (size_t)PH_AUDIO_HISTORY_CAP + 4u;
    int16_t *long_samples = (int16_t *)malloc(long_count * sizeof(int16_t));
    assert(long_samples);
    for (size_t i = 0; i < long_count; i++) long_samples[i] = (int16_t)(i % 30000u);
    assert(ph_audio_history_append(&history, long_samples, long_count) == PH_AUDIO_HISTORY_CAP);
    uint64_t earliest = history.samples_written - PH_AUDIO_HISTORY_CAP;
    assert(ph_audio_history_read(&history, earliest - 1u, readback, 1u) == 0u);
    assert(ph_audio_history_read(&history, earliest, readback, 1u) == 1u);
    assert(readback[0] == long_samples[4]);
    free(long_samples);
    free(history_store);

    static audio_rt_ring_t scrub_ring;
    audio_rt_ring_init(&scrub_ring);
    const int16_t stale[] = { 1000, 2000, 3000 };
    int16_t ring_out[8];
    assert(audio_rt_ring_push(&scrub_ring, stale, 3u) == 3u);
    assert(audio_rt_ring_pop(&scrub_ring, ring_out, 1u) == 1u);
    ph_scrub_controller_t scrub;
    ph_scrub_init(&scrub, 120u);
    g_scrub_stop_calls = 0;
    assert(ph_scrub_update(&scrub, &scrub_ring, 100u, 4000u, 1,
                           count_scrub_stop, NULL) == 0);
    assert(g_scrub_stop_calls == 1u && g_scrub_last_epoch == audio_rt_ring_epoch(&scrub_ring));
    assert(audio_rt_ring_pop(&scrub_ring, ring_out, 8u) == 0u);
    const int16_t new_audio[] = { 9000, 9000 };
    assert(audio_rt_ring_push(&scrub_ring, new_audio, 2u) == 2u);
    assert(ph_scrub_update(&scrub, &scrub_ring, 160u, 5500u, 1,
                           count_scrub_stop, NULL) == 0);
    assert(audio_rt_ring_pop(&scrub_ring, ring_out, 8u) == 0u);
    assert(ph_scrub_update(&scrub, &scrub_ring, 200u, 6000u, 0, NULL, NULL) == 0);
    assert(ph_scrub_update(&scrub, &scrub_ring, 270u, 6000u, 0, NULL, NULL) == 0);
    assert(ph_scrub_update(&scrub, &scrub_ring, 280u, 6000u, 0, NULL, NULL) == 1);
    assert(scrub.pending_position_ms == 6000u && g_scrub_stop_calls == 2u);

    static kpgr_t pager;
    static uint8_t pager_ram[512];
    const char *pager_path = "build/test_phantom_session.kpgr";
    const char *db_path = "build/test_phantom_session.hdc";
    (void)remove(pager_path);
    (void)remove(db_path);
    assert(kpgr_open(&pager, pager_path, pager_ram, sizeof(pager_ram), 512u) == 0);
    hdcmem_db_t db;
    assert(hdcmem_open(&db, db_path) == 0);
    uint8_t restored[HDCMEM_SESSION_PROFILE_MAX_BYTES];
    uint16_t restored_len = 0;
    int context_reset = 0;
    assert(ph_session_activate(&pager, &db, "video-A", NULL, 0u, restored, sizeof(restored),
                               &restored_len, &context_reset) == 0);
    assert(context_reset == 1 && restored_len == 0u && pager.session_hash == db.active_session_hash);
    const uint8_t page[] = { 1, 3, 5, 7 };
    assert(kpgr_put(&pager, "session-page", "page descriptor", page, sizeof(page), NULL, NULL) == 0);
    assert(kpgr_fetch(&pager, "session-page", NULL) != NULL && pager.ram_used > 0u);
    const uint8_t profile_a[] = { 0xa1, 0xa2, 0xa3, 0xa4 };
    const uint8_t profile_b[] = { 0xb1, 0xb2 };
    assert(ph_session_activate(&pager, &db, "video-B", profile_a, sizeof(profile_a),
                               restored, sizeof(restored), &restored_len, &context_reset) == 0);
    assert(context_reset == 1 && restored_len == 0u && pager.ram_used == 0u);
    assert(ph_session_activate(&pager, &db, "video-A", profile_b, sizeof(profile_b),
                               restored, sizeof(restored), &restored_len, &context_reset) == 0);
    assert(context_reset == 0 && restored_len == sizeof(profile_a));
    assert(memcmp(restored, profile_a, sizeof(profile_a)) == 0);
    assert(pager.session_hash == hdcmem_session_hash("video-A"));
    hdcmem_close(&db);
    assert(hdcmem_open(&db, db_path) == 0);
    assert(ph_session_activate(&pager, &db, "video-B", NULL, 0u, restored, sizeof(restored),
                               &restored_len, &context_reset) == 0);
    assert(context_reset == 0 && restored_len == sizeof(profile_b));
    assert(memcmp(restored, profile_b, sizeof(profile_b)) == 0);
    hdcmem_close(&db);
    kpgr_close(&pager);
    (void)remove(pager_path);
    (void)remove(db_path);
    puts("[phantom] VAD sleep/wake, 39 C PID, 60 s history, scrub flush, and session restoration PASS");
}

static void test_language_and_dubbing(void) {
    static kpgr_t pager;
    static uint8_t page_ram[VN_LANGUAGE_RESIDENT_RAM_CAP];
    const char *pager_path = "build/test_phantom_reality.kpgr";
    const char *memory_path = "build/test_phantom_reality.hdc";
    (void)remove(pager_path);
    (void)remove(memory_path);
    assert(kpgr_open(&pager, pager_path, page_ram, sizeof(page_ram), 512u) == 0);
    assert(vn_language_seed_install(&pager) == 0);
    for (int i = 0; i < (int)VN_LANGUAGE_COUNT; i++) {
        uint32_t size = 0;
        const uint8_t *seed = vn_language_seed_fetch(&pager, (vn_language_t)i, &size);
        assert(seed && size > 0u && size <= VN_LANGUAGE_SEED_MAX_BYTES);
    }

    static const struct { const char *text; vn_language_t expected; } routes[] = {
        { "xin chào, bạn", VN_LANG_VI }, { "hello, thanks", VN_LANG_EN },
        { "thank you", VN_LANG_EN }, { "こんにちは", VN_LANG_JA }, { "안녕하세요", VN_LANG_KO },
        { "你好", VN_LANG_ZH }, { "مرحبا", VN_LANG_AR },
        { "привет", VN_LANG_RU }, { "hola, gracias", VN_LANG_ES }
    };
    vn_language_calibration_t calibration;
    vn_language_calibration_init(&calibration);
    for (size_t i = 0; i < sizeof(routes) / sizeof(routes[0]); i++) {
        vn_language_route_t route;
        assert(vn_language_route(&pager, routes[i].text, &route) == 0);
        assert(route.language == routes[i].expected && route.accepted);
        assert(route.codepoints > 0u && route.confidence >= 0.55f && route.confidence <= 0.99f);
        for (int repeat = 0; repeat < 16; repeat++)
            assert(vn_language_calibration_add(&calibration, route.class_scores, routes[i].expected) == 0);
    }
    vn_language_route_t calibrated_route, empty_calibrated_route;
    assert(vn_language_route_calibrated(&pager, "hello, thanks", &calibration, &calibrated_route) == 0);
    assert(calibrated_route.accepted && calibrated_route.conformal_candidates == 1u &&
           calibrated_route.conformal_p_value > 0.10f);
    vn_language_calibration_t empty_calibration;
    vn_language_calibration_init(&empty_calibration);
    assert(vn_language_route_calibrated(&pager, "hello, thanks", &empty_calibration,
                                        &empty_calibrated_route) == 0);
    assert(!empty_calibrated_route.accepted && empty_calibrated_route.conformal_candidates > 1u);
    empty_calibration.counts[VN_LANG_EN] = VN_LANGUAGE_CALIBRATION_CAP + 1u;
    assert(vn_language_route_calibrated(&pager, "hello, thanks", &empty_calibration,
                                       &empty_calibrated_route) == -5);
    vn_language_route_t short_route;
    assert(vn_language_route(NULL, "hello", &short_route) == 0 && !short_route.accepted);

    vn_translation_result_t translation;
    assert(vn_translate_conformal("Hello!", VN_LANG_EN, VN_LANG_VI, &translation) == VN_TRANSLATE_OK);
    assert(translation.translated && strcmp(translation.target, "xin chào") == 0);
    assert(vn_translate_conformal("unseen phrase", VN_LANG_EN, VN_LANG_VI, &translation) == VN_TRANSLATE_SAFE_SILENCE);
    assert(translation.safe_silence && translation.target[0] == '\0');
    assert(vn_translate_conformal("I am fine", VN_LANG_EN, VN_LANG_VI, &translation) == VN_TRANSLATE_OK);
    assert(strcmp(translation.target, "tôi khỏe") == 0);
    assert(vn_phrasebook_count() == 18u);
    assert(vn_phrasebook_entry(0u, VN_LANG_EN, VN_LANG_VI, &translation) == VN_TRANSLATE_OK);
    assert(strcmp(translation.source, "hello") == 0 && strcmp(translation.target, "xin chào") == 0);
    for (size_t phrase_index = 0; phrase_index < vn_phrasebook_count(); phrase_index++) {
        assert(vn_phrasebook_entry(phrase_index, VN_LANG_EN, VN_LANG_VI, &translation) == VN_TRANSLATE_OK);
        assert(translation.source[0] != '\0' && translation.target[0] != '\0');
    }
    assert(vn_phrasebook_entry(vn_phrasebook_count(), VN_LANG_EN, VN_LANG_VI,
                               &translation) == VN_TRANSLATE_ERROR);
    assert(vn_phrasebook_entry(0u, (vn_language_t)VN_LANGUAGE_COUNT, VN_LANG_VI,
                               &translation) == VN_TRANSLATE_ERROR);
    assert(vn_phrasebook_entry(0u, VN_LANG_EN, VN_LANG_VI, NULL) == VN_TRANSLATE_ERROR);

    hdcmem_db_t db;
    assert(hdcmem_open(&db, memory_path) == 0);
    int16_t identity_pcm[1024], identity_copy[1024];
    for (size_t i = 0; i < 1024u; i++) {
        double t = (double)i / 16000.0;
        identity_pcm[i] = (int16_t)(11000.0 * sin(2.0 * 3.141592653589793 * 330.0 * t) +
                                    3500.0 * sin(2.0 * 3.141592653589793 * 1800.0 * t));
    }
    uint32_t speaker_record = 0, output_record = 0;
    assert(hdcmem_speaker_enroll(&db, "speaker_01", identity_pcm, 1024u, 16000u,
                                 &speaker_record) == 0);
    assert(hdcmem_audio_output_enroll(&db, HDCMEM_AUDIO_OUTPUT_LE_AUDIO, "earbud_01",
                                      identity_pcm, 1024u, 16000u, &output_record) == 0);
    assert(speaker_record != 0u && output_record != 0u);
    char matched_speaker[64];
    float voice_similarity = 0.0f;
    assert(ph_voice_route_offscreen(&db, identity_pcm, 1024u, 16000u, identity_copy, 1024u,
                                    matched_speaker, sizeof(matched_speaker),
                                    &voice_similarity) == 1);
    assert(strcmp(matched_speaker, "speaker_01") == 0 && voice_similarity == 1.0f);
    assert(memcmp(identity_pcm, identity_copy, sizeof(identity_pcm)) == 0);
    int16_t unrelated_pcm[1024];
    for (size_t i = 0; i < 1024u; i++) {
        double t = (double)i / 16000.0;
        unrelated_pcm[i] = (int16_t)(11000.0 * sin(2.0 * 3.141592653589793 * 930.0 * t) +
                                     3500.0 * sin(2.0 * 3.141592653589793 * 3100.0 * t));
    }
    assert(ph_voice_route_offscreen(&db, unrelated_pcm, 1024u, 16000u, identity_copy, 1024u,
                                    matched_speaker, sizeof(matched_speaker),
                                    &voice_similarity) == 0);
    assert(matched_speaker[0] == '\0' && voice_similarity < 0.70f);
    uint32_t lock_id = 0;
    assert(vn_language_lock_set(&db, "com.example.game", VN_LANG_EN, VN_LANG_VI, &lock_id) == 0);
    assert(lock_id != 0u);
    vn_language_t source, target;
    assert(vn_language_lock_get(&db, "com.example.game", &source, &target) == 0);
    assert(source == VN_LANG_EN && target == VN_LANG_VI);

    int16_t dubbing[16000u * 4u];
    size_t dubbing_samples = 0;
    assert(vn_translate_and_dub(&pager, "com.example.game", &db, 0u, VN_MEDIA_VIDEO,
                                "hello", dubbing, sizeof(dubbing) / sizeof(dubbing[0]),
                                &dubbing_samples, &translation) == VN_TRANSLATE_OK);
    assert(dubbing_samples > 0u && translation.translated && strcmp(translation.target, "xin chào") == 0);
    assert(vn_language_lock_clear(&db, "com.example.game") == 0);
    assert(vn_language_lock_get(&db, "com.example.game", &source, &target) != 0);
    dubbing_samples = 0u;
    assert(vn_translate_and_dub_calibrated(&pager, NULL, &db, 0u, VN_MEDIA_VIDEO,
                                           &calibration, "thank you", dubbing,
                                           sizeof(dubbing) / sizeof(dubbing[0]),
                                           &dubbing_samples, &translation) == VN_TRANSLATE_OK);
    assert(dubbing_samples > 0u && translation.translated && strcmp(translation.target, "cảm ơn") == 0);
    dubbing_samples = 123u;
    assert(vn_translate_and_dub(&pager, NULL, &db, 0u, VN_MEDIA_VIDEO, "hello",
                                dubbing, sizeof(dubbing) / sizeof(dubbing[0]),
                                &dubbing_samples, &translation) == VN_TRANSLATE_SAFE_SILENCE);
    assert(dubbing_samples == 0u && translation.safe_silence && translation.target[0] == '\0');
    hdcmem_close(&db);
    kpgr_close(&pager);
    (void)remove(memory_path);
    (void)remove(pager_path);
    puts("[phantom] on-demand language seeds, routing, phrasebook fallback, lock, and dubbing PASS");
}

static void test_clipboard_wires(void) {
    ph_clip_info_t ci;

    /* valid NUM-3 wire (chained Verhoeff) */
    assert(ph_clipboard_decode("1.200.003.042.43", &ci) == 0);
    assert(ci.kind == PH_CLIP_NUM3);
    assert(ci.domain == 1 && ci.concept == 200 && ci.structure == 3 && ci.param == 42);
    assert(ci.tier == 1 && ci.tokens_est > 0);
    assert(ph_clipboard_classify("1.200.003.042.43") == PH_CLIP_NUM3);

    /* corrupted checksum fails closed -> plain text */
    assert(ph_clipboard_decode("1.200.003.042.49", &ci) != 0);
    assert(ci.kind == PH_CLIP_TEXT);
    assert(ph_clipboard_classify("1.200.003.042.49") == PH_CLIP_TEXT);

    /* valid SOMA-PULSE wire (mod-10 checksum) */
    assert(ph_clipboard_decode("2.865.800.072.118.042.910.4", &ci) == 0);
    assert(ci.kind == PH_CLIP_SOMA);
    assert(ci.soph == 2 && ci.temp_centi == 3650 && ci.heart_bpm == 72);
    assert(ci.energy_permille == 800 && ci.pressure_mmhg == 118);
    assert(ci.frag_permille == 42 && ci.battery_permille == 910);
    assert(ph_clipboard_classify("2.865.800.072.118.042.910.4") == PH_CLIP_SOMA);

    /* notification channel shares the codec but is audited separately */
    assert(ph_notification_decode("2.865.800.072.118.042.910.4", &ci) == 0);
    assert(ci.kind == PH_CLIP_SOMA);
    assert(ph_notification_decode("1.200.003.042.43", &ci) == 0);
    assert(ci.kind == PH_CLIP_NUM3);

    /* URL / empty classification (no decode) */
    assert(ph_clipboard_decode("https://vinext.com", &ci) != 0 && ci.kind == PH_CLIP_URL);
    assert(ph_clipboard_decode("   \n", &ci) != 0 && ci.kind == PH_CLIP_EMPTY);
    assert(ph_clipboard_classify("hello world") == PH_CLIP_TEXT);
    assert(ph_clipboard_classify(NULL) == PH_CLIP_EMPTY);

    puts("[phantom] clipboard/notification NUM-3 + SOMA-PULSE decode (fail closed) PASS");
}

int main(void) {
    test_edition_and_voice();
    test_voice_channels();
    test_device_profiles();
    test_media_wallpaper();
    test_live_audio_thermal_history_and_sessions();
    test_language_and_dubbing();
    test_clipboard_wires();
    puts("[phantom] Edition 1 / Edition 2 integrated reality checks PASS");
    return 0;
}
