#ifndef VINEXT_PHANTOM_REALITY_H
#define VINEXT_PHANTOM_REALITY_H

#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>

#include "../ai_train/hdc_memory.h"
#include "../ai_train/kolmogorov_pager.h"
#include "../ai_train/seal_bitnet.h"
#include "../grammar/layout_flex.h"
#include "../graphics_physics/gp.h"
#include "../security/security.h"
#include "phantom_launcher.h"
#include "tts_formant.h"

/* Edition 1 kernel / Edition 2 launcher share these bounded routing enums. */
typedef enum {
    VN_MEDIA_GAME = 0,
    VN_MEDIA_VIDEO = 1,
    VN_MEDIA_CALL = 2
} vn_media_context_t;

typedef enum {
    VN_EMOTION_NEUTRAL = 0,
    VN_EMOTION_WARM = 1,
    VN_EMOTION_EXCITED = 2,
    VN_EMOTION_CALM = 3,
    VN_EMOTION_SAD = 4
} vn_emotion_t;

#define VN_VOICE_PERSONA_COUNT 4u
#define VN_VOICE_SEED_MAX_BYTES 4096u

typedef struct {
    const char *id;
    uint32_t canonical_id;
    float base_f0_hz;
    float speed;
    float volume;
    float formant_scale;
    float breathiness;
    float emotion_intensity;
    float pitch_variance;
    uint16_t pause_comma_ms;
    uint16_t pause_sentence_ms;
    uint16_t breath_pause_ms;
    uint16_t payload_bytes;
} vn_voice_seed_t;

typedef struct {
    uint32_t canonical_id; /* immutable seed identity; SEAL cannot change it */
    float f0_scale;
    float speed_scale;
    float volume_scale;
    float breath_delta;
    float emotion_delta;
    float pause_scale;
    uint32_t accepted_edits;
} vn_voice_adaptation_t;

typedef struct {
    float rms;
    float zero_crossing_rate;
    float pitch_hz;
    float spectral_tilt;
    float metamorphic_error;
    uint32_t checks_passed;
    uint32_t checks_total;
    uint8_t passed;
} vn_voice_gate_report_t;

typedef struct {
    float loss_before;
    float loss_after;
    float confidence;
    uint32_t accepted_edits;
    uint8_t accepted;
    uint8_t canonical_preserved;
    vn_voice_gate_report_t acoustic_gate;
} vn_voice_evolution_report_t;

size_t vn_voice_seed_count(void);
const vn_voice_seed_t *vn_voice_seed_get(size_t index, size_t *seed_bytes_out);
void vn_voice_adaptation_init(vn_voice_adaptation_t *adaptation, size_t persona);
size_t vn_voice_synthesize_stream(size_t persona, vn_media_context_t context,
                                  vn_emotion_t emotion,
                                  const vn_voice_adaptation_t *adaptation,
                                  const char *utf8_text, tts_pcm_cb on_pcm, void *ctx);
int vn_voice_metamorphic_gate(size_t persona, const int16_t *pcm, size_t samples,
                              uint32_t sample_rate, vn_voice_gate_report_t *report);
/* quality_class is a SEAL output class in [0, SEAL_OUT); seed identity is immutable. */
int vn_voice_evolve(seal_net_t *net, size_t persona, const int16_t *reference_pcm,
                    size_t samples, int quality_class,
                    vn_voice_adaptation_t *adaptation,
                    vn_voice_evolution_report_t *report);

/* MFOTL-protected media restoration. Caller initializes output as a copy of current;
 * excluded 8x8 blocks are never read from source frames and never written to output. */
#define VN_MEDIA_MAX_WIDTH  256
#define VN_MEDIA_MAX_HEIGHT 256
#define VN_MEDIA_BLOCK      8
#define VN_MEDIA_MAX_BLOCKS ((VN_MEDIA_MAX_WIDTH / VN_MEDIA_BLOCK) * (VN_MEDIA_MAX_HEIGHT / VN_MEDIA_BLOCK))
#define VN_MEDIA_MAX_PIXELS (VN_MEDIA_MAX_WIDTH * VN_MEDIA_MAX_HEIGHT)
#define VN_MEDIA_MAX_PRIVACY_RECTS 64u

