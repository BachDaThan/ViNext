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
    if (!s || !cp || pos >= len) return 0;
    uint8_t b0 = (uint8_t)s[pos];
    if (b0 < 0x80u) { *cp = b0; return 1u; }
    if (b0 >= 0xc2u && b0 <= 0xdfu && pos + 1u < len) {
        uint8_t b1 = (uint8_t)s[pos + 1u];
        if ((b1 & 0xc0u) != 0x80u) return 0;
        *cp = ((uint32_t)(b0 & 0x1fu) << 6) | (uint32_t)(b1 & 0x3fu);
        return 2u;
    }
    if (b0 >= 0xe0u && b0 <= 0xefu && pos + 2u < len) {
        uint8_t b1 = (uint8_t)s[pos + 1u], b2 = (uint8_t)s[pos + 2u];
        if ((b1 & 0xc0u) != 0x80u || (b2 & 0xc0u) != 0x80u ||
            (b0 == 0xe0u && b1 < 0xa0u) || (b0 == 0xedu && b1 >= 0xa0u)) return 0;
        *cp = ((uint32_t)(b0 & 0x0fu) << 12) | ((uint32_t)(b1 & 0x3fu) << 6) | (uint32_t)(b2 & 0x3fu);
        return 3u;
    }
    if (b0 >= 0xf0u && b0 <= 0xf4u && pos + 3u < len) {
        uint8_t b1 = (uint8_t)s[pos + 1u], b2 = (uint8_t)s[pos + 2u], b3 = (uint8_t)s[pos + 3u];
        if ((b1 & 0xc0u) != 0x80u || (b2 & 0xc0u) != 0x80u || (b3 & 0xc0u) != 0x80u ||
            (b0 == 0xf0u && b1 < 0x90u) || (b0 == 0xf4u && b1 > 0x8fu)) return 0;
        *cp = ((uint32_t)(b0 & 0x07u) << 18) | ((uint32_t)(b1 & 0x3fu) << 12) |
              ((uint32_t)(b2 & 0x3fu) << 6) | (uint32_t)(b3 & 0x3fu);
        return 4u;
    }
    return 0;
}

static uint32_t to_lo_ascii(uint32_t cp) { return (cp >= 'A' && cp <= 'Z') ? cp + 32u : cp; }

static int append_mapped(ph_tok_t *out, size_t cap, size_t *count,
                         const ph_id_t *phones, size_t phone_count, uint8_t tone) {
    if (!out || !count || (!phones && phone_count != 0u) || phone_count > cap - *count) return -1;
    for (size_t i = 0; i < phone_count; i++) out[(*count)++] = (ph_tok_t){ phones[i], tone, 0 };
    return 0;
}

/* A compact script-to-phoneme approximation. It deliberately does not claim
 * language-level pronunciation; unknown characters are skipped safely. */
