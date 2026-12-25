#define _POSIX_C_SOURCE 200809L
#include "targets/voice_sdk/vinext_voice_sdk.h"
#include "targets/voice_sdk/vxs_internal.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static int checks;
static int failures;

#define CHECK(condition) do { \
    checks++; \
    if (!(condition)) { \
        failures++; \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); \
    } \
} while (0)

static void *xmalloc(size_t n) {
    void *p = malloc(n ? n : 1u);
    if (!p) {
        fprintf(stderr, "allocation failed\n");
        exit(2);
    }
    return p;
}

static double now_us(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return 0.0;
    return (double)ts.tv_sec * 1000000.0 + (double)ts.tv_nsec / 1000.0;
}

static void expect_normalized(const char *input, const char *expected) {
    char output[4096];
    size_t length = 0;
    int rc = vxs_normalize_vietnamese(input, strlen(input), output, sizeof(output), &length);
    CHECK(rc == 0);
    CHECK(length == strlen(expected));
    CHECK(length == strlen(expected) && memcmp(output, expected, length) == 0);
}

static void test_text(void) {
    char output[8192];
    size_t length = 0;
    expect_normalized("123", "một trăm hai mươi ba");
    expect_normalized("Chương IV", "Chương bốn");
    expect_normalized("Chương I", "Chương một");
    expect_normalized("Chương XIV", "Chương mười bốn");
    expect_normalized("Chương MCMXCIV", "Chương một nghìn chín trăm chín mươi tư");
    expect_normalized("10km", "mười ki-lô-mét");
    expect_normalized("25kg", "hai mươi lăm ki-lô-gam");
    expect_normalized("3.14", "ba phẩy một bốn");
    expect_normalized("abc123", "abc123");
    expect_normalized("hello", "hello");
    expect_normalized("", "");

    {
        const uint8_t bad_overlong[] = { 0xc0, 0x80 };
        const uint8_t bad_surrogate[] = { 0xed, 0xa0, 0x80 };
        const uint8_t bad_truncated[] = { 0xf0, 0x9f, 0x98 };
        CHECK(vxs_normalize_vietnamese((const char *)bad_overlong, 2, output, sizeof(output), &length) != 0);
        CHECK(vxs_normalize_vietnamese((const char *)bad_surrogate, 3, output, sizeof(output), &length) != 0);
        CHECK(vxs_normalize_vietnamese((const char *)bad_truncated, 3, output, sizeof(output), &length) != 0);
    }
    CHECK(vxs_normalize_vietnamese("abc", 3, output, 2, &length) != 0);
    CHECK(vxs_normalize_vietnamese(NULL, 1, output, sizeof(output), &length) != 0);
    CHECK(vxs_normalize_vietnamese(NULL, 0, NULL, 0, &length) == 0 && length == 0);

    {
        char input[4096];
        size_t used = 0;
        const char *piece = "Tiếng Việt 😀 ";
        while (used + strlen(piece) < sizeof(input)) {
            memcpy(input + used, piece, strlen(piece));
            used += strlen(piece);
        }
        length = 0;
        CHECK(vxs_normalize_vietnamese(input, used, output, sizeof(output), &length) == 0);
        CHECK(vxs_utf8_validate((const uint8_t *)output, length));
    }
}

typedef struct {
    size_t calls;
    size_t max_scalars;
    int invalid;
} chunk_probe_t;

static int chunk_callback(const char *text, size_t length, void *ctx) {
    chunk_probe_t *probe = ctx;
    size_t p = 0;
    size_t scalars = 0;
    while (p < length) {
        size_t n = 0;
        if (!vxs_utf8_scalar((const uint8_t *)text + p, length - p, &n)) {
            probe->invalid = 1;
            return -1;
        }
        p += n;
        scalars++;
    }
    probe->calls++;
    if (scalars > probe->max_scalars) probe->max_scalars = scalars;
    return scalars <= VXS_TEXT_CHUNK_CODEPOINTS ? 0 : -1;
}

