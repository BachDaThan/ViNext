/*
 * Minimal native Windows ViNext Launcher surface used by the release pipeline.
 * Keeps the offline narrator available even when POSIX networking backends are
 * not present; the shared Phantom/voice sources are distributed beside it.
 */
#include "tts_formant.h"
#include "audio_codec.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void put_u16le(unsigned char *p, unsigned value) {
    p[0] = (unsigned char)value;
    p[1] = (unsigned char)(value >> 8);
}

static void put_u32le(unsigned char *p, unsigned long value) {
    p[0] = (unsigned char)value;
    p[1] = (unsigned char)(value >> 8);
    p[2] = (unsigned char)(value >> 16);
    p[3] = (unsigned char)(value >> 24);
}

int audio_write_wav(const char *path, const int16_t *pcm, size_t frames,
                    uint32_t sample_rate, uint16_t channels) {
    if (!path || (!pcm && frames != 0u) || sample_rate == 0u || channels == 0u ||
        frames > 0x7fffffffu / ((size_t)channels * 2u)) return -1;
    uint32_t data_bytes = (uint32_t)(frames * (size_t)channels * 2u);
    unsigned char header[44];
    memcpy(header, "RIFF", 4);
    put_u32le(header + 4, 36u + data_bytes);
    memcpy(header + 8, "WAVEfmt ", 8);
    put_u32le(header + 16, 16u);
    put_u16le(header + 20, 1u);
    put_u16le(header + 22, channels);
    put_u32le(header + 24, sample_rate);
    put_u32le(header + 28, (unsigned long)sample_rate * channels * 2u);
    put_u16le(header + 32, (unsigned)channels * 2u);
    put_u16le(header + 34, 16u);
    memcpy(header + 36, "data", 4);
    put_u32le(header + 40, data_bytes);
    FILE *file = fopen(path, "wb");
    if (!file) return -1;
    int ok = fwrite(header, 1, sizeof(header), file) == sizeof(header);
    if (ok && data_bytes > 0u) ok = fwrite(pcm, 1, data_bytes, file) == data_bytes;
    if (fclose(file) != 0) ok = 0;
    return ok ? 0 : -1;
}

static void usage(void) {
    fprintf(stderr, "ViNext Phantom Launcher 8.0.0\n"
                    "Usage: vinext.exe status\n"
                    "       vinext.exe tts --text <UTF-8> --out <file.wav> [--f0 138] [--speed 1.0]\n");
}

int main(int argc, char **argv) {
    if (argc < 2) {
        usage();
        return 2;
    }
    if (strcmp(argv[1], "status") == 0) {
        puts("{\"product\":\"ViNext Phantom Launcher\",\"version\":\"8.0.0\",\"edition\":\"2-launcher\",\"os\":\"windows\",\"tts\":\"offline-formant\"}");
        return 0;
    }
    if (strcmp(argv[1], "tts") == 0) {
        const char *text = NULL;
        const char *path = NULL;
        tts_cfg_t cfg;
        tts_default_cfg(&cfg);
        for (int i = 2; i < argc; i++) {
            if (strcmp(argv[i], "--text") == 0 && i + 1 < argc) text = argv[++i];
            else if (strcmp(argv[i], "--out") == 0 && i + 1 < argc) path = argv[++i];
            else if (strcmp(argv[i], "--f0") == 0 && i + 1 < argc) cfg.base_f0_hz = strtof(argv[++i], NULL);
            else if (strcmp(argv[i], "--speed") == 0 && i + 1 < argc) cfg.speed = strtof(argv[++i], NULL);
        }
        if (!text || !path) {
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
