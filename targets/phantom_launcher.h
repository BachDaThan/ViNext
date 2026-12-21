#ifndef VINEXT_PHANTOM_LAUNCHER_H
#define VINEXT_PHANTOM_LAUNCHER_H

#include "../core/mem_defrag.h"
#include "../ai_train/hdc_memory.h"
#include "../ai_train/kolmogorov_pager.h"
#include "../graphics_physics/gp.h"
#include "audio_codec.h"
#include "phantom_edition.h"
#include "tts_formant.h"
#include <stddef.h>
#include <stdint.h>

/*
 * ViNext v6.0 Omega — Non-Invasive Phantom App/Game Launcher & Tri-Task Outdoor Co-Processor
 *
 * STRICT SAFETY / ANTI-CHEAT INVARIANT:
 *   This module NEVER reads, writes, attaches to, injects into, or patches any
 *   external app/game process code or memory (zero ptrace, zero LD_PRELOAD, zero
 *   /proc/<pid>/mem). All 5 modules operate exclusively on ViNext's own captured
 *   frame/audio buffers, telemetry sensors, network request batches, and static
 *   RAM partitions — launching external apps via standard OS intents/exec APIs.
 *
 * Modules:
 *  (a) Optical Temporal Frame-Booster & 2x Super-Resolution
 *  (b) Predictive PID Thermal, Battery & Flash-Wear Governor (10 kHz step)
 *  (c) Universal Media & Comm Optimizer (BitNet 1.58-bit voice denoiser,
 *      low-res 2x video super-res, VI 6-tone prosody modulator)
 *  (d) Tri-Task Outdoor Endurance & Audio-Nav Multiplexer:
 *      - Modem packet coalescer + XOR delta map tiles + audio pre-buffer
 *      - 2D IMU/GPS dead-reckoning sensor fusion (cuts GPS wakeups)
 *      - 1 ms (16-sample @ 16 kHz) attack BitNet audio ducker
 *      - 3-tier static RAM partition backed by HERACLES/HFCL checkpoint
 *  (e) Hybrid Swarm Display Offload helper (delta-tile compress for ProofGrid)
 */

/* Edition 1 and Edition 2 expose the same explicit ABI/feature manifest. */
vn_phantom_edition_contract_t vn_phantom_launcher_contract(void);

/* (a) Optical Temporal Frame-Booster & Super-Resolution */
typedef struct {
    int   bx, by;      /* block top-left */
    int8_t dx, dy;     /* estimated motion vector in [-range, +range] */
    uint32_t sad;      /* sum of absolute differences */
} ph_mv_t;

void ph_estimate_motion(const uint8_t *prev, const uint8_t *cur, int w, int h,
                        int block_sz, int search_range, ph_mv_t *mvs_out, int *num_mvs_out);
void ph_interpolate_midframe(const uint8_t *prev, const uint8_t *cur, int w, int h,
                             int block_sz, const ph_mv_t *mvs, uint8_t *mid_out);
void ph_superres_2x(const uint8_t *low, int w, int h, uint8_t *hi_out);

/* 10 kHz battery-temperature PID for image-sharpening power regulation. */
typedef struct {
    double kp, ki, kd;
    double target_temp_c;
    double dt_sec;
    double integral;
    double previous_temp_c;
    float sharpen_scale;
    uint64_t steps;
    uint8_t initialized;
} ph_sharpen_pid_t;
void ph_sharpen_pid_init(ph_sharpen_pid_t *pid);
float ph_sharpen_pid_step(ph_sharpen_pid_t *pid, double battery_temp_c, double battery_pct);

/* (b) Predictive PID Thermal, Battery & Flash-Wear Governor */
#define PH_WC_SLOTS 32
typedef struct {
    double kp, ki, kd;
    double target_temp_c;
    double integral;
    double prev_temp;
    int    initialized;
    double dt_sec;         /* 0.0001 = 10 kHz */
    float  freq_scale;     /* recommended CPU/GPU clock multiplier in [0.35, 1.0] */
    float  fps_cap;        /* recommended target FPS in [24, 60] */
    int    throttled;
    ph_sharpen_pid_t battery_pid;
    float  sharpen_scale;
    /* Zero-allocation dirty-page Flash write coalescer */
    uint32_t dirty_pages[PH_WC_SLOTS];
    uint8_t  dirty_data[PH_WC_SLOTS][64];
    int      dirty_count;
    uint32_t raw_writes_in;
    uint32_t coalesced_flushes;
    uint64_t flash_bytes_saved;
} ph_thermal_gov_t;