static void test_chunks(void) {
    char input[2048];
    char output[8192];
    size_t used = 0;
    const char *piece = "Một hai ba 😀 ";
    chunk_probe_t probe = {0};
    while (used + strlen(piece) < sizeof(input)) {
        memcpy(input + used, piece, strlen(piece));
        used += strlen(piece);
    }
    CHECK(vxs_normalize_chunks(input, used, output, sizeof(output), chunk_callback, &probe) == 0);
    CHECK(probe.calls > 1);
    CHECK(probe.max_scalars == VXS_TEXT_CHUNK_CODEPOINTS);
    CHECK(!probe.invalid);
    CHECK(vxs_normalize_chunks(input, used, output, sizeof(output), NULL, NULL) != 0);
}

static void test_router(void) {
    static const char text[] = "Narration \"Hello\" (thought) [notice]\n- An: \"World\"\nTail";
    vxs_router_t router;
    vxs_segment_t segments[VXS_MAX_SEGMENTS];
    size_t count = 0;
    size_t first_dialogue = SIZE_MAX;
    uint8_t first_pack = 0;
    vxs_router_init(&router, 42);
    CHECK(vxs_router_route(&router, text, strlen(text), segments, VXS_MAX_SEGMENTS, &count) == 0);
    CHECK(count >= 6);
    for (size_t i = 0; i < count; i++) {
        CHECK(segments[i].offset + segments[i].length <= strlen(text));
        CHECK(segments[i].voice_pack < VXS_VOICE_PACK_COUNT);
        if (i) CHECK(segments[i].offset >= segments[i - 1].offset);
        if (segments[i].kind == VXS_SEGMENT_DIALOGUE && first_dialogue == SIZE_MAX) {
            first_dialogue = i;
            first_pack = segments[i].voice_pack;
        }
        if (segments[i].kind == VXS_SEGMENT_SYSTEM) CHECK(segments[i].voice_pack == 1);
    }
    CHECK(first_dialogue != SIZE_MAX);
    CHECK(vxs_router_route(&router, text, strlen(text), segments, VXS_MAX_SEGMENTS, &count) == 0);
    for (size_t i = 0; i < count; i++) {
        if (segments[i].kind == VXS_SEGMENT_DIALOGUE && segments[i].character_id != VXS_NO_CHARACTER) {
            CHECK(segments[i].voice_pack == first_pack || router.characters[segments[i].character_id].voice_pack == segments[i].voice_pack);
        }
    }
    CHECK(vxs_router_route(&router, text, strlen(text), segments, 1, &count) != 0);
    CHECK(vxs_router_route(&router, NULL, 1, segments, VXS_MAX_SEGMENTS, &count) != 0);
    CHECK(vxs_router_voice_pack(&router, VXS_NO_CHARACTER, VXS_SEGMENT_NARRATION, NULL, 1) != 0);

    {
        const char *benchmark = "Narration text \"dialogue\" (thought) [system]\n- An: \"More\"";
        vxs_router_t bench;
        vxs_segment_t out[VXS_MAX_SEGMENTS];
        size_t n = 0;
        double start;
        double elapsed;
        vxs_router_init(&bench, 7);
        start = now_us();
        for (int i = 0; i < 200; i++) {
            if (vxs_router_route(&bench, benchmark, strlen(benchmark), out, VXS_MAX_SEGMENTS, &n) != 0) break;
        }
        elapsed = (now_us() - start) / 200.0;
        printf("voice router average: %.3f us/route\n", elapsed);
        CHECK(elapsed < 500.0);
    }
}

