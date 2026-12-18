/*
 * Minimal native Windows ViNext Launcher surface used by the release pipeline.
 * Keeps the offline narrator available even when POSIX networking backends are
 * not present; the shared Phantom/voice sources are distributed beside it.
 */
#include "tts_formant.h"
#include "audio_codec.h"
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <wchar.h>
#endif

static void put_u16le(unsigned char *p, uint16_t value) {
    p[0] = (unsigned char)value;
    p[1] = (unsigned char)(value >> 8);
}

static void put_u32le(unsigned char *p, uint32_t value) {
    p[0] = (unsigned char)value;
    p[1] = (unsigned char)(value >> 8);
    p[2] = (unsigned char)(value >> 16);
    p[3] = (unsigned char)(value >> 24);
}

static FILE *open_wav_path_utf8(const char *path) {
    if (!path || path[0] == '\0') return NULL;
#ifdef _WIN32
    int wide_count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, NULL, 0);
    if (wide_count <= 0 || wide_count > 32767) return NULL;
    wchar_t *wide_path = (wchar_t *)malloc((size_t)wide_count * sizeof(*wide_path));
    if (!wide_path) return NULL;
    FILE *file = NULL;
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1,
                            wide_path, wide_count) == wide_count) {
        file = _wfopen(wide_path, L"wb");
    }
    free(wide_path);
    return file;
#else
    return fopen(path, "wb");
#endif
}

int audio_write_wav(const char *path, const int16_t *pcm, size_t frames,
                    uint32_t sample_rate, uint16_t channels) {
    if (!path || (!pcm && frames != 0u) || sample_rate == 0u || channels == 0u ||
        channels > UINT16_MAX / 2u) return -1;

    uint32_t block_align = (uint32_t)channels * 2u;
    if (sample_rate > UINT32_MAX / block_align ||
        (uint64_t)frames > ((uint64_t)UINT32_MAX - 36u) / block_align) return -1;

    uint32_t data_bytes = (uint32_t)((uint64_t)frames * block_align);
    uint32_t byte_rate = sample_rate * block_align;
    unsigned char header[44];
    memcpy(header, "RIFF", 4);
    put_u32le(header + 4, 36u + data_bytes);
    memcpy(header + 8, "WAVEfmt ", 8);
    put_u32le(header + 16, 16u);
    put_u16le(header + 20, 1u);
    put_u16le(header + 22, channels);
    put_u32le(header + 24, sample_rate);
    put_u32le(header + 28, byte_rate);
    put_u16le(header + 32, (uint16_t)block_align);
    put_u16le(header + 34, 16u);
    memcpy(header + 36, "data", 4);
    put_u32le(header + 40, data_bytes);

    FILE *file = open_wav_path_utf8(path);
    if (!file) return -1;
    int ok = fwrite(header, 1, sizeof(header), file) == sizeof(header);
    if (ok && data_bytes > 0u) ok = fwrite(pcm, 1, data_bytes, file) == data_bytes;
    if (fclose(file) != 0) ok = 0;
    return ok ? 0 : -1;
}

static void usage(void) {
    fprintf(stderr, "ViNext Phantom Launcher 8.0.0\n"
                    "Usage: vinext.exe status\n"
                    "       vinext.exe tts --text <UTF-8> --out <UTF-8-path.wav> [--f0 138] [--speed 1.0]\n");
}

static int parse_float_arg(const char *text, float minimum, float maximum, float *out) {
    if (!text || !out) return -1;
    errno = 0;
    char *end = NULL;
    float value = strtof(text, &end);
    if (end == text || *end != '\0' || errno == ERANGE || !isfinite(value) ||
        value < minimum || value > maximum) return -1;
    *out = value;
    return 0;
}

static int run_cli(int argc, char **argv) {
    if (argc < 2) {
        usage();
        return 2;
    }
    if (strcmp(argv[1], "status") == 0 && argc == 2) {
        puts("{\"product\":\"ViNext Phantom Launcher\",\"version\":\"8.0.0\",\"edition\":\"2-launcher\",\"os\":\"windows\",\"tts\":\"offline-formant\"}");
        return 0;
    }
    if (strcmp(argv[1], "tts") == 0) {
        const char *text = NULL;
        const char *path = NULL;
        int saw_f0 = 0;
        int saw_speed = 0;
        tts_cfg_t cfg;
        tts_default_cfg(&cfg);
        for (int i = 2; i < argc; i++) {
            if (strcmp(argv[i], "--text") == 0 && i + 1 < argc && !text) {
                text = argv[++i];
            } else if (strcmp(argv[i], "--out") == 0 && i + 1 < argc && !path) {
                path = argv[++i];
            } else if (strcmp(argv[i], "--f0") == 0 && i + 1 < argc && !saw_f0) {
                if (parse_float_arg(argv[++i], 60.0f, 500.0f, &cfg.base_f0_hz) != 0) {
                    fprintf(stderr, "Invalid --f0 value; expected 60..500 Hz.\n");
                    return 2;
                }
                saw_f0 = 1;
            } else if (strcmp(argv[i], "--speed") == 0 && i + 1 < argc && !saw_speed) {
                if (parse_float_arg(argv[++i], 0.4f, 3.0f, &cfg.speed) != 0) {
                    fprintf(stderr, "Invalid --speed value; expected 0.4..3.0.\n");
                    return 2;
                }
                saw_speed = 1;
            } else {
                usage();
                return 2;
            }
        }
        if (!text || !path || strlen(text) > 4096u) {
            usage();
            return 2;
        }
        if (tts_write_wav(path, text, &cfg) != 0) {
            fprintf(stderr, "TTS output failed\n");
            return 1;
        }
        printf("[tts] wrote %s\n", path);
        return 0;
    }
    usage();
    return 2;
}

#ifdef _WIN32
static char *windows_arg_to_utf8(const wchar_t *value) {
    int byte_count = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value, -1,
                                         NULL, 0, NULL, NULL);
    if (byte_count <= 0) return NULL;
    char *utf8 = (char *)malloc((size_t)byte_count);
    if (!utf8) return NULL;
    if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value, -1,
                            utf8, byte_count, NULL, NULL) != byte_count) {
        free(utf8);
        return NULL;
    }
    return utf8;
}

int wmain(int argc, wchar_t **wide_argv) {
    char **utf8_argv = (char **)calloc((size_t)argc + 1u, sizeof(*utf8_argv));
    if (!utf8_argv) {
        fprintf(stderr, "Could not allocate UTF-8 argument vector.\n");
        return 1;
    }
    for (int i = 0; i < argc; i++) {
        utf8_argv[i] = windows_arg_to_utf8(wide_argv[i]);
        if (!utf8_argv[i]) {
            fprintf(stderr, "Command line contains invalid UTF-16.\n");
            for (int j = 0; j < i; j++) free(utf8_argv[j]);
            free(utf8_argv);
            return 2;
        }
    }
    int result = run_cli(argc, utf8_argv);
    for (int i = 0; i < argc; i++) free(utf8_argv[i]);
    free(utf8_argv);
    return result;
}
#else
int main(int argc, char **argv) {
    return run_cli(argc, argv);
}
#endif
