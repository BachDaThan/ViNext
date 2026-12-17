#ifndef VINEXT_TTS_FORMANT_H
#define VINEXT_TTS_FORMANT_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint32_t sample_rate; /* default 16000 Hz */
    float    base_f0_hz;  /* default 135 Hz (male) / 210 Hz (female) */
    float    speed;       /* 1.0 = normal, 1.3 = faster */
    float    volume;      /* 0.0..1.0, default 0.8 */
} tts_cfg_t;

typedef int (*tts_pcm_cb)(const int16_t *samples, size_t count, void *ctx);

void   tts_default_cfg(tts_cfg_t *cfg);
size_t tts_synthesize_stream(const char *utf8_text, const tts_cfg_t *cfg, tts_pcm_cb on_pcm, void *ctx);
int    tts_synthesize_buf(const char *utf8_text, const tts_cfg_t *cfg, int16_t **pcm_out, size_t *samples_out);
int    tts_write_wav(const char *wav_path, const char *utf8_text, const tts_cfg_t *cfg);

#endif
