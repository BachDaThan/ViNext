/*
 * ViNext v2.0 — Offline Klatt-Style 3-Formant TTS Synthesizer
 * Portable pure C11 (~12 KB RAM, zero external models/APIs).
 * Supports Vietnamese (all 6 lexical tones & precomposed UTF-8 vowels) + English.
 * Uses 2-pole biquad formant resonators (F1/F2/F3), Rosenberg glottal pulse
 * excitation, LFSR fricative noise, and smooth cross-phoneme coarticulation.
 */
#include "tts_formant.h"
#include "audio_codec.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

typedef enum {
    PH_SIL = 0, PH_SH_PAUSE,
    PH_AA, PH_AW, PH_UH, PH_EE, PH_EY, PH_II, PH_OO, PH_OH, PH_ER, PH_UU, PH_UW,
    PH_M, PH_N, PH_NG, PH_L, PH_R, PH_V, PH_Z, PH_Y, PH_W,
    PH_S, PH_SH, PH_F, PH_KH, PH_H,
    PH_P, PH_T, PH_K, PH_B, PH_D, PH_G, PH_CH
} ph_id_t;

typedef struct {
    float f1, f2, f3;
    float b1, b2, b3;
    float a1, a2, a3;
    float voiced;
    float noise;
    float dur_ms;
    uint8_t is_vowel;
} ph_spec_t;

