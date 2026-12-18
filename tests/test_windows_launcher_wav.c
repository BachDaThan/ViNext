#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int audio_write_wav(const char *path, const int16_t *pcm, size_t frames,
                    uint32_t sample_rate, uint16_t channels);

static uint16_t read_u16le(const unsigned char *p) {
    return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t read_u32le(const unsigned char *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void assert_no_file(const char *path) {
    FILE *file = fopen(path, "rb");
    assert(file == NULL);
}

int main(void) {
    const char *path = "build/test_windows_launcher.wav";
    (void)remove(path);
    int16_t pcm[] = { 0x1234, -2, 7, -300 };

    assert(audio_write_wav(NULL, pcm, 2, 48000, 2) == -1);
    assert(audio_write_wav(path, NULL, 1, 48000, 1) == -1);
    assert(audio_write_wav(path, pcm, 0, 0, 1) == -1);
    assert(audio_write_wav(path, pcm, 0, 48000, 0) == -1);
    assert(audio_write_wav(path, pcm, 0, 48000, UINT16_MAX) == -1);
    assert(audio_write_wav(path, pcm, 0, UINT32_MAX, 2) == -1);
    assert(audio_write_wav(path, pcm, SIZE_MAX, 48000, 2) == -1);
    assert_no_file(path);

    assert(audio_write_wav(path, pcm, 2, 48000, 2) == 0);
    FILE *file = fopen(path, "rb");
    assert(file != NULL);
    unsigned char wav[52];
    assert(fread(wav, 1, sizeof(wav), file) == sizeof(wav));
    assert(fgetc(file) == EOF);
    assert(fclose(file) == 0);
    assert(memcmp(wav, "RIFF", 4) == 0);
    assert(read_u32le(wav + 4) == 44u);
    assert(memcmp(wav + 8, "WAVEfmt ", 8) == 0);
    assert(read_u32le(wav + 16) == 16u);
    assert(read_u16le(wav + 20) == 1u);
    assert(read_u16le(wav + 22) == 2u);
    assert(read_u32le(wav + 24) == 48000u);
    assert(read_u32le(wav + 28) == 192000u);
    assert(read_u16le(wav + 32) == 4u);
    assert(read_u16le(wav + 34) == 16u);
    assert(memcmp(wav + 36, "data", 4) == 0);
    assert(read_u32le(wav + 40) == 8u);
    assert(wav[44] == 0x34 && wav[45] == 0x12);
    assert(wav[46] == 0xfe && wav[47] == 0xff);
    assert(remove(path) == 0);
    puts("[windows-launcher] RIFF bounds, byte rate, block alignment, and PCM encoding PASS");
    return 0;
}