void ph_gov_init(ph_thermal_gov_t *g, double target_temp_c);
void ph_gov_step(ph_thermal_gov_t *g, double temp_c, double ambient_c,
                 double sun_lux, double battery_pct);
void ph_gov_step_battery(ph_thermal_gov_t *g, double device_temp_c, double battery_temp_c,
                         double ambient_c, double sun_lux, double battery_pct);
int  ph_gov_stage_write(ph_thermal_gov_t *g, uint32_t page_id, const uint8_t data[64]);
int  ph_gov_flush_writes(ph_thermal_gov_t *g);

/* (c) Universal Media & Comm Optimizer */
/* Multiplication-free ternary 1.58-bit adaptive voice denoiser on 16 kHz PCM */
void ph_voice_denoise_bitnet(const int16_t *in, int16_t *out, size_t n,
                             float noise_floor, float *snr_gain_db_out);
/* VI 6-tone prosody pitch/rate modulation table for offline audiobook TTS */
typedef struct {
    float f0_mul;
    float speed_mul;
    float energy_mul;
} ph_vi_prosody_t;
void ph_vi_tone_prosody(int tone_id /* 0..5 */, int is_question, ph_vi_prosody_t *out);

/* (d) Tri-Task Outdoor Endurance & Audio-Nav Multiplexer */
#define PH_NET_BATCH_MAX 32
typedef struct {
    uint32_t arrival_ms;
    uint16_t bytes;
    uint8_t  stream; /* 0=driver_order, 1=map_tile, 2=music_chunk */
    uint8_t  urgent;
} ph_net_pkt_t;

typedef struct {
    uint32_t window_ms;
    uint32_t packets_in;
    uint32_t radio_wakes_unbatched;
    uint32_t radio_wakes_batched;
    uint64_t bytes_in;
    uint64_t bytes_sent;
    ph_net_pkt_t queue[PH_NET_BATCH_MAX];
    int      q_len;
    uint32_t last_flush_ms;
} ph_modem_coalescer_t;

void   ph_modem_init(ph_modem_coalescer_t *m, uint32_t window_ms);
void   ph_modem_enqueue(ph_modem_coalescer_t *m, const ph_net_pkt_t *pkt);
void   ph_modem_flush(ph_modem_coalescer_t *m, uint32_t now_ms);
double ph_modem_wake_reduction_pct(const ph_modem_coalescer_t *m);

/* 2D IMU/GPS Dead-Reckoning Sensor Fusion (constant-velocity Kalman-style) */
typedef struct {
    double x, y;       /* meters */
    double vx, vy;     /* m/s */
    double p_pos;      /* position variance */
    double p_vel;      /* velocity variance */
    uint32_t imu_steps;
    uint32_t gps_fixes;
} ph_dead_reckon_t;

void ph_dr_init(ph_dead_reckon_t *dr, double x0, double y0);
void ph_dr_predict_imu(ph_dead_reckon_t *dr, double ax, double ay, double dt_sec);
void ph_dr_update_gps(ph_dead_reckon_t *dr, double gx, double gy, double meas_var);

/* 1 ms (16-sample @ 16 kHz) attack BitNet Audio Ducker (nav/order chime ducks music) */
typedef struct {
    float env;           /* smoothed alert envelope */
    float gain;          /* current music gain in [duck_floor, 1.0] */
    float duck_floor;    /* e.g. 0.20 (-14 dB) */
    float threshold;     /* normalized alert trigger in (0, 1) */
    float attack_coeff;  /* ~1 - exp(-1/16) for 1 ms @ 16 kHz */
    float release_coeff; /* ~1 - exp(-1/1600) for 100 ms release */
} ph_audio_ducker_t;

void ph_ducker_init(ph_audio_ducker_t *d, float duck_floor, float threshold);
void ph_ducker_mix(ph_audio_ducker_t *d, const int16_t *music, const int16_t *alert,
                   int16_t *out, size_t n, int *duck_samples_out);

/* 3-Tier Static RAM Partitioning (Critical Nav / Active Driver / Background Music) */
typedef struct {
    vn_compact_arena_t tiers[3]; /* 0=critical_nav, 1=active_driver, 2=bg_music */
    uint32_t           tier_caps[3];
    uint32_t           bg_oom_contained;
    uint32_t           checkpoints_saved;
} ph_tri_ram_t;