static const ph_spec_t PH_TAB[] = {
    [PH_SIL]      = {  500, 1500, 2500, 200, 200, 200, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 240, 0 },
    [PH_SH_PAUSE] = {  500, 1500, 2500, 200, 200, 200, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,  95, 0 },
    /* Vowels (Vietnamese + English formant targets in Hz) */
    [PH_AA] = {  730, 1180, 2520,  80, 100, 140, 1.0f, 0.72f, 0.25f, 1.0f, 0.02f, 115, 1 }, /* a */
    [PH_AW] = {  640, 1280, 2500,  80, 100, 140, 0.95f,0.70f, 0.22f, 1.0f, 0.02f,  78, 1 }, /* ă (short) */
    [PH_UH] = {  520, 1220, 2450,  75,  95, 140, 0.95f,0.68f, 0.20f, 1.0f, 0.02f,  85, 1 }, /* â */
    [PH_EE] = {  560, 1920, 2600,  75, 110, 150, 0.95f,0.78f, 0.30f, 1.0f, 0.02f, 105, 1 }, /* e */
    [PH_EY] = {  410, 2140, 2760,  70, 110, 150, 0.90f,0.82f, 0.32f, 1.0f, 0.02f, 108, 1 }, /* ê */
    [PH_II] = {  290, 2320, 3050,  60, 105, 160, 0.85f,0.90f, 0.42f, 1.0f, 0.03f, 105, 1 }, /* i/y */
    [PH_OO] = {  570,  880, 2410,  75,  90, 140, 1.0f, 0.65f, 0.18f, 1.0f, 0.02f, 110, 1 }, /* o */
    [PH_OH] = {  410,  760, 2400,  68,  85, 140, 1.0f, 0.62f, 0.15f, 1.0f, 0.02f, 108, 1 }, /* ô */
    [PH_ER] = {  490, 1420, 2420,  75, 100, 140, 0.95f,0.68f, 0.22f, 1.0f, 0.02f, 110, 1 }, /* ơ */
    [PH_UU] = {  320,  720, 2260,  65,  85, 140, 0.95f,0.58f, 0.12f, 1.0f, 0.02f, 110, 1 }, /* u */
    [PH_UW] = {  350, 1380, 2460,  65, 100, 140, 0.90f,0.68f, 0.22f, 1.0f, 0.02f, 108, 1 }, /* ư */
    /* Nasals & approximants */
    [PH_M]  = {  280, 1100, 2200,  65, 140, 220, 0.65f,0.18f, 0.08f, 0.85f,0.01f,  68, 0 },
    [PH_N]  = {  290, 1580, 2500,  65, 150, 220, 0.65f,0.22f, 0.10f, 0.85f,0.01f,  66, 0 },
    [PH_NG] = {  300, 1850, 2350,  70, 160, 240, 0.60f,0.20f, 0.08f, 0.85f,0.01f,  74, 0 },
    [PH_L]  = {  360, 1050, 2650,  70, 120, 180, 0.80f,0.42f, 0.20f, 0.90f,0.02f,  62, 0 },
    [PH_R]  = {  420, 1300, 1750,  75, 130, 160, 0.78f,0.48f, 0.28f, 0.88f,0.06f,  62, 0 },
    [PH_V]  = {  320, 1200, 2200,  90, 180, 250, 0.55f,0.25f, 0.15f, 0.65f,0.22f,  62, 0 },
    [PH_Z]  = {  310, 1650, 2900,  90, 200, 280, 0.50f,0.30f, 0.35f, 0.60f,0.35f,  64, 0 },
    [PH_Y]  = {  280, 2200, 2950,  65, 120, 180, 0.75f,0.68f, 0.30f, 0.92f,0.02f,  58, 0 },
    [PH_W]  = {  310,  700, 2200,  65, 110, 180, 0.78f,0.48f, 0.15f, 0.92f,0.02f,  58, 0 },
    /* Fricatives */
    [PH_S]  = { 1200, 3800, 5600, 450, 600, 900, 0.08f,0.45f, 0.85f, 0.0f, 0.65f,  78, 0 },
    [PH_SH] = { 1000, 2600, 4100, 400, 500, 700, 0.10f,0.65f, 0.65f, 0.0f, 0.60f,  82, 0 },
    [PH_F]  = {  900, 2400, 4800, 500, 700, 900, 0.08f,0.30f, 0.45f, 0.0f, 0.48f,  70, 0 },
    [PH_KH] = {  800, 1650, 3200, 350, 450, 650, 0.15f,0.50f, 0.40f, 0.0f, 0.52f,  74, 0 },
    [PH_H]  = {  550, 1500, 2550, 260, 360, 500, 0.28f,0.35f, 0.25f, 0.0f, 0.42f,  58, 0 },
    /* Stops / affricates */
    [PH_P]  = {  400, 1000, 2100, 250, 400, 600, 0.18f,0.22f, 0.18f, 0.0f, 0.28f,  46, 0 },
    [PH_T]  = {  450, 1800, 3600, 250, 400, 650, 0.12f,0.32f, 0.48f, 0.0f, 0.34f,  46, 0 },
    [PH_K]  = {  450, 1500, 2600, 250, 380, 600, 0.15f,0.38f, 0.30f, 0.0f, 0.34f,  48, 0 },
    [PH_B]  = {  240,  900, 2000, 140, 250, 400, 0.45f,0.20f, 0.12f, 0.45f,0.14f,  48, 0 },
    [PH_D]  = {  260, 1700, 2700, 140, 250, 400, 0.42f,0.28f, 0.20f, 0.45f,0.16f,  48, 0 },
    [PH_G]  = {  260, 1400, 2300, 140, 250, 400, 0.42f,0.30f, 0.18f, 0.45f,0.16f,  48, 0 },
    [PH_CH] = {  600, 2400, 3900, 300, 450, 700, 0.12f,0.52f, 0.58f, 0.0f, 0.48f,  66, 0 }
};

/* Vietnamese 6 tones: 0=ngang, 1=huyền, 2=sắc, 3=hỏi, 4=ngã, 5=nặng */
typedef struct {
    ph_id_t ph;
    uint8_t tone;
    uint8_t is_question;
} ph_tok_t;

