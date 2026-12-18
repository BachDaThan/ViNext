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
        { "こんにちは", VN_LANG_JA }, { "안녕하세요", VN_LANG_KO },
        { "你好", VN_LANG_ZH }, { "مرحبا", VN_LANG_AR },
        { "привет", VN_LANG_RU }, { "hola, gracias", VN_LANG_ES }
    };
    for (size_t i = 0; i < sizeof(routes) / sizeof(routes[0]); i++) {
        vn_language_route_t route;
        assert(vn_language_route(&pager, routes[i].text, &route) == 0);
        assert(route.language == routes[i].expected);
        assert(route.codepoints > 0u && route.confidence >= 0.55f && route.confidence <= 0.99f);
    }

    vn_translation_result_t translation;
    assert(vn_translate_conformal("Hello!", VN_LANG_EN, VN_LANG_VI, &translation) == VN_TRANSLATE_OK);
    assert(translation.translated && strcmp(translation.target, "xin chào") == 0);
    assert(vn_translate_conformal("unseen phrase", VN_LANG_EN, VN_LANG_VI, &translation) == VN_TRANSLATE_SAFE_SILENCE);
    assert(translation.safe_silence && translation.target[0] == '\0');

    hdcmem_db_t db;
    assert(hdcmem_open(&db, memory_path) == 0);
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
    hdcmem_close(&db);
    kpgr_close(&pager);
    (void)remove(memory_path);
    (void)remove(pager_path);
    puts("[phantom] on-demand language seeds, routing, phrasebook fallback, lock, and dubbing PASS");
}

int main(void) {
    test_edition_and_voice();
    test_device_profiles();
    test_media_wallpaper();
    test_language_and_dubbing();
    puts("[phantom] Edition 1 / Edition 2 integrated reality checks PASS");
    return 0;
}