static size_t kana_phonemes(uint32_t cp, ph_id_t out[4]) {
    if (cp >= 0x30a1u && cp <= 0x30f6u) cp -= 0x60u; /* katakana -> hiragana */
    if (cp == 0x3063u) { out[0] = PH_T; return 1u; } /* small tsu */
    if (cp == 0x3093u) { out[0] = PH_NG; return 1u; }
    if (cp == 0x3094u) { out[0] = PH_V; out[1] = PH_UU; return 2u; }
    if (cp == 0x3095u) { out[0] = PH_K; out[1] = PH_AA; return 2u; }
    if (cp == 0x3096u) { out[0] = PH_K; out[1] = PH_EE; return 2u; }
    static const uint32_t vowel_cp[5] = { 0x3042u, 0x3044u, 0x3046u, 0x3048u, 0x304au };
    static const ph_id_t vowel_ph[5] = { PH_AA, PH_II, PH_UU, PH_EE, PH_OO };
    for (size_t i = 0; i < 5u; i++) {
        if (cp == vowel_cp[i] || cp == vowel_cp[i] + 1u) {
            out[0] = vowel_ph[i];
            return 1u;
        }
    }
    if (cp == 0x3083u || cp == 0x3085u || cp == 0x3087u) {
        out[0] = PH_Y;
        out[1] = cp == 0x3083u ? PH_AA : (cp == 0x3085u ? PH_UU : PH_OO);
        return 2u;
    }
    if (cp == 0x308fu || cp == 0x3090u || cp == 0x3091u || cp == 0x3092u) {
        out[0] = PH_W;
        out[1] = cp == 0x308fu ? PH_AA : (cp == 0x3090u ? PH_II : (cp == 0x3091u ? PH_EE : PH_OO));
        return 2u;
    }
    static const uint32_t rows[][5] = {
        {0x304b,0x304d,0x304f,0x3051,0x3053}, /* k */
        {0x304c,0x304e,0x3050,0x3052,0x3054}, /* g */
        {0x3055,0x3057,0x3059,0x305b,0x305d}, /* s */
        {0x3056,0x3058,0x305a,0x305c,0x305e}, /* z */
        {0x305f,0x3061,0x3064,0x3066,0x3068}, /* t */
        {0x3060,0x3062,0x3065,0x3067,0x3069}, /* d */
        {0x306a,0x306b,0x306c,0x306d,0x306e}, /* n */
        {0x306f,0x3072,0x3075,0x3078,0x307b}, /* h */
        {0x3070,0x3073,0x3076,0x3079,0x307c}, /* b */
        {0x3071,0x3074,0x3077,0x307a,0x307d}, /* p */
        {0x307e,0x307f,0x3080,0x3081,0x3082}, /* m */
        {0x3089,0x308a,0x308b,0x308c,0x308d}  /* r */
    };
    static const ph_id_t consonants[] = { PH_K,PH_G,PH_S,PH_Z,PH_T,PH_D,PH_N,PH_H,PH_B,PH_P,PH_M,PH_R };
    for (size_t row = 0; row < sizeof(rows) / sizeof(rows[0]); row++) {
        for (size_t col = 0; col < 5u; col++) {
            if (cp != rows[row][col]) continue;
            ph_id_t consonant = consonants[row];
            if (cp == 0x3057u) consonant = PH_SH; /* shi */
            else if (cp == 0x3058u || cp == 0x3062u) consonant = PH_CH;
            else if (cp == 0x3061u || cp == 0x3064u) consonant = PH_CH;
            else if (cp == 0x3075u) consonant = PH_F; /* fu */
            out[0] = consonant;
            out[1] = vowel_ph[col];
            return 2u;
        }
    }
    if (cp == 0x3084u || cp == 0x3086u || cp == 0x3088u) {
        out[0] = PH_Y;
        out[1] = cp == 0x3084u ? PH_AA : (cp == 0x3086u ? PH_UU : PH_OO);
        return 2u;
    }
    return 0u;
}

static size_t hangul_phonemes(uint32_t cp, ph_id_t out[4]) {
    if (cp < 0xac00u || cp > 0xd7a3u) return 0u;
    uint32_t syllable = cp - 0xac00u;
    uint32_t initial = syllable / 588u;
    uint32_t medial = (syllable % 588u) / 28u;
    uint32_t final = syllable % 28u;
    static const ph_id_t initials[19] = {
        PH_K,PH_K,PH_N,PH_D,PH_D,PH_L,PH_M,PH_B,PH_B,PH_S,
        PH_S,PH_SIL,PH_CH,PH_CH,PH_CH,PH_K,PH_T,PH_P,PH_H
    };
    static const ph_id_t medials[21] = {
        PH_AA,PH_EY,PH_AA,PH_EY,PH_UH,PH_EY,PH_UH,PH_EY,PH_OO,PH_OO,
        PH_OO,PH_OO,PH_OO,PH_UU,PH_UU,PH_UU,PH_UU,PH_UU,PH_UW,PH_II,PH_II
    };
    static const ph_id_t finals[28] = {
        PH_SIL,PH_K,PH_K,PH_K,PH_N,PH_N,PH_N,PH_T,PH_L,PH_K,
        PH_M,PH_B,PH_S,PH_T,PH_P,PH_L,PH_M,PH_P,PH_P,PH_T,
        PH_T,PH_NG,PH_T,PH_T,PH_K,PH_T,PH_P,PH_T
    };
    size_t n = 0;
    if (initial < 19u && initials[initial] != PH_SIL) out[n++] = initials[initial];
    if (medial < 21u) out[n++] = medials[medial];
    if (final != 0u && final < 28u) out[n++] = finals[final];
    return n;
}