static int map_vi_vowel(uint32_t cp, ph_id_t *ph, uint8_t *tone) {
    /* Lowercase & decode Vietnamese precomposed Unicode vowel + tone */
    static const struct { uint32_t lo, hi; ph_id_t ph; uint8_t t; } V[] = {
        {0x0061,0x0041,PH_AA,0},{0x00e0,0x00c0,PH_AA,1},{0x00e1,0x00c1,PH_AA,2},{0x1ea3,0x1ea2,PH_AA,3},{0x00e3,0x00c3,PH_AA,4},{0x1ea1,0x1ea0,PH_AA,5},
        {0x0103,0x0102,PH_AW,0},{0x1eb1,0x1eb0,PH_AW,1},{0x1eaf,0x1eae,PH_AW,2},{0x1eb3,0x1eb2,PH_AW,3},{0x1eb5,0x1eb4,PH_AW,4},{0x1eb7,0x1eb6,PH_AW,5},
        {0x00e2,0x00c2,PH_UH,0},{0x1ea7,0x1ea6,PH_UH,1},{0x1ea5,0x1ea4,PH_UH,2},{0x1ea9,0x1ea8,PH_UH,3},{0x1eab,0x1eaa,PH_UH,4},{0x1ead,0x1eac,PH_UH,5},
        {0x0065,0x0045,PH_EE,0},{0x00e8,0x00c8,PH_EE,1},{0x00e9,0x00c9,PH_EE,2},{0x1ebb,0x1eba,PH_EE,3},{0x1ebd,0x1ebc,PH_EE,4},{0x1eb9,0x1eb8,PH_EE,5},
        {0x00ea,0x00ca,PH_EY,0},{0x1ec1,0x1ec0,PH_EY,1},{0x1ebf,0x1ebe,PH_EY,2},{0x1ec3,0x1ec2,PH_EY,3},{0x1ec5,0x1ec4,PH_EY,4},{0x1ec7,0x1ec6,PH_EY,5},
        {0x0069,0x0049,PH_II,0},{0x00ec,0x00cc,PH_II,1},{0x00ed,0x00cd,PH_II,2},{0x1ec9,0x1ec8,PH_II,3},{0x0129,0x0128,PH_II,4},{0x1ecb,0x1eca,PH_II,5},
        {0x0079,0x0059,PH_II,0},{0x1ef3,0x1ef2,PH_II,1},{0x00fd,0x00dd,PH_II,2},{0x1ef7,0x1ef6,PH_II,3},{0x1ef9,0x1ef8,PH_II,4},{0x1ef5,0x1ef4,PH_II,5},
        {0x006f,0x004f,PH_OO,0},{0x00f2,0x00d2,PH_OO,1},{0x00f3,0x00d3,PH_OO,2},{0x1ecf,0x1ece,PH_OO,3},{0x00f5,0x00d5,PH_OO,4},{0x1ecd,0x1ecc,PH_OO,5},
        {0x00f4,0x00d4,PH_OH,0},{0x1ed3,0x1ed2,PH_OH,1},{0x1ed1,0x1ed0,PH_OH,2},{0x1ed5,0x1ed4,PH_OH,3},{0x1ed7,0x1ed6,PH_OH,4},{0x1ed9,0x1ed8,PH_OH,5},
        {0x01a1,0x01a0,PH_ER,0},{0x1edd,0x1edc,PH_ER,1},{0x1edb,0x1eda,PH_ER,2},{0x1edf,0x1ede,PH_ER,3},{0x1ee1,0x1ee0,PH_ER,4},{0x1ee3,0x1ee2,PH_ER,5},
        {0x0075,0x0055,PH_UU,0},{0x00f9,0x00d9,PH_UU,1},{0x00fa,0x00da,PH_UU,2},{0x1ee7,0x1ee6,PH_UU,3},{0x0169,0x0168,PH_UU,4},{0x1ee5,0x1ee4,PH_UU,5},
        {0x01b0,0x01af,PH_UW,0},{0x1eeb,0x1eea,PH_UW,1},{0x1ee9,0x1ee8,PH_UW,2},{0x1eed,0x1eec,PH_UW,3},{0x1eef,0x1eee,PH_UW,4},{0x1ef1,0x1ef0,PH_UW,5}
    };
    for (size_t i = 0; i < sizeof(V) / sizeof(V[0]); i++) {
        if (cp == V[i].lo || cp == V[i].hi) { *ph = V[i].ph; *tone = V[i].t; return 1; }
    }
    return 0;
}