int ph_triram_init(ph_tri_ram_t *tr, uint8_t *pool0, uint32_t cap0,
                   uint8_t *pool1, uint32_t cap1, uint8_t *pool2, uint32_t cap2);
int ph_triram_checkpoint(ph_tri_ram_t *tr, vn_causal_log_t *log,
                         const void *nav_state, uint16_t len);

/* (e) Swarm Display Offload XOR delta tile encoder/decoder */
size_t ph_delta_tile_encode(const uint8_t *prev_tile, const uint8_t *cur_tile, size_t tile_len,
                            uint8_t *out, size_t out_cap);
size_t ph_delta_tile_decode(const uint8_t *prev_tile, const uint8_t *comp_delta, size_t comp_len,
                            uint8_t *cur_out, size_t tile_len);

/* Four isolated speech channels: expressive narrator, character-locked internal
 * thought (light reverb), original off-screen speaker (HDC identity, PCM pass-through),
 * and a separate notification voice. */
#define PH_VOICE_REVERB_CAP 2048u
#define PH_VAD_SILENCE_FRAMES_DEFAULT 30u
#define PH_AUDIO_HISTORY_RATE 16000u
#define PH_AUDIO_HISTORY_SECONDS 60u
#define PH_AUDIO_HISTORY_CAP (PH_AUDIO_HISTORY_RATE * PH_AUDIO_HISTORY_SECONDS)
#define PH_SCRUB_DEBOUNCE_MS_DEFAULT 120u

typedef struct {
    tts_voice_role_t role;
    float gain;
    float reverb_mix;
    uint32_t reverb_cursor;
    int16_t reverb_line[PH_VOICE_REVERB_CAP];
    uint64_t samples_processed;
} ph_voice_channel_t;

typedef struct {
    ph_voice_channel_t channels[4]; /* enum index order: narrator, thought, off-screen, system */
    float fader[4];
    float master_gain;
    uint64_t mixed_samples;
} ph_voice_mixer_t;

int ph_voice_mixer_init(ph_voice_mixer_t *mixer);
int ph_voice_mixer_set_gain(ph_voice_mixer_t *mixer, tts_voice_role_t role, float gain);
size_t ph_voice_mixer_mix(ph_voice_mixer_t *mixer, const int16_t *const channel_inputs[4],
                          size_t samples, int16_t *output, size_t output_capacity);
int ph_voice_channel_init(ph_voice_channel_t *channel, tts_voice_role_t role);
size_t ph_voice_channel_process(ph_voice_channel_t *channel, const int16_t *input,
                                int16_t *output, size_t samples);
size_t ph_voice_channel_synthesize(ph_voice_channel_t *channel,
                                   const tts_cfg_t *character_cfg,
                                   const char *utf8_text, tts_pcm_cb on_pcm, void *ctx);
/* No voice conversion occurs: on a confident fingerprint match, exact input PCM
 * is copied so the original speaker remains intact; unknown voices fail closed. */
int ph_voice_route_offscreen(const hdcmem_db_t *db, const int16_t *original_pcm,
                             size_t samples, uint32_t sample_rate,
                             int16_t *pcm_out, size_t pcm_cap,
                             char *speaker_id_out, size_t speaker_id_cap,
                             float *similarity_out);

/* VAD returns 1 when deep-sleep is requested, 0 while awake, and -1 on bad input.
 * The platform callback performs the actual hardware sleep transition. */
typedef void (*ph_deep_sleep_cb)(void *ctx);
typedef struct {
    uint32_t silence_frames;
    uint32_t wake_hangover_frames;
    uint32_t frames_below_threshold;
    uint32_t frames_above_wake_threshold;
    uint32_t sleep_transitions;
    uint32_t wake_transitions;
    uint32_t rms_threshold;
    uint8_t sleeping;
} ph_audio_vad_t;
void ph_audio_vad_init(ph_audio_vad_t *vad, uint32_t rms_threshold,
                       uint32_t silence_frames, uint32_t wake_hangover_frames);
int ph_audio_vad_process(ph_audio_vad_t *vad, const int16_t *pcm, size_t samples,
                         ph_deep_sleep_cb enter_sleep, ph_deep_sleep_cb leave_sleep,
                         void *ctx);

/* Battery PID scale is applied to image sharpening without changing geometry. */
void ph_superres_2x_governed(const uint8_t *low, int width, int height, uint8_t *high,
                             float sharpen_scale);

/* Caller-owned fixed 60-second mono PCM history. Position is an absolute sample
 * index; evicted samples return 0 instead of silently replaying a wrong segment. */