static void test_lexicon(void) {
    uint8_t seed[48];
    slh_pk_t pk;
    slh_pk_t wrong_pk;
    slh_sk_t sk;
    vxs_lexicon_t lexicon;
    vxs_lexicon_t loaded;
    uint8_t *delta = xmalloc(65536);
    size_t delta_length = 0;
    char output[256];
    size_t output_length = 0;
    for (size_t i = 0; i < sizeof(seed); i++) seed[i] = (uint8_t)(i * 7u + 3u);
    slh_keygen(seed, &pk, &sk);
    memset(&wrong_pk, 0, sizeof(wrong_pk));
    vxs_lexicon_init(&lexicon);
    lexicon.count = 1;
    lexicon.entries[0].key_length = 5;
    lexicon.entries[0].value_length = 9;
    memcpy(lexicon.entries[0].key, "hello", 5);
    memcpy(lexicon.entries[0].value, "xin chào", 9);
    CHECK(vxs_lexicon_sign_vndelta(&lexicon, &sk, delta, 65536, &delta_length) == 0);
    CHECK(delta_length > SLH_SIG_BYTES);
    CHECK(vxs_lexicon_load_vndelta(&loaded, delta, delta_length, &pk) == 0);
    CHECK(loaded.count == 1);
    CHECK(vxs_normalize_with_lexicon(&loaded, "hello", 5, output, sizeof(output), &output_length) == 0);
    CHECK(output_length == 9 && memcmp(output, "xin chào", 9) == 0);
    delta[delta_length - 1] ^= 1;
    CHECK(vxs_lexicon_load_vndelta(&loaded, delta, delta_length, &pk) != 0);
    delta[delta_length - 1] ^= 1;
    CHECK(vxs_lexicon_load_vndelta(&loaded, delta, delta_length - 1, &pk) != 0);
    CHECK(vxs_lexicon_load_vndelta(&loaded, delta, delta_length, &wrong_pk) != 0);
    free(delta);
}

static void test_governor(void) {
    vxs_thermal_governor_t governor;
    vxs_thermal_decision_t decision;
    vxs_thermal_init(&governor, 39.0);
    CHECK(vxs_thermal_update(&governor, 38.0, 80.0, 0.01, &decision) == 0);
    CHECK(decision.recommended_threads >= 1 && decision.recommended_threads <= 8);
    CHECK(decision.cooldown_ms <= 1000 && isfinite(decision.frequency_scale));
    CHECK(vxs_thermal_update(&governor, 46.0, 80.0, 0.01, &decision) == 0);
    CHECK(decision.recommended_threads == 1 && decision.throttled);
    CHECK(vxs_thermal_update(&governor, NAN, 80.0, 0.01, &decision) != 0);
    CHECK(decision.recommended_threads == 1 && decision.cooldown_ms == 1000);
    CHECK(vxs_thermal_update(&governor, 39.0, INFINITY, 0.01, &decision) != 0);
    CHECK(vxs_thermal_update(&governor, 39.0, 80.0, 0.0, &decision) != 0);
    CHECK(vxs_thermal_update(&governor, 20.0, 80.0, 0.01, &decision) == 0);
    CHECK(vxs_thermal_update(&governor, 55.0, 5.0, 0.01, &decision) == 0);
    CHECK(decision.recommended_threads == 1 && decision.frequency_scale <= 0.125f);
    vxs_thermal_init(&governor, NAN);
    CHECK(governor.target_temp_c == 39.0);
}

static uint32_t random_state = 0x12345678u;
static uint32_t next_random(void) {
    random_state ^= random_state << 13;
    random_state ^= random_state >> 17;
    random_state ^= random_state << 5;
    return random_state;
}

static void fill_pcm(int16_t *pcm, size_t n, int pattern) {
    for (size_t i = 0; i < n; i++) {
        if (pattern == 0) pcm[i] = 0;
        else if (pattern == 1) pcm[i] = (int16_t)((i % 32) * 100 - 1600);
        else if (pattern == 2) pcm[i] = (int16_t)(next_random() & 0xffffu);
        else pcm[i] = (i & 1) ? 32767 : -32768;
    }
}