static size_t utf8_next(const char *s, size_t pos, size_t len, uint32_t *cp) {
    uint8_t b0 = (uint8_t)s[pos];
    if (b0 < 0x80) { *cp = b0; return 1; }
    if ((b0 & 0xe0) == 0xc0 && pos + 1 < len) {
        *cp = ((uint32_t)(b0 & 0x1f) << 6) | (uint32_t)(s[pos + 1] & 0x3f); return 2;
    }
    if ((b0 & 0xf0) == 0xe0 && pos + 2 < len) {
        *cp = ((uint32_t)(b0 & 0x0f) << 12) | ((uint32_t)(s[pos + 1] & 0x3f) << 6) | (uint32_t)(s[pos + 2] & 0x3f); return 3;
    }
    if ((b0 & 0xf8) == 0xf0 && pos + 3 < len) {
        *cp = ((uint32_t)(b0 & 0x07) << 18) | ((uint32_t)(s[pos + 1] & 0x3f) << 12) |
              ((uint32_t)(s[pos + 2] & 0x3f) << 6) | (uint32_t)(s[pos + 3] & 0x3f); return 4;
    }
    *cp = 0xfffd; return 1;
}

static uint32_t to_lo_ascii(uint32_t cp) { return (cp >= 'A' && cp <= 'Z') ? cp + 32 : cp; }