typedef struct {
    uint16_t x, y, width, height;
    uint32_t flags;
} vn_privacy_rect_t;

typedef struct {
    uint32_t global_flags;
    const vn_privacy_rect_t *rects;
    size_t rect_count;
} vn_media_privacy_t;

typedef struct {
    ph_mv_t previous[VN_MEDIA_MAX_BLOCKS];
    ph_mv_t next[VN_MEDIA_MAX_BLOCKS];
    uint8_t temporal[VN_MEDIA_MAX_PIXELS];
} vn_media_restore_workspace_t;

typedef struct {
    uint32_t blocks_fused;
    uint32_t pino_blocks;
    uint32_t protected_blocks;
    uint32_t protected_pixels;
    uint64_t input_bytes;
    float temporal_mean_delta;
    uint8_t excluded_by_mfotl;
} vn_media_restore_report_t;

int vn_media_restore_gray(const uint8_t *previous, const uint8_t *current,
                          const uint8_t *next, int width, int height,
                          const vn_media_privacy_t *privacy,
                          const mfotl_mon_t *monitor, uint64_t now_ms,
                          uint8_t *output, vn_media_restore_workspace_t *workspace,
                          vn_media_restore_report_t *report);
size_t vn_audio_bandwidth_enhance_bitnet(const int16_t *input, int16_t *output,
                                         size_t samples, uint32_t sample_rate,
                                         float *high_band_gain_db_out);

/* Single 32x32 NTC tile; large wallpapers are tiled by the caller. */
typedef struct {
    ntc_rgba_tile_t ntc;
    uint32_t source_crc32;
    uint32_t generation;
    uint16_t audio_track_id;
    uint8_t is_live;
    uint8_t installed;
    _Atomic uint32_t runtime_flags;
} vn_wallpaper_t;

enum {
    VN_WALLPAPER_AUDIO_REQUESTED = 1u << 0,
    VN_WALLPAPER_APP_VISIBLE     = 1u << 1,
    VN_WALLPAPER_SCREEN_ON       = 1u << 2,
    VN_WALLPAPER_FROZEN          = 1u << 3,
    VN_WALLPAPER_AUDIO_MUTED     = 1u << 4
};

typedef enum {
    VN_WALLPAPER_APP_SWITCH = 0,
    VN_WALLPAPER_SCREEN_OFF = 1,
    VN_WALLPAPER_RESUME = 2
} vn_wallpaper_event_t;

int vn_wallpaper_add(vn_wallpaper_t *wallpaper, const uint8_t rgba[NTC_TEX * NTC_TEX * 4],
                     uint16_t audio_track_id, int audio_enabled, int is_live);
int vn_wallpaper_toggle_audio(vn_wallpaper_t *wallpaper, int enabled);
int vn_wallpaper_lifecycle(vn_wallpaper_t *wallpaper, vn_wallpaper_event_t event);
int vn_wallpaper_decode(const vn_wallpaper_t *wallpaper, uint8_t rgba[NTC_TEX * NTC_TEX * 4]);
int vn_wallpaper_is_frozen(const vn_wallpaper_t *wallpaper);
int vn_wallpaper_audio_is_muted(const vn_wallpaper_t *wallpaper);
size_t vn_wallpaper_vram_reduction_pct(const vn_wallpaper_t *wallpaper,
                                       size_t *raw_bytes_out, size_t *packed_bytes_out);

/* Device-adaptive layout and one normalized input router for Edition 1 & 2. */
typedef enum {
    VN_DEVICE_PHONE = 0,
    VN_DEVICE_TABLET,
    VN_DEVICE_PC_LAPTOP,
    VN_DEVICE_ANDROID_TV_BOX,
    VN_DEVICE_SMART_TV,
    VN_DEVICE_HANDHELD_CONSOLE,
    VN_DEVICE_EMBEDDED_SMART_DISPLAY,
    VN_DEVICE_CLASS_COUNT
} vn_device_class_t;