static void test_codec_one(vxs_codec_mode_t mode, const int16_t *pcm, size_t n,
                           uint8_t *compressed, size_t compressed_capacity,
                           uint8_t *scratch, size_t scratch_capacity,
                           int16_t *decoded, int lossless) {
    size_t scratch_needed = vxs_cache_scratch_required(mode, n);
    size_t compressed_length;
    size_t decoded_length = 0;
    int rc;
    if (mode == VXS_CODEC_ADPCM4) {
        scratch = NULL;
        scratch_capacity = 0;
    } else {
        CHECK(scratch_needed > 0 && scratch_capacity >= scratch_needed);
    }
    compressed_length = vxs_cache_compress(mode, pcm, n, compressed, compressed_capacity,
                                           scratch, scratch_capacity);
    CHECK(compressed_length >= VXS_CACHE_HEADER_BYTES);
    if (!compressed_length) return;
    rc = vxs_cache_decompress(compressed, compressed_length, decoded, n, &decoded_length,
                              scratch, scratch_capacity);
    CHECK(rc == 0 && decoded_length == n);
    if (lossless && rc == 0) CHECK(memcmp(pcm, decoded, n * sizeof(*pcm)) == 0);
    if (compressed_length > VXS_CACHE_HEADER_BYTES) {
        uint8_t saved = compressed[compressed_length - 1];
        compressed[compressed_length - 1] ^= 1;
        decoded_length = 0;
        CHECK(vxs_cache_decompress(compressed, compressed_length, decoded, n, &decoded_length,
                                   scratch, scratch_capacity) != 0);
        compressed[compressed_length - 1] = saved;
        CHECK(vxs_cache_decompress(compressed, compressed_length - 1, decoded, n, &decoded_length,
                                   scratch, scratch_capacity) != 0);
    }
}

static void test_codec(void) {
    const size_t max_n = 4096;
    int16_t *pcm = xmalloc(max_n * sizeof(*pcm));
    int16_t *decoded = xmalloc(max_n * sizeof(*decoded));
    uint8_t *compressed = xmalloc(max_n * 4u + 4096u);
    size_t max_scratch = vxs_cache_scratch_required(VXS_CODEC_AUTO, max_n);
    uint8_t *scratch = xmalloc(max_scratch);
    size_t lengths[] = { 1, 2, 3, 7, 8, 9, 31, 255, 1024, 4096 };
    for (int mode = VXS_CODEC_ADPCM4; mode <= VXS_CODEC_LZ77_RANS; mode++) {
        size_t got = 99;
        size_t n = vxs_cache_compress((vxs_codec_mode_t)mode, NULL, 0, compressed, VXS_CACHE_HEADER_BYTES,
                                      NULL, 0);
        CHECK(n == VXS_CACHE_HEADER_BYTES);
        CHECK(vxs_cache_decompress(compressed, n, decoded, 0, &got, NULL, 0) == 0 && got == 0);
        for (int pattern = 0; pattern < 4; pattern++) {
            for (size_t z = 0; z < sizeof(lengths) / sizeof(lengths[0]); z++) {
                size_t n_samples = lengths[z];
                fill_pcm(pcm, n_samples, pattern);
                test_codec_one((vxs_codec_mode_t)mode, pcm, n_samples, compressed,
                               max_n * 4u + 4096u, scratch, max_scratch, decoded,
                               mode != VXS_CODEC_ADPCM4);
            }
        }
    }
    {
        const size_t n = 16384;
        int16_t *long_pcm = xmalloc(n * sizeof(*long_pcm));
        uint8_t *long_out = xmalloc(n * 3u + 4096u);
        size_t long_scratch = vxs_cache_scratch_required(VXS_CODEC_AUTO, n);
        uint8_t *long_scratch_ptr = xmalloc(long_scratch);
        for (int mode = VXS_CODEC_ADPCM4; mode <= VXS_CODEC_LZ77_RANS; mode++) {
            size_t out_n;
            fill_pcm(long_pcm, n, 1);
            out_n = vxs_cache_compress((vxs_codec_mode_t)mode, long_pcm, n, long_out,
                                       n * 3u + 4096u,
                                       mode == VXS_CODEC_ADPCM4 ? NULL : long_scratch_ptr,
                                       mode == VXS_CODEC_ADPCM4 ? 0 : long_scratch);
            printf("codec mode %d: %zu -> %zu bytes (%.2fx)\n", mode, n * 2u, out_n,
                   out_n ? (double)(n * 2u) / out_n : 0.0);
            CHECK(out_n > 0);
            if (mode == VXS_CODEC_ADPCM4) {
                CHECK(out_n >= VXS_CACHE_HEADER_BYTES);
                CHECK((out_n - VXS_CACHE_HEADER_BYTES) * 4u <= n * 2u);
            } else if (mode == VXS_CODEC_LZ77_RANS) {
                CHECK(out_n * 4u <= n * 2u);
            }
        }
        free(long_pcm);
        free(long_out);
        free(long_scratch_ptr);
    }
    free(pcm);
    free(decoded);
    free(compressed);
    free(scratch);
}