static size_t cyrillic_phonemes(uint32_t cp, ph_id_t out[4]) {
    if (cp >= 0x0410u && cp <= 0x042fu) cp += 0x20u;
    else if (cp == 0x0401u) cp = 0x0451u;
    switch (cp) {
    case 0x0430u: out[0] = PH_AA; return 1u;
    case 0x0431u: out[0] = PH_B; return 1u;
    case 0x0432u: out[0] = PH_V; return 1u;
    case 0x0433u: out[0] = PH_G; return 1u;
    case 0x0434u: out[0] = PH_D; return 1u;
    case 0x0435u: case 0x044du: out[0] = PH_EE; return 1u;
    case 0x0451u: out[0] = PH_Y; out[1] = PH_OO; return 2u;
    case 0x0436u: out[0] = PH_SH; return 1u;
    case 0x0437u: out[0] = PH_Z; return 1u;
    case 0x0438u: out[0] = PH_II; return 1u;
    case 0x0439u: out[0] = PH_Y; return 1u;
    case 0x043au: out[0] = PH_K; return 1u;
    case 0x043bu: out[0] = PH_L; return 1u;
    case 0x043cu: out[0] = PH_M; return 1u;
    case 0x043du: out[0] = PH_N; return 1u;
    case 0x043eu: out[0] = PH_OO; return 1u;
    case 0x043fu: out[0] = PH_P; return 1u;
    case 0x0440u: out[0] = PH_R; return 1u;
    case 0x0441u: out[0] = PH_S; return 1u;
    case 0x0442u: out[0] = PH_T; return 1u;
    case 0x0443u: out[0] = PH_UU; return 1u;
    case 0x0444u: out[0] = PH_F; return 1u;
    case 0x0445u: out[0] = PH_KH; return 1u;
    case 0x0446u: out[0] = PH_T; out[1] = PH_S; return 2u;
    case 0x0447u: out[0] = PH_CH; return 1u;
    case 0x0448u: case 0x0449u: out[0] = PH_SH; return 1u;
    case 0x044bu: out[0] = PH_UW; return 1u;
    case 0x044c: case 0x044a: return 0u;
    case 0x044eu: out[0] = PH_Y; out[1] = PH_UU; return 2u;
    case 0x044fu: out[0] = PH_Y; out[1] = PH_AA; return 2u;
    default: return 0u;
    }
}

static size_t arabic_phonemes(uint32_t cp, ph_id_t out[4]) {
    ph_id_t ph;
    switch (cp) {
    case 0x0621u: ph = PH_H; break;
    case 0x0622u: case 0x0623u: case 0x0625u: case 0x0627u: case 0x0649u: ph = PH_AA; break;
    case 0x0624u: case 0x0648u: ph = PH_W; break;
    case 0x0626u: case 0x064au: ph = PH_Y; break;
    case 0x0628u: ph = PH_B; break;
    case 0x0629u: case 0x062au: ph = PH_T; break;
    case 0x062bu: ph = PH_S; break;
    case 0x062cu: ph = PH_CH; break;
    case 0x062du: case 0x0647u: ph = PH_H; break;
    case 0x062eu: ph = PH_KH; break;
    case 0x062fu: case 0x0630u: ph = PH_D; break;
    case 0x0631u: ph = PH_R; break;
    case 0x0632u: ph = PH_Z; break;
    case 0x0633u: ph = PH_S; break;
    case 0x0634u: ph = PH_SH; break;
    case 0x0635u: case 0x0636u: case 0x0637u: ph = PH_T; break;
    case 0x0638u: case 0x0639u: ph = PH_H; break;
    case 0x063au: ph = PH_G; break;
    case 0x0641u: ph = PH_F; break;
    case 0x0642u: case 0x0643u: ph = PH_K; break;
    case 0x0644u: ph = PH_L; break;
    case 0x0645u: ph = PH_M; break;
    case 0x0646u: ph = PH_N; break;
    case 0x064b: case 0x064e: ph = PH_AA; break;
    case 0x064c: case 0x064f: ph = PH_UU; break;
    case 0x064d: case 0x0650u: ph = PH_II; break;
    case 0x0652u: case 0x0651u: return 0u; /* sukun/shadda are modifiers */
    default: return 0u;
    }
    out[0] = ph;
    return 1u;
}

