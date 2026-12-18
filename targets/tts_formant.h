#ifndef VINEXT_TTS_FORMANT_H
#define VINEXT_TTS_FORMANT_H

#include <stddef.h>
#include <stdint.h>

typedef enum {
    TTS_ROLE_NARRATOR = 0,
    TTS_ROLE_INTERNAL_THOUGHT = 1,
    TTS_ROLE_OFFSCREEN_DIALOGUE = 2,
    TTS_ROLE_SYSTEM_NOTIFICATION = 3
} tts_voice_role_t;

typedef struct {
    uint32_t sample_rate; /* default 16000 Hz */
    float    base_f0_hz;  /* default 138 Hz */
    float    speed;       /* 1.0 = normal, 1.3 = faster */
    float    volume;      /* 0.0..1.0, default 0.8 */
    float    formant_scale; /* persona timbre, clamped to [0.90, 1.10] */
    float    breathiness;   /* aspiration mix [0, 0.15] */
    float    emotion_contour; /* signed expressive pitch/energy contour [-1, 1] */
    uint16_t pause_comma_ms;
    uint16_t pause_sentence_ms;
    uint16_t breath_pause_ms;
    tts_voice_role_t role; /* explicit channel identity; off-screen is never re-synthesized */
} tts_cfg_t;

typedef int (*tts_pcm_cb)(const int16_t *samples, size_t count, void *ctx);

void   tts_default_cfg(tts_cfg_t *cfg);
/* Apply a channel style. Internal thoughts copy the character config before
 * gentle gain/pacing changes; off-screen audio is routed unchanged elsewhere. */
int    tts_cfg_set_role(tts_cfg_t *cfg, tts_voice_role_t role,
                        const tts_cfg_t *character_cfg);
size_t tts_synthesize_stream(const char *utf8_text, const tts_cfg_t *cfg, tts_pcm_cb on_pcm, void *ctx);
int    tts_synthesize_buf(const char *utf8_text, const tts_cfg_t *cfg, int16_t **pcm_out, size_t *samples_out);
int    tts_write_wav(const char *wav_path, const char *utf8_text, const tts_cfg_t *cfg);

#endif