static size_t run_fx(const int16_t *input, size_t frames, size_t chunk,
                     float wsola_rate, int effects, int16_t *output, size_t capacity) {
    vxs_voice_fx_t fx;
    size_t produced = 0;
    vxs_fx_init(&fx, 16000);
    if (effects) {
        vxs_fx_set_radio(&fx, 1, 1.5f);
        vxs_fx_set_reverb(&fx, 0.2f);
        vxs_fx_set_tone(&fx, 1, 7000.0f);
    }
    if (wsola_rate != 1.0f) vxs_fx_set_wsola(&fx, wsola_rate);
    for (size_t p = 0; p < frames; p += chunk) {
        size_t n = frames - p < chunk ? frames - p : chunk;
        size_t got = vxs_fx_process(&fx, input + p, output + produced, n, capacity - produced);
        produced += got;
        if (got != n && wsola_rate == 1.0f) break;
    }
    for (int i = 0; i < 8 && produced < capacity; i++) {
        size_t got = vxs_fx_flush(&fx, output + produced, capacity - produced);
        produced += got;
        if (!got) break;
    }
    return produced;
}

static void test_fx(void) {
    const size_t frames = 4800;
    int16_t *input = xmalloc(frames * sizeof(*input));
    int16_t *whole = xmalloc(32768 * sizeof(*whole));
    int16_t *chunked = xmalloc(32768 * sizeof(*chunked));
    for (size_t i = 0; i < frames; i++) {
        input[i] = (int16_t)(10000.0 * sin(2.0 * 3.14159265358979323846 * 440.0 * i / 16000.0) +
                             2000.0 * cos(2.0 * 3.14159265358979323846 * 1200.0 * i / 16000.0));
    }
    for (int effects = 0; effects < 2; effects++) {
        for (int w = 0; w < 3; w++) {
            float rates[] = { 1.0f, 0.75f, 1.25f };
            size_t a = run_fx(input, frames, frames, rates[w], effects, whole, 32768);
            size_t b = run_fx(input, frames, 1600, rates[w], effects, chunked, 32768);
            CHECK(a == b);
            CHECK(a == 0 || memcmp(whole, chunked, a * sizeof(*whole)) == 0);
        }
    }
    {
        vxs_voice_fx_t fx;
        int16_t out[16];
        vxs_fx_init(&fx, 16000);
        CHECK(vxs_fx_process(&fx, NULL, out, 1, 16) == 0);
        CHECK(vxs_fx_process(&fx, input, out, 1, 0) == 0);
        vxs_fx_set_radio(&fx, 1, NAN);
        vxs_fx_set_reverb(&fx, INFINITY);
        vxs_fx_set_wsola(&fx, NAN);
        CHECK(vxs_fx_flush(&fx, NULL, 0) == 0);
    }
    free(input);
    free(whole);
    free(chunked);
}