static size_t han_phonemes(uint32_t cp, int japanese_context, ph_id_t out[4], uint8_t *tone) {
    if (japanese_context) {
        switch (cp) {
        case 0x9858u: out[0]=PH_G; out[1]=PH_AA; out[2]=PH_N; return 3u; /* 願 */
        case 0x52a9u: out[0]=PH_T; out[1]=PH_AA; out[2]=PH_S; out[3]=PH_UU; return 4u; /* 助 */
        case 0x5143u: out[0]=PH_G; out[1]=PH_EE; out[2]=PH_N; return 3u; /* 元 */
        case 0x6c17u: out[0]=PH_K; out[1]=PH_II; return 2u; /* 気 */
        case 0x99c5u: out[0]=PH_EE; out[1]=PH_K; out[2]=PH_II; return 3u; /* 駅 */
        case 0x6c34u: out[0]=PH_M; out[1]=PH_II; out[2]=PH_Z; out[3]=PH_UU; return 4u; /* 水 */
        case 0x6b62u: out[0]=PH_T; out[1]=PH_OO; out[2]=PH_M; out[3]=PH_AA; return 4u; /* 止 */
        case 0x79c1u: out[0]=PH_W; out[1]=PH_AA; out[2]=PH_T; out[3]=PH_AA; return 4u; /* 私 */
        case 0x540du: out[0]=PH_N; out[1]=PH_AA; out[2]=PH_M; out[3]=PH_AA; return 4u; /* 名 */
        case 0x524du: out[0]=PH_M; out[1]=PH_AA; out[2]=PH_EE; return 3u; /* 前 */
        default: return 0u;
        }
    }
    typedef struct { uint32_t cp; ph_id_t consonant, vowel; uint8_t tone; } han_seed_t;
    static const han_seed_t common[] = {
        {0x4f60u,PH_N,PH_II,3},{0x597du,PH_H,PH_AW,3},{0x65e9u,PH_Z,PH_AW,3},
        {0x4e0au,PH_SH,PH_AA,4},{0x665au,PH_W,PH_AA,3},{0x8c22u,PH_SH,PH_EE,4},
        {0x8bf7u,PH_CH,PH_II,3},{0x518du,PH_Z,PH_AA,4},{0x89c1u,PH_CH,PH_EE,4},
        {0x662fu,PH_SH,PH_II,4},{0x4e0du,PH_B,PH_UU,4},{0x5e2eu,PH_B,PH_AA,1},
        {0x6211u,PH_W,PH_OO,3},{0x5417u,PH_M,PH_AA,0},{0x5f88u,PH_H,PH_EE,3},
        {0x6b22u,PH_H,PH_AA,1},{0x8fceu,PH_Y,PH_II,2},{0x660eu,PH_M,PH_II,2},
        {0x767du,PH_B,PH_AA,2},{0x8f66u,PH_CH,PH_EE,1},{0x7ad9u,PH_CH,PH_AA,4},
        {0x5728u,PH_Z,PH_AA,4},{0x54eau,PH_N,PH_AA,3},{0x91ccu,PH_L,PH_II,3},
        {0x5bf9u,PH_D,PH_UU,4},{0x8d77u,PH_CH,PH_II,3},{0x6c34u,PH_SH,PH_UU,3},
        {0x505cu,PH_T,PH_II,2},{0x6b62u,PH_CH,PH_II,3},{0x7684u,PH_D,PH_UH,0},
        {0x5b57u,PH_Z,PH_II,4},{0x540du,PH_M,PH_II,2}
    };
    for (size_t i = 0; i < sizeof(common) / sizeof(common[0]); i++) {
        if (common[i].cp == cp) {
            out[0] = common[i].consonant;
            out[1] = common[i].vowel;
            if (tone) *tone = common[i].tone;
            return 2u;
        }
    }
    return 0u;
}