typedef enum {
    VN_INPUT_TOUCH = 0,
    VN_INPUT_MOUSE,
    VN_INPUT_KEYBOARD,
    VN_INPUT_TV_DPAD,
    VN_INPUT_GAMEPAD
} vn_input_type_t;
#define VN_INPUT_MASK(type) ((uint8_t)(1u << (unsigned)(type)))

enum {
    VN_KEYCODE_ENTER = 13,
    VN_KEYCODE_ESCAPE = 27,
    VN_KEYCODE_BACKSPACE = 8,
    VN_KEYCODE_SPACE = 32,
    VN_KEYCODE_REMOTE_LEFT = 21,
    VN_KEYCODE_REMOTE_RIGHT = 22,
    VN_KEYCODE_REMOTE_UP = 19,
    VN_KEYCODE_REMOTE_DOWN = 20,
    VN_GAMEPAD_BUTTON_A = 0x100,
    VN_GAMEPAD_BUTTON_B = 0x101,
    VN_GAMEPAD_DPAD_LEFT = 0x110,
    VN_GAMEPAD_DPAD_RIGHT = 0x111,
    VN_GAMEPAD_DPAD_UP = 0x112,
    VN_GAMEPAD_DPAD_DOWN = 0x113
};

typedef enum {
    VN_ACTION_MOVE = 0,
    VN_ACTION_DOWN,
    VN_ACTION_UP,
    VN_ACTION_AXIS
} vn_input_action_t;

typedef enum {
    VN_UI_EVENT_NONE = 0,
    VN_UI_EVENT_POINTER,
    VN_UI_EVENT_NAV_LEFT,
    VN_UI_EVENT_NAV_RIGHT,
    VN_UI_EVENT_NAV_UP,
    VN_UI_EVENT_NAV_DOWN,
    VN_UI_EVENT_ACTIVATE,
    VN_UI_EVENT_BACK,
    VN_UI_EVENT_SCROLL
} vn_ui_event_type_t;

typedef struct {
    vn_ui_event_type_t type;
    int16_t x, y;
    int8_t axis_x, axis_y;
    uint8_t consumed;
} vn_ui_event_t;

typedef struct {
    uint16_t grid_columns;
    uint16_t minimum_target_px;
    uint16_t safe_inset_x, safe_inset_y;
    uint8_t prefer_grid;
    uint8_t prefer_dpad_focus;
    uint8_t input_mask;
} vn_device_profile_t;

int vn_device_profile(vn_device_class_t device, uint16_t width, uint16_t height,
                      vn_device_profile_t *profile);
int vn_layout_adapt_tree(ui_tree_t *tree, int root, vn_device_class_t device,
                         float width, float height);
int vn_input_route(vn_device_class_t device, vn_input_type_t input,
                   vn_input_action_t action, uint16_t code, int16_t x, int16_t y,
                   int8_t axis_x, int8_t axis_y, vn_ui_event_t *event);

/* On-demand IPA/phoneme language seeds; each language asset is <40 KB and fetched
 * through the existing Kolmogorov-HDC pager into caller-owned <=4 KB static RAM. */
#define VN_LANGUAGE_COUNT 8u
#define VN_LANGUAGE_SEED_MAX_BYTES (40u * 1024u)
#define VN_LANGUAGE_RESIDENT_RAM_CAP 4096u

typedef enum {
    VN_LANG_VI = 0,
    VN_LANG_EN,
    VN_LANG_JA,
    VN_LANG_KO,
    VN_LANG_ZH,
    VN_LANG_AR,
    VN_LANG_RU,
    VN_LANG_ES
} vn_language_t;