static size_t text_to_phonemes(const char *text, ph_tok_t *out, size_t cap) {
    uint32_t cps[1024];
    size_t nc = 0, pos = 0, len = strlen(text);
    while (pos < len && nc < 1024) pos += utf8_next(text, pos, len, &cps[nc++]);

    size_t n = 0;
    size_t word_start = 0;
    uint8_t word_tone = 0;
    for (size_t i = 0; i < nc && n < cap; ) {
        uint32_t c = cps[i];
        uint32_t cl = to_lo_ascii(c);
        uint32_t c2 = (i + 1 < nc) ? to_lo_ascii(cps[i + 1]) : 0;
        uint32_t c3 = (i + 2 < nc) ? to_lo_ascii(cps[i + 2]) : 0;
        if (c == '.' || c == '!' || c == '?' || c == '\n') {
            if (c == '?') for (size_t k = word_start; k < n; k++) out[k].is_question = 1;
            out[n++] = (ph_tok_t){ PH_SIL, 0, 0 };
            word_start = n; word_tone = 0; i++; continue;
        }
        if (c == ',' || c == ';' || c == ':' || c == ' ' || c == '\t') {
            if (c != ' ' && c != '\t') out[n++] = (ph_tok_t){ PH_SH_PAUSE, 0, 0 };
            else if (n > 0 && out[n - 1].ph != PH_SIL && out[n - 1].ph != PH_SH_PAUSE) {
                /* Tiny inter-word break handled via consonant coarticulation */
                for (size_t k = word_start; k < n; k++) if (PH_TAB[out[k].ph].is_vowel) out[k].tone = word_tone;
            }
            word_start = n; word_tone = 0; i++; continue;
        }
        if (c == 0x0110 || c == 0x0111) { out[n++] = (ph_tok_t){ PH_D, 0, 0 }; i++; continue; } /* đ/Đ */
        ph_id_t vph; uint8_t vt = 0;
        if (map_vi_vowel(c, &vph, &vt)) {
            if (vt != 0) word_tone = vt;
            out[n++] = (ph_tok_t){ vph, word_tone, 0 };
            for (size_t k = word_start; k < n; k++) if (PH_TAB[out[k].ph].is_vowel) out[k].tone = word_tone;
            i++; continue;
        }
        /* Trigraphs & digraphs */
        if (cl == 'n' && c2 == 'g' && c3 == 'h') { out[n++] = (ph_tok_t){ PH_NG, 0, 0 }; i += 3; continue; }
        if (cl == 'n' && (c2 == 'g' || c2 == 'h')) { out[n++] = (ph_tok_t){ PH_NG, 0, 0 }; i += 2; continue; }
        if (cl == 'c' && c2 == 'h') { out[n++] = (ph_tok_t){ PH_CH, 0, 0 }; i += 2; continue; }
        if (cl == 't' && c2 == 'r') { out[n++] = (ph_tok_t){ PH_CH, 0, 0 }; i += 2; continue; }
        if (cl == 't' && c2 == 'h') { out[n++] = (ph_tok_t){ PH_T,  0, 0 }; i += 2; continue; }
        if (cl == 'p' && c2 == 'h') { out[n++] = (ph_tok_t){ PH_F,  0, 0 }; i += 2; continue; }
        if (cl == 'k' && c2 == 'h') { out[n++] = (ph_tok_t){ PH_KH, 0, 0 }; i += 2; continue; }
        if (cl == 'g' && c2 == 'h') { out[n++] = (ph_tok_t){ PH_G,  0, 0 }; i += 2; continue; }
        if (cl == 'g' && c2 == 'i') { out[n++] = (ph_tok_t){ PH_Z,  0, 0 }; i += 2; continue; }
        if (cl == 'q' && c2 == 'u') { out[n++] = (ph_tok_t){ PH_K,  0, 0 }; if (n < cap) out[n++] = (ph_tok_t){ PH_W, 0, 0 }; i += 2; continue; }
        if (cl == 's' && c2 == 'h') { out[n++] = (ph_tok_t){ PH_SH, 0, 0 }; i += 2; continue; }

        ph_id_t ph = PH_SH_PAUSE; int ok = 1;
        switch (cl) {
        case 'b': ph = PH_B; break; case 'c': case 'k': case 'q': ph = PH_K; break;
        case 'd': ph = PH_D; break; case 'f': ph = PH_F; break; case 'g': ph = PH_G; break;
        case 'h': ph = PH_H; break; case 'j': ph = PH_CH; break; case 'l': ph = PH_L; break;
        case 'm': ph = PH_M; break; case 'n': ph = PH_N; break; case 'p': ph = PH_P; break;
        case 'r': ph = PH_R; break; case 's': case 'x': ph = PH_S; break; case 't': ph = PH_T; break;
        case 'v': ph = PH_V; break; case 'w': ph = PH_W; break; case 'z': ph = PH_Z; break;
        default: ok = 0; break;
        }
        if (ok) out[n++] = (ph_tok_t){ ph, 0, 0 };
        i++;
    }
    return n;
}

typedef struct { float y1, y2; } res2_t;

static float res2_step(res2_t *r, float x, float freq, float bw, float sr) {
    if (freq > sr * 0.45f) freq = sr * 0.45f;
    if (bw < 30.0f) bw = 30.0f;
    float R = expf(-(float)M_PI * bw / sr);
    float c1 = 2.0f * R * cosf(2.0f * (float)M_PI * freq / sr);
    float c2 = -R * R;
    float gain = 1.0f - c1 - c2;
    float y = gain * x + c1 * r->y1 + c2 * r->y2;
    r->y2 = r->y1; r->y1 = y;
    return y;
}