typedef struct {
    uint32_t sample_rate;
    uint32_t capacity;
    uint32_t write_index;
    uint64_t samples_written;
    uint32_t valid_samples;
    int16_t *samples; /* caller supplies static storage, normally PH_AUDIO_HISTORY_CAP */
} ph_audio_history_t;
int ph_audio_history_init(ph_audio_history_t *history, uint32_t sample_rate,
                          int16_t *storage, size_t storage_samples);
size_t ph_audio_history_append(ph_audio_history_t *history, const int16_t *pcm, size_t samples);
size_t ph_audio_history_read(const ph_audio_history_t *history, uint64_t start_sample,
                             int16_t *pcm_out, size_t capacity);

/* Debounced scrub cancels/flushes old dubbed audio immediately, then reports a
 * stable seek once the user has been idle for debounce_ms. */
typedef void (*ph_stop_dubbed_audio_cb)(void *ctx, uint32_t new_epoch);
typedef struct {
    uint32_t debounce_ms;
    uint32_t last_event_ms;
    uint64_t pending_position_ms;
    uint8_t active;
} ph_scrub_controller_t;
void ph_scrub_init(ph_scrub_controller_t *scrub, uint32_t debounce_ms);
int ph_scrub_update(ph_scrub_controller_t *scrub, audio_rt_ring_t *ring,
                    uint32_t now_ms, uint64_t position_ms, int is_scrubbing,
                    ph_stop_dubbed_audio_cb stop_stale_audio, void *ctx);

/* Persist/restore app/video session context in FlashDB and invalidate pager cache
 * on transitions. Profiles are bounded to HDCMEM_SESSION_PROFILE_MAX_BYTES. */
int ph_session_activate(kpgr_t *pager, hdcmem_db_t *db, const char *session_id,
                        const void *outgoing_profile, uint16_t outgoing_len,
                        void *restored_profile, uint16_t restored_cap,
                        uint16_t *restored_len_out, int *context_reset_out);

/* Project a character's 3D scene position into screen space, then synthesize
 * interaural delay/level differences into a binaural stereo buffer. */
size_t ph_voice_spatialize_world(audio_spatializer_t *spatializer,
                                 const int16_t *mono, size_t frames,
                                 vec3_t character_world, vec3_t camera_world,
                                 float vertical_fov_degrees, int viewport_width,
                                 int viewport_height, int16_t *stereo_out,
                                 size_t stereo_capacity);

/* ---------------------------------------------------------------------------
 * v9.0 OMNI-BRIDGE — clipboard / notification triage for the Phantom Launcher.
 * Classifies clipboard or system-notification text and decodes NUM-3 wires
 * (core/omni_num.c) and SOMA-PULSE wires (core/soma_interoception.c) locally,
 * with zero network and zero LLM tokens.
 * ------------------------------------------------------------------------ */
typedef enum {
    PH_CLIP_EMPTY   = 0,   /* blank / whitespace only */
    PH_CLIP_NUM3    = 1,   /* valid NUM-3 wire (Verhoeff verified) */
    PH_CLIP_SOMA    = 2,   /* valid SOMA-PULSE wire (mod-10 verified) */
    PH_CLIP_URL     = 3,   /* http(s)://... */
    PH_CLIP_TEXT    = 4    /* anything else: pass through untouched */
} ph_clip_kind_t;

typedef struct {
    ph_clip_kind_t kind;
    /* NUM-3 fields (kind == PH_CLIP_NUM3) */
    int domain, concept, structure, param;
    uint64_t tokens_est;   /* wire token estimate for the decoded payload */
    int tier;              /* hyper_router tier that would serve this wire */
    /* SOMA-PULSE fields (kind == PH_CLIP_SOMA) */
    int soph, temp_centi, energy_permille, heart_bpm,
        pressure_mmhg, frag_permille, battery_permille;
} ph_clip_info_t;

/* Cheap first-pass classification (no decode). Never fails: unknown -> TEXT. */
ph_clip_kind_t ph_clipboard_classify(const char *text);

/* Full decode of clipboard or notification text. Returns 0 when a NUM-3 or
 * SOMA-PULSE wire was decoded into *out, -1 otherwise (out->kind still set).
 * Both channels share one codec; ph_notification_decode exists so the
 * notification path stays explicitly auditable. */
int ph_clipboard_decode(const char *text, ph_clip_info_t *out);
int ph_notification_decode(const char *text, ph_clip_info_t *out);

#endif