static size_t text_to_phonemes(const char *text, ph_tok_t *out, size_t cap) {
    uint32_t cps[1024];
    size_t nc = 0, pos = 0, len = strlen(text);
    if (!text || !out || cap == 0u || len > 4096u) return 0u;
    while (pos < len) {
        if (nc >= sizeof(cps) / sizeof(cps[0])) return 0u;
        size_t step = utf8_next(text, pos, len, &cps[nc]);
        if (step == 0u) return 0u;
        pos += step;
        nc++;
    }
    int has_kana = 0;
    for (size_t i = 0; i < nc; i++) {
        if ((cps[i] >= 0x3040u && cps[i] <= 0x30ffu) ||
            (cps[i] >= 0x31f0u && cps[i] <= 0x31ffu)) { has_kana = 1; break; }
    }

    size_t n = 0, word_start = 0;
    uint8_t word_tone = 0;
    for (size_t i = 0; i < nc && n < cap; ) {
        uint32_t c = cps[i];
        uint32_t cl = to_lo_ascii(c);
        uint32_t c2 = (i + 1u < nc) ? to_lo_ascii(cps[i + 1u]) : 0u;
        uint32_t c3 = (i + 2u < nc) ? to_lo_ascii(cps[i + 2u]) : 0u;
        if (c == '.' || c == '!' || c == '?' || c == '\n' || c == 0x3002u || c == 0xff01u || c == 0xff1fu) {
            if (c == '?' || c == 0xff1fu) for (size_t k = word_start; k < n; k++) out[k].is_question = 1u;
            out[n++] = (ph_tok_t){ PH_SIL, 0, 0 };
            word_start = n; word_tone = 0; i++; continue;
        }
        if (c == ',' || c == ';' || c == ':' || c == ' ' || c == '\t' || c == 0x3001u || c == 0x3000u) {
            if (c != ' ' && c != '\t' && c != 0x3000u) out[n++] = (ph_tok_t){ PH_SH_PAUSE, 0, 0 };
            else if (n > 0u && out[n - 1u].ph != PH_SIL && out[n - 1u].ph != PH_SH_PAUSE) {
                for (size_t k = word_start; k < n; k++) if (PH_TAB[out[k].ph].is_vowel) out[k].tone = word_tone;
            }
            word_start = n; word_tone = 0; i++; continue;
        }
        if (c == 0x30fcu && n > 0u && PH_TAB[out[n - 1u].ph].is_vowel) {
            ph_id_t repeated = out[n - 1u].ph;
            out[n++] = (ph_tok_t){ repeated, word_tone, 0 };
            i++; continue;
        }
        if (c == 0x0110u || c == 0x0111u) { out[n++] = (ph_tok_t){ PH_D, 0, 0 }; i++; continue; }
        ph_id_t vph; uint8_t vt = 0;
        if (map_vi_vowel(c, &vph, &vt)) {
            if (vt != 0u) word_tone = vt;
            out[n++] = (ph_tok_t){ vph, word_tone, 0 };
            for (size_t k = word_start; k < n; k++) if (PH_TAB[out[k].ph].is_vowel) out[k].tone = word_tone;
            i++; continue;
        }
        ph_id_t mapped[4];
        size_t mapped_count = 0;
        uint8_t mapped_tone = 0;
        if ((c >= 0x3040u && c <= 0x30ffu) || (c >= 0x31f0u && c <= 0x31ffu)) {
            if (c == 0x30fcu) { i++; continue; }
            mapped_count = kana_phonemes(c, mapped);
            if ((c == 0x3083u || c == 0x3085u || c == 0x3087u ||
                 c == 0x30e3u || c == 0x30e5u || c == 0x30e7u) &&
                n > word_start && PH_TAB[out[n - 1u].ph].is_vowel) n--;
        } else if (c >= 0xac00u && c <= 0xd7a3u) {
            mapped_count = hangul_phonemes(c, mapped);
        } else if ((c >= 0x0400u && c <= 0x052fu)) {
            mapped_count = cyrillic_phonemes(c, mapped);
        } else if ((c >= 0x0600u && c <= 0x06ffu) ||
                   (c >= 0x0750u && c <= 0x077fu) || (c >= 0x08a0u && c <= 0x08ffu)) {
            mapped_count = arabic_phonemes(c, mapped);
        } else if ((c >= 0x3400u && c <= 0x4dbfu) || (c >= 0x4e00u && c <= 0x9fffu) ||
                   (c >= 0xf900u && c <= 0xfaffu) || (c >= 0x20000u && c <= 0x2fa1fu)) {
            mapped_count = han_phonemes(c, has_kana, mapped, &mapped_tone);
        }
        if (mapped_count > 0u) {
            if (append_mapped(out, cap, &n, mapped, mapped_count, mapped_tone) != 0) return 0u;
            if (mapped_tone != 0u) word_tone = mapped_tone;
            i++; continue;
        }
        /* Accented Spanish/Latin n, cedilla and combining marks get bounded fallbacks. */
        if (c == 0x00f1u || c == 0x00d1u) {
            mapped[0] = PH_N; mapped[1] = PH_Y; mapped_count = 2u;
        } else if (c == 0x00e7u || c == 0x00c7u) {
            mapped[0] = PH_S; mapped_count = 1u;
        } else if (c >= 0x0300u && c <= 0x036fu) {
            i++; continue;
        }
        if (mapped_count > 0u) {
            if (append_mapped(out, cap, &n, mapped, mapped_count, 0u) != 0) return 0u;
            i++; continue;
        }
        /* Trigraphs & digraphs for Latin text. */
        if (cl == 'n' && c2 == 'g' && c3 == 'h') { out[n++] = (ph_tok_t){ PH_NG, 0, 0 }; i += 3u; continue; }
        if (cl == 'n' && (c2 == 'g' || c2 == 'h')) { out[n++] = (ph_tok_t){ PH_NG, 0, 0 }; i += 2u; continue; }
        if (cl == 'c' && c2 == 'h') { out[n++] = (ph_tok_t){ PH_CH, 0, 0 }; i += 2u; continue; }
        if (cl == 't' && c2 == 'r') { out[n++] = (ph_tok_t){ PH_CH, 0, 0 }; i += 2u; continue; }
        if (cl == 't' && c2 == 'h') { out[n++] = (ph_tok_t){ PH_T, 0, 0 }; i += 2u; continue; }
        if (cl == 'p' && c2 == 'h') { out[n++] = (ph_tok_t){ PH_F, 0, 0 }; i += 2u; continue; }
        if (cl == 'k' && c2 == 'h') { out[n++] = (ph_tok_t){ PH_KH, 0, 0 }; i += 2u; continue; }
        if (cl == 'g' && c2 == 'h') { out[n++] = (ph_tok_t){ PH_G, 0, 0 }; i += 2u; continue; }
        if (cl == 'g' && c2 == 'i') { out[n++] = (ph_tok_t){ PH_Z, 0, 0 }; i += 2u; continue; }
        if (cl == 'q' && c2 == 'u') { out[n++] = (ph_tok_t){ PH_K, 0, 0 }; if (n < cap) out[n++] = (ph_tok_t){ PH_W, 0, 0 }; i += 2u; continue; }
        if (cl == 's' && c2 == 'h') { out[n++] = (ph_tok_t){ PH_SH, 0, 0 }; i += 2u; continue; }

        ph_id_t ph = PH_SH_PAUSE;
        int ok = 1;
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
    if (!cfg) return;
    cfg->sample_rate = 16000;
    cfg->base_f0_hz = 138.0f;
    cfg->speed = 1.0f;
    cfg->volume = 0.82f;
    cfg->formant_scale = 1.0f;
    cfg->breathiness = 0.015f;
    cfg->emotion_contour = 0.35f; /* expressive narrator default */
    cfg->pause_comma_ms = 95;
    cfg->pause_sentence_ms = 240;
    cfg->breath_pause_ms = 0;
    cfg->role = TTS_ROLE_NARRATOR;
}

int tts_cfg_set_role(tts_cfg_t *cfg, tts_voice_role_t role,
                     const tts_cfg_t *character_cfg) {
    if (!cfg || role < TTS_ROLE_NARRATOR || role > TTS_ROLE_SYSTEM_NOTIFICATION) return -1;
    if (role == TTS_ROLE_INTERNAL_THOUGHT && character_cfg) *cfg = *character_cfg;
    else if (role == TTS_ROLE_SYSTEM_NOTIFICATION) tts_default_cfg(cfg);
    cfg->role = role;
    switch (role) {
    case TTS_ROLE_NARRATOR:
        cfg->speed *= 0.96f;
        cfg->formant_scale *= 1.015f;
        if (!isfinite(cfg->emotion_contour) || fabsf(cfg->emotion_contour) < 0.15f)
            cfg->emotion_contour = 0.42f;
        break;
    case TTS_ROLE_INTERNAL_THOUGHT:
        /* Keep the character's pitch/formants/persona; only lower projection and
         * soften phrasing. The Launcher adds a short, bounded light reverb. */
        cfg->volume *= 0.76f;
        cfg->speed *= 0.97f;
        cfg->emotion_contour *= 0.68f;
        cfg->breathiness *= 0.82f;
        break;
    case TTS_ROLE_OFFSCREEN_DIALOGUE:
        /* This role identifies the route only; external original PCM is copied
         * through the HDC identity path and is never text-to-speech synthesized. */
        break;
    case TTS_ROLE_SYSTEM_NOTIFICATION:
        cfg->base_f0_hz = 218.0f;
        cfg->speed = 1.10f;
        cfg->volume = 0.70f;
        cfg->formant_scale = 0.92f;
        cfg->breathiness = 0.0f;
        cfg->emotion_contour = 0.10f;
        cfg->pause_comma_ms = 45;
        cfg->pause_sentence_ms = 115;
        cfg->breath_pause_ms = 0;
        break;
    }
    return 0;
}

static float lerpf(float a, float b, float t) { return a + (b - a) * t; }

size_t tts_synthesize_stream(const char *utf8_text, const tts_cfg_t *cfg_in, tts_pcm_cb on_pcm, void *ctx) {
    if (!utf8_text) return 0;
    tts_cfg_t cfg;
    if (cfg_in) cfg = *cfg_in; else tts_default_cfg(&cfg);
    if (cfg.role < TTS_ROLE_NARRATOR || cfg.role > TTS_ROLE_SYSTEM_NOTIFICATION)
        cfg.role = TTS_ROLE_NARRATOR;
    if (cfg.role == TTS_ROLE_OFFSCREEN_DIALOGUE) return 0; /* preserve original PCM instead */
    if (cfg.sample_rate < 8000u || cfg.sample_rate > 48000u) cfg.sample_rate = 16000u;
    if (!isfinite(cfg.base_f0_hz) || cfg.base_f0_hz < 60.0f || cfg.base_f0_hz > 500.0f) cfg.base_f0_hz = 138.0f;
    if (!isfinite(cfg.speed) || cfg.speed < 0.4f || cfg.speed > 3.0f) cfg.speed = 1.0f;
    if (!isfinite(cfg.volume) || cfg.volume <= 0.0f || cfg.volume > 1.0f) cfg.volume = 0.82f;
    if (!isfinite(cfg.formant_scale) || cfg.formant_scale <= 0.0f) cfg.formant_scale = 1.0f;
    if (cfg.formant_scale < 0.90f) cfg.formant_scale = 0.90f;
    if (cfg.formant_scale > 1.10f) cfg.formant_scale = 1.10f;
    if (!isfinite(cfg.breathiness)) cfg.breathiness = 0.015f;
    if (cfg.breathiness < 0.0f) cfg.breathiness = 0.0f;
    if (cfg.breathiness > 0.15f) cfg.breathiness = 0.15f;
    if (!isfinite(cfg.emotion_contour)) cfg.emotion_contour = 0.0f;
    if (cfg.emotion_contour < -1.0f) cfg.emotion_contour = -1.0f;
    if (cfg.emotion_contour > 1.0f) cfg.emotion_contour = 1.0f;
    if (cfg.pause_comma_ms == 0u) cfg.pause_comma_ms = 95u;
    if (cfg.pause_sentence_ms == 0u) cfg.pause_sentence_ms = 240u;
    if (cfg.pause_comma_ms > 2000u) cfg.pause_comma_ms = 2000u;
    if (cfg.pause_sentence_ms > 2000u) cfg.pause_sentence_ms = 2000u;
    if (cfg.breath_pause_ms > 1000u) cfg.breath_pause_ms = 1000u;
    if (strlen(utf8_text) > 4096u) return 0;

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
        float base_duration = cur->dur_ms;
        if (toks[i].ph == PH_SH_PAUSE) base_duration = (float)cfg.pause_comma_ms;
        else if (toks[i].ph == PH_SIL) base_duration = (float)cfg.pause_sentence_ms + (float)cfg.breath_pause_ms;
        float dur_ms = base_duration / cfg.speed;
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

            f1 *= cfg.formant_scale;
            f2 *= cfg.formant_scale;
            f3 *= cfg.formant_scale;
            float contour = 1.0f + cfg.emotion_contour * 0.06f * (2.0f * u - 1.0f);
            float f0 = cfg.base_f0_hz * (cur->is_vowel ? tone_f0_mul(toks[i].tone, u, toks[i].is_question) : 1.0f) * contour;
            phase += f0 / sr;
            if (phase >= 1.0f) phase -= 1.0f;
            /* Rosenberg glottal pulse (rich harmonics, soft closure) */
            float glot = 0.0f;
            if (phase < 0.40f) glot = 0.5f * (1.0f - cosf((float)M_PI * phase / 0.40f));
            else if (phase < 0.56f) glot = cosf((float)M_PI * (phase - 0.40f) / 0.32f);
            /* LFSR white noise */
            lfsr ^= lfsr << 13; lfsr ^= lfsr >> 17; lfsr ^= lfsr << 5;
            float noise = ((float)(int32_t)lfsr / 2147483648.0f);

            float aspiration = cur->is_vowel ? cfg.breathiness : 0.0f;
            float exc = (cur->voiced * glot + (cur->noise + aspiration) * noise) * env;
            float y = cur->a1 * res2_step(&r1, exc, f1, b1, sr)
                    + cur->a2 * res2_step(&r2, exc, f2, b2, sr)
                    + cur->a3 * res2_step(&r3, exc, f3, b3, sr);
            float emotional_gain = 1.0f + cfg.emotion_contour * 0.05f * sinf((float)M_PI * u);
            float sample = tanhf(y * 1.45f) * cfg.volume * emotional_gain;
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

typedef struct { int16_t *buf; size_t len, cap; int failed; } tts_buf_t;
static int tts_buf_cb(const int16_t *s, size_t n, void *ctx) {
    tts_buf_t *b = (tts_buf_t *)ctx;
    if (!b || n > SIZE_MAX - b->len || b->len + n > SIZE_MAX / sizeof(int16_t)) {
        if (b) b->failed = 1;
        return -1;
    }
    if (b->len + n > b->cap) {
        size_t need = b->len + n;
        size_t nc = b->cap ? b->cap : 16384u;
        while (nc < need) {
            if (nc > SIZE_MAX / 2u) { nc = need; break; }
            nc *= 2u;
        }
        int16_t *nb = (int16_t *)realloc(b->buf, nc * sizeof(int16_t));
        if (!nb) { b->failed = 1; return -1; }
        b->buf = nb; b->cap = nc;
    }
    memcpy(b->buf + b->len, s, n * sizeof(int16_t));
    b->len += n;
    return 0;
}

int tts_synthesize_buf(const char *utf8_text, const tts_cfg_t *cfg, int16_t **pcm_out, size_t *samples_out) {
    if (!utf8_text || !pcm_out || !samples_out) return -1;
    *pcm_out = NULL;
    *samples_out = 0;
    tts_buf_t b = { NULL, 0, 0, 0 };
    (void)tts_synthesize_stream(utf8_text, cfg, tts_buf_cb, &b);
    if (b.failed || !b.buf || b.len == 0) { free(b.buf); return -1; }
    *pcm_out = b.buf; *samples_out = b.len;
    return 0;
}

int tts_write_wav(const char *wav_path, const char *utf8_text, const tts_cfg_t *cfg) {
    if (!wav_path || !utf8_text) return -1;
    int16_t *pcm = NULL; size_t n = 0;
    if (tts_synthesize_buf(utf8_text, cfg, &pcm, &n) != 0) return -1;
    uint32_t sr = (cfg && cfg->sample_rate >= 8000u && cfg->sample_rate <= 48000u) ? cfg->sample_rate : 16000u;
    int rc = audio_write_wav(wav_path, pcm, n, sr, 1);
    free(pcm);
    return rc;
}