static float tone_f0_mul(uint8_t tone, float u, int is_q) {
    /* u in [0, 1] across phoneme */
    float m = 1.0f;
    switch (tone) {
    case 0: m = 1.00f - 0.04f * u; break;                              /* ngang: level */
    case 1: m = 0.90f - 0.18f * u; break;                              /* huyền: low falling */
    case 2: m = 1.06f + 0.36f * u * u; break;                          /* sắc: high rising */
    case 3: m = (u < 0.55f) ? (0.94f - 0.32f * (u / 0.55f))
                            : (0.62f + 0.24f * ((u - 0.55f) / 0.45f)); break; /* hỏi: dip-rise */
    case 4: m = (u < 0.4f) ? (0.98f - 0.10f * (u / 0.4f))
                           : (0.88f + 0.46f * ((u - 0.4f) / 0.6f)); break;    /* ngã: broken rising */
    case 5: m = 0.84f - 0.26f * u; break;                              /* nặng: short low drop */
    default: break;
    }
    if (is_q) m *= (1.0f + 0.18f * u);
    return m;
}

void tts_default_cfg(tts_cfg_t *cfg) {
    cfg->sample_rate = 16000;
    cfg->base_f0_hz = 138.0f;
    cfg->speed = 1.0f;
    cfg->volume = 0.82f;
}

static float lerpf(float a, float b, float t) { return a + (b - a) * t; }

size_t tts_synthesize_stream(const char *utf8_text, const tts_cfg_t *cfg_in, tts_pcm_cb on_pcm, void *ctx) {
    if (!utf8_text) return 0;
    tts_cfg_t cfg;
    if (cfg_in) cfg = *cfg_in; else tts_default_cfg(&cfg);
    if (cfg.sample_rate < 8000) cfg.sample_rate = 16000;
    if (cfg.base_f0_hz < 60.0f) cfg.base_f0_hz = 138.0f;
    if (cfg.speed < 0.4f) cfg.speed = 1.0f;
    if (cfg.volume <= 0.0f || cfg.volume > 1.0f) cfg.volume = 0.82f;

    ph_tok_t toks[1024];
    size_t nt = text_to_phonemes(utf8_text, toks, 1024);
    if (nt == 0) return 0;

    res2_t r1 = {0, 0}, r2 = {0, 0}, r3 = {0, 0};
    float phase = 0.0f, sr = (float)cfg.sample_rate;
    uint32_t lfsr = 0xace1u;
    int16_t chunk[256];
    size_t cpos = 0, total = 0;

    for (size_t i = 0; i < nt; i++) {
        const ph_spec_t *cur = &PH_TAB[toks[i].ph];
        const ph_spec_t *prv = (i > 0) ? &PH_TAB[toks[i - 1].ph] : &PH_TAB[PH_SIL];
        const ph_spec_t *nxt = (i + 1 < nt) ? &PH_TAB[toks[i + 1].ph] : &PH_TAB[PH_SIL];
        float dur_ms = cur->dur_ms / cfg.speed;
        if (cur->is_vowel && toks[i].tone == 5) dur_ms *= 0.72f; /* nặng is short */
        size_t ns = (size_t)(dur_ms * 0.001f * sr);
        if (ns < 16) ns = 16;

        for (size_t s = 0; s < ns; s++) {
            float u = (float)s / (float)ns;
            /* Coarticulation in first 18% and last 18% */
            float f1 = cur->f1, f2 = cur->f2, f3 = cur->f3;
            float b1 = cur->b1, b2 = cur->b2, b3 = cur->b3;
            if (u < 0.18f && prv->voiced + prv->noise > 0.05f) {
                float t = 0.5f + 0.5f * (u / 0.18f);
                f1 = lerpf(prv->f1, f1, t); f2 = lerpf(prv->f2, f2, t); f3 = lerpf(prv->f3, f3, t);
            } else if (u > 0.82f && nxt->voiced + nxt->noise > 0.05f) {
                float t = 0.5f * ((u - 0.82f) / 0.18f);
                f1 = lerpf(f1, nxt->f1, t); f2 = lerpf(f2, nxt->f2, t); f3 = lerpf(f3, nxt->f3, t);
            }
            /* Smooth amplitude envelope */
            float env = 1.0f;
            if (u < 0.10f) env = u / 0.10f;
            else if (u > 0.85f) env = (1.0f - u) / 0.15f;
            if (cur->is_vowel && toks[i].tone == 4 && u > 0.35f && u < 0.52f) env *= 0.25f; /* ngã glottal break */
            if (cur->is_vowel && toks[i].tone == 5 && u > 0.65f) env *= 0.2f;              /* nặng glottal stop */

            float f0 = cfg.base_f0_hz * (cur->is_vowel ? tone_f0_mul(toks[i].tone, u, toks[i].is_question) : 1.0f);
            phase += f0 / sr;
            if (phase >= 1.0f) phase -= 1.0f;
            /* Rosenberg glottal pulse (rich harmonics, soft closure) */
            float glot = 0.0f;
            if (phase < 0.40f) glot = 0.5f * (1.0f - cosf((float)M_PI * phase / 0.40f));
            else if (phase < 0.56f) glot = cosf((float)M_PI * (phase - 0.40f) / 0.32f);
            /* LFSR white noise */
            lfsr ^= lfsr << 13; lfsr ^= lfsr >> 17; lfsr ^= lfsr << 5;
            float noise = ((float)(int32_t)lfsr / 2147483648.0f);

            float exc = (cur->voiced * glot + cur->noise * noise) * env;
            float y = cur->a1 * res2_step(&r1, exc, f1, b1, sr)
                    + cur->a2 * res2_step(&r2, exc, f2, b2, sr)
                    + cur->a3 * res2_step(&r3, exc, f3, b3, sr);
            float sample = tanhf(y * 1.45f) * cfg.volume;
            int32_t iv = (int32_t)lrintf(sample * 32000.0f);
            if (iv > 32767) iv = 32767;
            if (iv < -32768) iv = -32768;
            chunk[cpos++] = (int16_t)iv;
            total++;
            if (cpos == 256) {
                if (on_pcm && on_pcm(chunk, cpos, ctx) != 0) return total;
                cpos = 0;
            }
        }
    }
    if (cpos > 0 && on_pcm) on_pcm(chunk, cpos, ctx);
    return total;
}