static void write_wav(const char *path, const int16_t *pcm, size_t n, uint32_t rate) {
    uint8_t header[44] = {0};
    FILE *f = fopen(path, "wb");
    if (!f) return;
    memcpy(header, "RIFF", 4);
    uint32_t riff = (uint32_t)(36u + n * 2u);
    uint32_t fmt = 16;
    uint16_t audio = 1, channels = 1, bits = 16;
    uint32_t byte_rate = rate * 2u;
    uint16_t align = 2;
    memcpy(header + 4, &riff, 4);
    memcpy(header + 8, "WAVEfmt ", 8);
    memcpy(header + 16, &fmt, 4);
    memcpy(header + 20, &audio, 2);
    memcpy(header + 22, &channels, 2);
    memcpy(header + 24, &rate, 4);
    memcpy(header + 28, &byte_rate, 4);
    memcpy(header + 32, &align, 2);
    memcpy(header + 34, &bits, 2);
    memcpy(header + 36, "data", 4);
    uint32_t data = (uint32_t)(n * 2u);
    memcpy(header + 40, &data, 4);
    (void)fwrite(header, 1, sizeof(header), f);
    (void)fwrite(pcm, sizeof(*pcm), n, f);
    (void)fclose(f);
}

static void test_stft(void) {
    vxs_stft_workspace_t *workspace = xmalloc(sizeof(*workspace));
    vxs_stft_t stft;
    int16_t *input = xmalloc(128000 * sizeof(*input));
    int16_t *output = xmalloc(128000 * sizeof(*output));
    size_t lengths[] = { 0, 1, 255, 256, 768, 1024, 3200, 16000, 128000 };
    vxs_stft_init(&stft, 16000);
    for (size_t i = 0; i < 128000; i++) {
        input[i] = (int16_t)(9000.0 * sin(2.0 * 3.14159265358979323846 * 330.0 * i / 16000.0) +
                             2500.0 * cos(2.0 * 3.14159265358979323846 * 1700.0 * i / 16000.0));
    }
    for (size_t z = 0; z < sizeof(lengths) / sizeof(lengths[0]); z++) {
        size_t n = lengths[z];
        size_t frames = 0;
        size_t got = 0;
        long max_error = 0;
        CHECK(vxs_stft_forward(input, n, workspace, &frames) == 0);
        CHECK(vxs_stft_inverse(workspace, frames, output, n, &got) == 0 && got == n);
        for (size_t i = 0; i < got; i++) {
            long error = (long)input[i] - output[i];
            if (error < 0) error = -error;
            if (error > max_error) max_error = error;
        }
        CHECK(max_error <= 2);
        printf("STFT %zu samples -> %zu frames, max error %ld\n", n, frames, max_error);
    }
    {
        size_t got = 0;
        CHECK(vxs_tone_color_transfer(&stft, NULL, 0, input, 1024, 0.0f,
                                      output, 1024, &got, NULL) == 0);
        CHECK(got == 1024 && memcmp(input, output, 1024 * sizeof(*input)) == 0);
        CHECK(vxs_tone_color_transfer(&stft, input, 48000, input, 48000, 0.5f,
                                      output, 48000, &got, workspace) == 0 && got == 48000);
        write_wav("build/voice_reference_3s.wav", input, 48000, 16000);
        write_wav("build/voice_reference_8s.wav", input, 128000, 16000);
    }
    free(workspace);
    free(input);
    free(output);
}

int main(void) {
    test_text();
    test_chunks();
    test_router();
    test_lexicon();
    test_governor();
    test_codec();
    test_fx();
    test_stft();
    printf("voice SDK: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
