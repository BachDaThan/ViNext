#ifndef VINEXT_AUDIO_CODEC_H
#define VINEXT_AUDIO_CODEC_H

#include <stddef.h>
#include <stdint.h>

typedef enum {
    AUDIO_FMT_UNKNOWN = 0,
    AUDIO_FMT_WAV_PCM = 1,
    AUDIO_FMT_WAV_ADPCM = 2,
    AUDIO_FMT_WAV_ULAW = 3,
    AUDIO_FMT_WAV_ALAW = 4,
    AUDIO_FMT_WAV_FLOAT = 5,
    AUDIO_FMT_AU = 6,
    AUDIO_FMT_MP3 = 7,
    AUDIO_FMT_OGG = 8,
    AUDIO_FMT_FLAC = 9
} audio_fmt_t;

typedef struct {
    audio_fmt_t fmt;
    uint32_t    sample_rate;
    uint16_t    channels;
    uint16_t    bits_per_sample;
    uint16_t    block_align;
    uint32_t    bitrate_kbps;
    size_t      data_offset;
    size_t      data_size;
} audio_info_t;

/* Format detection & header parsing */
audio_fmt_t audio_probe_magic(const uint8_t *buf, size_t len);
int         audio_parse_wav(const uint8_t *buf, size_t len, audio_info_t *info);
int         audio_parse_au(const uint8_t *buf, size_t len, audio_info_t *info);
int         audio_parse_mp3_header(const uint8_t *buf, size_t len, audio_info_t *info, size_t *frame_bytes);

/* G.711 A-law (pairs with ulaw_encode/ulaw_decode in targets.h) */
uint8_t alaw_encode(int16_t pcm);
int16_t alaw_decode(uint8_t a);

/* IMA ADPCM (DVI4, 4:1 compression) */
typedef struct {
    int32_t predictor;
    int32_t index;
} ima_adpcm_t;

void   ima_adpcm_init(ima_adpcm_t *st, int16_t predictor, int index);
size_t ima_adpcm_encode(ima_adpcm_t *st, const int16_t *pcm, size_t n_samples, uint8_t *out, size_t cap);
size_t ima_adpcm_decode(ima_adpcm_t *st, const uint8_t *in, size_t n_bytes, int16_t *pcm, size_t cap_samples);

/* Unified native decoder -> interleaved or mono PCM16 (returns frames decoded, or -1) */
int    audio_decode_buffer(const uint8_t *in, size_t in_len, audio_info_t *info,
                           int16_t **pcm_out, size_t *frames_out);
int    audio_write_wav(const char *path, const int16_t *pcm, size_t frames, uint32_t sample_rate, uint16_t channels);

/* Stereo-to-mono downmix + linear resampler (e.g. 44100/48000 -> 16000 Hz) */
size_t audio_resample_mono(const int16_t *in, size_t in_frames, uint16_t in_ch,
                           uint32_t in_sr, int16_t *out, size_t out_cap, uint32_t out_sr);

/* Stream URL extraction (HLS .m3u8 master/media, M3U, PLS) */
#define AUDIO_MAX_STREAMS 32
typedef struct {
    char     url[512];
    uint32_t bandwidth;
    float    duration;
    int      is_variant;
} audio_stream_entry_t;

int audio_extract_m3u8(const char *text, const char *base_url,
                       audio_stream_entry_t *entries, int max_entries);
int audio_extract_pls(const char *text, audio_stream_entry_t *entries, int max_entries);

/* ICY Shoutcast inline metadata stripper (e.g. icy-metaint=16000) */
typedef int (*icy_audio_cb)(const uint8_t *audio, size_t len, void *ctx);
typedef void (*icy_meta_cb)(const char *stream_title, void *ctx);

typedef struct {
    int          metaint;
    int          until_meta;
    int          meta_rem;
    int          meta_len;
    char         meta_buf[4096];
    icy_audio_cb on_audio;
    icy_meta_cb  on_meta;
    void        *ctx;
} icy_demux_t;

void icy_demux_init(icy_demux_t *d, int metaint, icy_audio_cb on_audio, icy_meta_cb on_meta, void *ctx);
int  icy_demux_feed(icy_demux_t *d, const uint8_t *data, size_t len);

#ifndef ESP_PLATFORM
/* Optional external ffmpeg fallback (fork/execv, no shell) for MP3/AAC/Opus on Linux */
int audio_decode_with_ffmpeg(const char *input_path_or_url, uint32_t target_sr,
                             int16_t **pcm_out, size_t *samples_out, size_t max_samples);
#endif

#endif
