#ifndef VINEXT_R1_AUDIO_H
#define VINEXT_R1_AUDIO_H

#include <stddef.h>
#include <stdint.h>
#include "../../audio_codec.h"

typedef struct {
    char device[64];     /* e.g. "default" or "hw:0,0" */
    char dump_wav[256];  /* optional WAV output file (headless / testing) */
    int  alsa_ready;
    audio_rt_pipeline_t realtime_pipeline; /* caller-owned limiter state, one audio owner */
} r1_audio_t;

void r1_audio_init(r1_audio_t *a, const char *alsa_dev, const char *dump_wav);
int  r1_audio_play_pcm16(r1_audio_t *a, const int16_t *pcm, size_t samples, uint32_t sr);
/* Fixed-block 16 kHz live path; block processing uses no application heap and
 * keeps limiter state in r1_audio_t. ALSA may perform its own platform allocations.
 * WAV dump mode is refused because file I/O is not a real-time output path. */
int  r1_audio_play_pcm16_realtime(r1_audio_t *a, const int16_t *pcm,
                                  size_t samples, uint32_t sr);
int  r1_audio_speak(r1_audio_t *a, const char *utf8_text, float f0, float speed, size_t *samples_out);
int  r1_audio_play_url(r1_audio_t *a, const char *url, const char *ca_file, int insecure);

#endif