typedef struct {
    vn_language_t language;
    float confidence; /* heuristic score; conformal p-value is separate */
    uint64_t ipa_fingerprint[4];
    uint32_t codepoints;
    uint32_t decisive_script_codepoints;
    float class_scores[VN_LANGUAGE_COUNT];
    float conformal_p_value;
    uint8_t accepted; /* only an unambiguous supported route may auto-translate */
    uint8_t conformal_candidates;
} vn_language_route_t;

/* Rolling class-conditional conformal calibration. Auto-dubbing accepts only a
 * singleton prediction set at alpha=0.10; unobserved classes remain in-set. */
#define VN_LANGUAGE_CALIBRATION_CAP 32u
typedef struct {
    float nonconformity[VN_LANGUAGE_COUNT][VN_LANGUAGE_CALIBRATION_CAP];
    uint8_t counts[VN_LANGUAGE_COUNT];
    uint8_t next[VN_LANGUAGE_COUNT];
} vn_language_calibration_t;

#define VN_TRANSLATION_TEXT_MAX 512u
typedef struct {
    char source[VN_TRANSLATION_TEXT_MAX];
    char target[VN_TRANSLATION_TEXT_MAX];
    vn_language_t source_language;
    vn_language_t target_language;
    float conformal_confidence;
    uint8_t translated;
    uint8_t safe_silence;
} vn_translation_result_t;

enum {
    VN_TRANSLATE_OK = 0,
    VN_TRANSLATE_SAFE_SILENCE = 1,
    VN_TRANSLATE_ERROR = -1,
    VN_TRANSLATE_CAPACITY = -2
};

size_t vn_language_seed_size(vn_language_t language);
/* Installs all compact assets in the pager index; fetch loads only the requested seed into cache. */
int vn_language_seed_install(kpgr_t *pager);
const uint8_t *vn_language_seed_fetch(kpgr_t *pager, vn_language_t language,
                                      uint32_t *length_out);
int vn_language_route(kpgr_t *pager, const char *utf8_text, vn_language_route_t *route);
int vn_language_route_calibrated(kpgr_t *pager, const char *utf8_text,
                                 const vn_language_calibration_t *calibration,
                                 vn_language_route_t *route);
void vn_language_calibration_init(vn_language_calibration_t *calibration);
int vn_language_calibration_add(vn_language_calibration_t *calibration,
                                const float class_scores[VN_LANGUAGE_COUNT],
                                vn_language_t true_language);
int vn_ipa_fingerprint_utf8(const char *utf8_text, uint64_t fingerprint_out[4]);
int vn_language_lock_set(hdcmem_db_t *db, const char *app_or_game_id,
                         vn_language_t source, vn_language_t target, uint32_t *record_id_out);
int vn_language_lock_get(const hdcmem_db_t *db, const char *app_or_game_id,
                         vn_language_t *source_out, vn_language_t *target_out);
int vn_language_lock_clear(hdcmem_db_t *db, const char *app_or_game_id);
int vn_translate_conformal(const char *utf8_text, vn_language_t source, vn_language_t target,
                           vn_translation_result_t *result);
/* Enumerate the bounded offline phrasebook without duplicating its content in platform UIs. */
size_t vn_phrasebook_count(void);
int vn_phrasebook_entry(size_t index, vn_language_t source, vn_language_t target,
                        vn_translation_result_t *result);
int vn_translate_and_dub(kpgr_t *pager, const char *app_or_game_id,
                          hdcmem_db_t *db, size_t persona, vn_media_context_t context,
                          const char *utf8_text, int16_t *pcm_out, size_t pcm_cap,
                          size_t *pcm_samples_out, vn_translation_result_t *translation_out);
int vn_translate_and_dub_calibrated(kpgr_t *pager, const char *app_or_game_id,
                                    hdcmem_db_t *db, size_t persona, vn_media_context_t context,
                                    const vn_language_calibration_t *calibration,
                                    const char *utf8_text, int16_t *pcm_out, size_t pcm_cap,
                                    size_t *pcm_samples_out,
                                    vn_translation_result_t *translation_out);

#endif