typedef struct { int16_t *buf; size_t len, cap; } tts_buf_t;
static int tts_buf_cb(const int16_t *s, size_t n, void *ctx) {
    tts_buf_t *b = (tts_buf_t *)ctx;
    if (b->len + n > b->cap) {
        size_t nc = b->cap ? b->cap * 2 : 16384;
        while (nc < b->len + n) nc *= 2;
        int16_t *nb = (int16_t *)realloc(b->buf, nc * sizeof(int16_t));
        if (!nb) return -1;
        b->buf = nb; b->cap = nc;
    }
    memcpy(b->buf + b->len, s, n * sizeof(int16_t));
    b->len += n;
    return 0;
}

int tts_synthesize_buf(const char *utf8_text, const tts_cfg_t *cfg, int16_t **pcm_out, size_t *samples_out) {
    tts_buf_t b = { NULL, 0, 0 };
    tts_synthesize_stream(utf8_text, cfg, tts_buf_cb, &b);
    if (!b.buf || b.len == 0) { free(b.buf); return -1; }
    *pcm_out = b.buf; *samples_out = b.len;
    return 0;
}

int tts_write_wav(const char *wav_path, const char *utf8_text, const tts_cfg_t *cfg) {
    int16_t *pcm = NULL; size_t n = 0;
    if (tts_synthesize_buf(utf8_text, cfg, &pcm, &n) != 0) return -1;
    uint32_t sr = (cfg && cfg->sample_rate >= 8000) ? cfg->sample_rate : 16000u;
    int rc = audio_write_wav(wav_path, pcm, n, sr, 1);
    free(pcm);
    return rc;
}
