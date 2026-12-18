#include "phantom_reality.h"
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static const uint8_t LANG_VI_SEED[] =
    "VNIPA1|vi|tones=ngang,huyen,sac,hoi,nga,nang|vowels=a,aw,uh,e,ey,i,o,oh,er,u,uw|"
    "cues=xin,chao,ban,toi,khong,cam,on,viet,nam,nguoi|latin=extended";
static const uint8_t LANG_EN_SEED[] =
    "VNIPA1|en|stress=primary,secondary|vowels=i,ee,ae,a,uh,oo,u,er|"
    "cues=the,and,you,are,is,this,with,for,hello,thanks|latin=basic";
static const uint8_t LANG_JA_SEED[] =
    "VNIPA1|ja|mora=CV,N|scripts=hiragana,katakana,kanji|"
    "cues=こんにちは,ありがとう,です,ます,はい,いいえ|pitch=lexical";
static const uint8_t LANG_KO_SEED[] =
    "VNIPA1|ko|syllable=L+V+T|scripts=hangul,jamo|"
    "cues=안녕하세요,감사합니다,네,아니요,사랑해요|pitch=phrase";
static const uint8_t LANG_ZH_SEED[] =
    "VNIPA1|zh|tones=1,2,3,4,5|scripts=han|"
    "cues=你好,谢谢,是,不是,请,再见|syllable=character";
static const uint8_t LANG_AR_SEED[] =
    "VNIPA1|ar|scripts=arabic|phonemes=emphatic,uvular,pharyngeal,long-vowel|"
    "cues=مرحبا,شكرا,نعم,لا,من فضلك,مع السلامة|direction=rtl";
static const uint8_t LANG_RU_SEED[] =
    "VNIPA1|ru|scripts=cyrillic|phonemes=palatalized,hard-sign,soft-sign|"
    "cues=привет,спасибо,да,нет,пожалуйста,до свидания|stress=lexical";
static const uint8_t LANG_ES_SEED[] =
    "VNIPA1|es|scripts=latin|phonemes=ny,rr,ll,theta-or-s|"
    "cues=hola,gracias,si,no,por favor,buenos dias,hasta luego|stress=lexical";

static const uint8_t *const LANG_SEEDS[VN_LANGUAGE_COUNT] = {
    LANG_VI_SEED, LANG_EN_SEED, LANG_JA_SEED, LANG_KO_SEED,
    LANG_ZH_SEED, LANG_AR_SEED, LANG_RU_SEED, LANG_ES_SEED
};
static const uint32_t LANG_SEED_SIZES[VN_LANGUAGE_COUNT] = {
    (uint32_t)(sizeof(LANG_VI_SEED) - 1u), (uint32_t)(sizeof(LANG_EN_SEED) - 1u),
    (uint32_t)(sizeof(LANG_JA_SEED) - 1u), (uint32_t)(sizeof(LANG_KO_SEED) - 1u),
    (uint32_t)(sizeof(LANG_ZH_SEED) - 1u), (uint32_t)(sizeof(LANG_AR_SEED) - 1u),
    (uint32_t)(sizeof(LANG_RU_SEED) - 1u), (uint32_t)(sizeof(LANG_ES_SEED) - 1u)
};
static const char *const LANG_KEYS[VN_LANGUAGE_COUNT] = {
    "lang/vi", "lang/en", "lang/ja", "lang/ko",
    "lang/zh", "lang/ar", "lang/ru", "lang/es"
};

static int language_valid(vn_language_t language) {
    return (unsigned)language < VN_LANGUAGE_COUNT;
}

size_t vn_language_seed_size(vn_language_t language) {
    return language_valid(language) ? (size_t)LANG_SEED_SIZES[(unsigned)language] : 0u;
}

int vn_language_seed_install(kpgr_t *pager) {
    if (!pager || !pager->ram_pool || pager->ram_cap == 0 ||
        pager->ram_cap > VN_LANGUAGE_RESIDENT_RAM_CAP || pager->slot_size == 0 ||
        pager->slot_size > VN_LANGUAGE_RESIDENT_RAM_CAP) return -1;
    for (unsigned i = 0; i < VN_LANGUAGE_COUNT; i++) {
        uint32_t len = LANG_SEED_SIZES[i];
        if (len > VN_LANGUAGE_SEED_MAX_BYTES || len > KPGR_MAX_SEED_SZ || len > pager->slot_size) return -2;
        uint32_t resident_len = 0;
        if (kpgr_fetch(pager, LANG_KEYS[i], &resident_len) != NULL) continue;
        if (kpgr_put(pager, LANG_KEYS[i], "compact IPA phoneme routing seed",
                     LANG_SEEDS[i], len, NULL, NULL) != 0) return -3;
    }
    return 0;
}

const uint8_t *vn_language_seed_fetch(kpgr_t *pager, vn_language_t language,
                                      uint32_t *length_out) {
    if (length_out) *length_out = 0;
    if (!pager || !language_valid(language) || !pager->ram_pool ||
        pager->ram_cap == 0 || pager->ram_cap > VN_LANGUAGE_RESIDENT_RAM_CAP ||
        pager->slot_size == 0 || pager->slot_size > VN_LANGUAGE_RESIDENT_RAM_CAP) return NULL;
    uint32_t len = 0;
    const uint8_t *seed = kpgr_fetch(pager, LANG_KEYS[(unsigned)language], &len);
    if (!seed) {
        uint32_t raw_len = LANG_SEED_SIZES[(unsigned)language];
        if (raw_len > VN_LANGUAGE_SEED_MAX_BYTES || raw_len > pager->slot_size ||
            kpgr_put(pager, LANG_KEYS[(unsigned)language], "compact IPA phoneme routing seed",
                     LANG_SEEDS[(unsigned)language], raw_len, NULL, NULL) != 0) return NULL;
        seed = kpgr_fetch(pager, LANG_KEYS[(unsigned)language], &len);
    }
    if (!seed || len > VN_LANGUAGE_SEED_MAX_BYTES || len > VN_LANGUAGE_RESIDENT_RAM_CAP) return NULL;
    if (length_out) *length_out = len;
    return seed;
}

static int utf8_next(const unsigned char *s, size_t len, size_t *pos, uint32_t *cp) {
    if (!s || !pos || !cp || *pos >= len) return -1;
    size_t i = *pos;
    uint8_t b0 = s[i];
    if (b0 < 0x80u) { *cp = b0; *pos = i + 1u; return 0; }
    if (b0 >= 0xc2u && b0 <= 0xdfu && i + 1u < len) {
        uint8_t b1 = s[i + 1u];
        if ((b1 & 0xc0u) != 0x80u) return -1;
        *cp = ((uint32_t)(b0 & 0x1fu) << 6) | (uint32_t)(b1 & 0x3fu);
        *pos = i + 2u; return 0;
    }
    if (b0 >= 0xe0u && b0 <= 0xefu && i + 2u < len) {
        uint8_t b1 = s[i + 1u], b2 = s[i + 2u];
        if ((b1 & 0xc0u) != 0x80u || (b2 & 0xc0u) != 0x80u ||
            (b0 == 0xe0u && b1 < 0xa0u) || (b0 == 0xedu && b1 >= 0xa0u)) return -1;
        *cp = ((uint32_t)(b0 & 0x0fu) << 12) | ((uint32_t)(b1 & 0x3fu) << 6) | (uint32_t)(b2 & 0x3fu);
        *pos = i + 3u; return 0;
    }
    if (b0 >= 0xf0u && b0 <= 0xf4u && i + 3u < len) {
        uint8_t b1 = s[i + 1u], b2 = s[i + 2u], b3 = s[i + 3u];
        if ((b1 & 0xc0u) != 0x80u || (b2 & 0xc0u) != 0x80u || (b3 & 0xc0u) != 0x80u ||
            (b0 == 0xf0u && b1 < 0x90u) || (b0 == 0xf4u && b1 > 0x8fu)) return -1;
        *cp = ((uint32_t)(b0 & 0x07u) << 18) | ((uint32_t)(b1 & 0x3fu) << 12) |
              ((uint32_t)(b2 & 0x3fu) << 6) | (uint32_t)(b3 & 0x3fu);
        *pos = i + 4u; return 0;
    }
    return -1;
}

static uint64_t mix64(uint64_t x) {
    x ^= x >> 30; x *= 0xbf58476d1ce4e5b9ULL;
    x ^= x >> 27; x *= 0x94d049bb133111ebULL;
    return x ^ (x >> 31);
}

static uint32_t latin_phone(uint32_t cp) {
    if (cp >= 'A' && cp <= 'Z') cp += 'a' - 'A';
    if (cp >= 'a' && cp <= 'z') {
        static const uint8_t phone_class[26] = {
            1, 7, 8, 9, 2, 10, 11, 12, 3, 13, 14, 15, 16,
            17, 4, 18, 19, 20, 21, 22, 5, 23, 24, 25, 6, 26
        };
        return phone_class[cp - 'a'];
    }
    if (cp == 0x00f1u || cp == 0x00d1u) return 0x107u;
    if (cp == 0x0111u || cp == 0x0110u) return 9u;
    if (cp == 0x00e6u || cp == 0x00c6u) return 0x102u;
    if (cp == 0x0153u || cp == 0x0152u) return 0x104u;
    /* Precomposed Vietnamese and common accented vowels retain a tone feature. */
    if ((cp >= 0x1ea0u && cp <= 0x1ef9u) || cp == 0x0102u || cp == 0x0103u ||
        cp == 0x00e0u || cp == 0x00e1u || cp == 0x00e2u || cp == 0x00e3u ||
        cp == 0x00e8u || cp == 0x00e9u || cp == 0x00eau || cp == 0x00ecu ||
        cp == 0x00edu || cp == 0x00f2u || cp == 0x00f3u || cp == 0x00f4u ||
        cp == 0x00f5u || cp == 0x00f9u || cp == 0x00fau || cp == 0x01a1u ||
        cp == 0x01b0u) {
        uint32_t base = 1u;
        if (cp == 0x0102u || cp == 0x0103u || (cp >= 0x1ea0u && cp <= 0x1eb7u) || cp == 0x00e0u || cp == 0x00e1u || cp == 0x00e2u || cp == 0x00e3u) base = 1u;
        else if ((cp >= 0x1eb8u && cp <= 0x1ec7u) || cp == 0x00e8u || cp == 0x00e9u || cp == 0x00eau) base = 2u;
        else if ((cp >= 0x1ec8u && cp <= 0x1edbu) || cp == 0x00ecu || cp == 0x00edu) base = 3u;
        else if ((cp >= 0x1edcu && cp <= 0x1ee3u) || cp == 0x00f2u || cp == 0x00f3u || cp == 0x00f4u || cp == 0x00f5u || cp == 0x01a1u) base = 4u;
        else if ((cp >= 0x1ee4u && cp <= 0x1ef1u) || cp == 0x00f9u || cp == 0x00fau || cp == 0x01b0u) base = 5u;
        else base = 6u;
        uint32_t tone = cp % 6u;
        return 0x200u | (base << 3) | tone;
    }
    return 0x500u | (cp & 0x3ffu);
}

static uint32_t kana_phone(uint32_t cp) {
    if (cp >= 0x30a1u && cp <= 0x30f6u) cp -= 0x60u;
    if (cp == 0x309bu || cp == 0x309cu) return 0x700u | (cp & 0xffu);
    if (cp == 0x3063u) return 0x730u; /* small tsu */
    if (cp == 0x3093u) return 0x731u; /* n */
    static const char *const rows[10] = {
        "あいうえお", "かきくけこ", "さしすせそ", "たちつてと", "なにぬねの",
        "はひふへほ", "まみむめも", "や ゆ よ", "らりるれろ", "わ ゐ ゑ を"
    };
    /* Common kana are emitted as a stable mora token derived from their table position. */
    for (unsigned r = 0; r < 10u; r++) {
        size_t pos = 0;
        while (rows[r][pos]) {
            uint32_t row_cp;
            size_t p = pos;
            if (utf8_next((const unsigned char *)rows[r], strlen(rows[r]), &p, &row_cp) != 0) break;
            if (row_cp == cp) return 0x740u + r * 8u + (uint32_t)(pos / (row_cp < 0x80u ? 1u : 3u));
            pos = p;
        }
    }
    return 0x780u | (cp & 0x7fu);
}

static uint32_t phone_tokens(uint32_t cp, uint32_t out[3]) {
    if (cp < 0x80u || (cp >= 0x00c0u && cp <= 0x024fu) ||
        (cp >= 0x1e00u && cp <= 0x1effu)) {
        out[0] = latin_phone(cp);
        return 1u;
    }
    if ((cp >= 0x3040u && cp <= 0x30ffu) || (cp >= 0x31f0u && cp <= 0x31ffu)) {
        out[0] = kana_phone(cp);
        return 1u;
    }
    if (cp >= 0xac00u && cp <= 0xd7a3u) {
        uint32_t s = cp - 0xac00u;
        out[0] = 0x1000u + s / 588u;
        out[1] = 0x1100u + (s % 588u) / 28u;
        uint32_t t = s % 28u;
        if (t != 0u) { out[2] = 0x1200u + t; return 3u; }
        return 2u;
    }
    if (cp >= 0x0400u && cp <= 0x052fu) {
        static const char cyr_to_lat[] = "abvgdeezijklmnoprstufhccy";
        uint32_t idx = cp <= 0x044fu ? cp - 0x0430u : cp - 0x0450u;
        if (idx < sizeof(cyr_to_lat) - 1u) out[0] = latin_phone((uint32_t)cyr_to_lat[idx]);
        else out[0] = 0x1300u | (cp & 0xffu);
        return 1u;
    }
    if ((cp >= 0x0600u && cp <= 0x06ffu) || (cp >= 0x0750u && cp <= 0x077fu) ||
        (cp >= 0x08a0u && cp <= 0x08ffu)) {
        static const uint16_t arabic_base[] = {
            0x0621,0x0622,0x0623,0x0624,0x0625,0x0626,0x0627,0x0628,0x0629,0x062a,
            0x062b,0x062c,0x062d,0x062e,0x062f,0x0630,0x0631,0x0632,0x0633,0x0634,
            0x0635,0x0636,0x0637,0x0638,0x0639,0x063a,0x0641,0x0642,0x0643,0x0644,
            0x0645,0x0646,0x0647,0x0648,0x0649,0x064a
        };
        for (size_t i = 0; i < sizeof(arabic_base) / sizeof(arabic_base[0]); i++) {
            if (cp == arabic_base[i]) { out[0] = 0x1400u + (uint32_t)i; return 1u; }
        }
        out[0] = 0x1480u | (cp & 0x7fu);
        return 1u;
    }
    /* Han ideographs and uncommon scripts remain deterministic syllable tokens. */
    out[0] = 0x2000u | (cp & 0x1fffu);
    return 1u;
}

static void fingerprint_add(int16_t accum[256], uint64_t h) {
    for (unsigned k = 0; k < 4u; k++) {
        h = mix64(h + 0x9e3779b97f4a7c15ULL + (uint64_t)k);
        unsigned bit = (unsigned)(h & 255u);
        int16_t delta = (h & 0x100u) ? 1 : -1;
        if (accum[bit] < 30000 && delta > 0) accum[bit]++;
        else if (accum[bit] > -30000 && delta < 0) accum[bit]--;
    }
}

int vn_ipa_fingerprint_utf8(const char *utf8_text, uint64_t fingerprint_out[4]) {
    if (!utf8_text || !fingerprint_out) return -1;
    size_t len = strlen(utf8_text);
    if (len > 4096u) return -2;
    int16_t accum[256] = { 0 };
    uint32_t prev1 = 0, prev2 = 0;
    size_t count = 0, pos = 0;
    while (pos < len) {
        uint32_t cp, tokens[3];
        if (utf8_next((const unsigned char *)utf8_text, len, &pos, &cp) != 0) return -3;
        uint32_t n = phone_tokens(cp, tokens);
        for (uint32_t j = 0; j < n; j++) {
            uint32_t t = tokens[j];
            fingerprint_add(accum, mix64((uint64_t)t ^ 0x554e494752414dULL));
            if (count >= 1u) {
                uint64_t bi = ((uint64_t)prev1 << 32) | (uint64_t)t;
                fingerprint_add(accum, mix64(bi ^ 0x42494752414dULL));
            }
            if (count >= 2u) {
                uint64_t tri = ((uint64_t)prev2 << 42) ^ ((uint64_t)prev1 << 21) ^ (uint64_t)t;
                fingerprint_add(accum, mix64(tri ^ 0x5452494752414dULL));
            }
            prev2 = prev1;
            prev1 = t;
            count++;
        }
    }
    memset(fingerprint_out, 0, 4u * sizeof(fingerprint_out[0]));
    if (count == 0u) return 0;
    for (unsigned bit = 0; bit < 256u; bit++) {
        if (accum[bit] >= 0) fingerprint_out[bit / 64u] |= 1ULL << (bit % 64u);
    }
    return 0;
}

static int is_han(uint32_t cp) {
    return (cp >= 0x3400u && cp <= 0x4dbfu) || (cp >= 0x4e00u && cp <= 0x9fffu) ||
           (cp >= 0xf900u && cp <= 0xfaffu) || (cp >= 0x20000u && cp <= 0x2fa1fu);
}

static int is_kana(uint32_t cp) {
    return (cp >= 0x3040u && cp <= 0x30ffu) || (cp >= 0x31f0u && cp <= 0x31ffu);
}

static int is_hangul(uint32_t cp) {
    return (cp >= 0xac00u && cp <= 0xd7afu) || (cp >= 0x1100u && cp <= 0x11ffu) ||
           (cp >= 0x3130u && cp <= 0x318fu);
}

static int is_arabic(uint32_t cp) {
    return (cp >= 0x0600u && cp <= 0x06ffu) || (cp >= 0x0750u && cp <= 0x077fu) ||
           (cp >= 0x08a0u && cp <= 0x08ffu) || (cp >= 0xfb50u && cp <= 0xfdffu) ||
           (cp >= 0xfe70u && cp <= 0xfeffu);
}

static int is_cyrillic(uint32_t cp) {
    return cp >= 0x0400u && cp <= 0x052fu;
}

static int is_vietnamese_specific(uint32_t cp) {
    return (cp >= 0x1ea0u && cp <= 0x1ef9u) || cp == 0x0102u || cp == 0x0103u ||
           cp == 0x0110u || cp == 0x0111u || cp == 0x0128u || cp == 0x0129u ||
           cp == 0x0168u || cp == 0x0169u || cp == 0x01a0u || cp == 0x01a1u ||
           cp == 0x01afu || cp == 0x01b0u;
}

static void lower_ascii_word(char *word) {
    for (size_t i = 0; word[i]; i++) {
        unsigned char c = (unsigned char)word[i];
        if (c >= 'A' && c <= 'Z') word[i] = (char)(c + ('a' - 'A'));
    }
}

static void lower_utf8_phrase(char *text) {
    size_t n = strlen(text);
    for (size_t i = 0; i < n; i++) {
        unsigned char a = (unsigned char)text[i];
        unsigned char b = i + 1u < n ? (unsigned char)text[i + 1u] : 0u;
        if (a == 0xc3u && ((b >= 0x80u && b <= 0x96u) || (b >= 0x98u && b <= 0x9eu))) {
            text[i + 1u] = (char)(b + 0x20u);
            i++;
        } else if (a == 0xc4u && (b == 0x82u || b == 0x90u || b == 0xa8u)) {
            text[i + 1u] = (char)(b + 1u);
            i++;
        } else if (a == 0xc5u && b == 0xa8u) {
            text[i + 1u] = (char)0xa9u;
            i++;
        } else if (a == 0xc6u && (b == 0xa0u || b == 0xafu)) {
            text[i + 1u] = (char)(b + 1u);
            i++;
        } else if (a == 0xe1u && b == 0xbau && i + 2u < n) {
            unsigned char c = (unsigned char)text[i + 2u];
            if (c >= 0xa0u && c <= 0xf8u && (c & 1u) == 0u) text[i + 2u] = (char)(c + 1u);
            i += 2u;
        } else if (a == 0xd0u && b >= 0x90u && b <= 0x9fu) {
            text[i + 1u] = (char)(b + 0x20u);
            i++;
        } else if (a == 0xd0u && b >= 0xa0u && b <= 0xafu) {
            text[i] = (char)0xd1u;
            text[i + 1u] = (char)(b - 0x20u);
            i++;
        } else if (a == 0xd0u && b == 0x81u) {
            text[i] = (char)0xd1u; text[i + 1u] = (char)0x91u;
            i++;
        }
    }
    lower_ascii_word(text);
}

static void score_word(const char *word, int scores[VN_LANGUAGE_COUNT],
                       uint32_t lexical_by_language[VN_LANGUAGE_COUNT], uint32_t *lexical_cues) {
    static const char *const vi[] = { "xin", "chao", "ban", "toi", "khong", "cam", "on", "viet", "nam", "nguoi" };
    static const char *const en[] = { "the", "and", "you", "are", "is", "this", "with", "for", "hello", "thank", "thanks", "please" };
    static const char *const es[] = { "hola", "gracias", "buenos", "dias", "amigo", "adios", "favor", "como", "para", "una" };
    for (size_t i = 0; i < sizeof(vi) / sizeof(vi[0]); i++) if (strcmp(word, vi[i]) == 0) { scores[VN_LANG_VI] += 2; lexical_by_language[VN_LANG_VI]++; (*lexical_cues)++; return; }
    for (size_t i = 0; i < sizeof(en) / sizeof(en[0]); i++) if (strcmp(word, en[i]) == 0) { scores[VN_LANG_EN] += 2; lexical_by_language[VN_LANG_EN]++; (*lexical_cues)++; return; }
    for (size_t i = 0; i < sizeof(es) / sizeof(es[0]); i++) if (strcmp(word, es[i]) == 0) { scores[VN_LANG_ES] += 2; lexical_by_language[VN_LANG_ES]++; (*lexical_cues)++; return; }
}

void vn_language_calibration_init(vn_language_calibration_t *calibration) {
    if (calibration) memset(calibration, 0, sizeof(*calibration));
}

int vn_language_calibration_add(vn_language_calibration_t *calibration,
                                const float class_scores[VN_LANGUAGE_COUNT],
                                vn_language_t true_language) {
    if (!calibration || !class_scores || !language_valid(true_language)) return -1;
    for (size_t i = 0; i < VN_LANGUAGE_COUNT; i++) {
        if (!isfinite(class_scores[i]) || class_scores[i] < 0.0f || class_scores[i] > 1.0f) return -1;
    }
    unsigned lang = (unsigned)true_language;
    uint8_t slot = calibration->next[lang];
    calibration->nonconformity[lang][slot] = 1.0f - class_scores[lang];
    calibration->next[lang] = (uint8_t)((slot + 1u) % VN_LANGUAGE_CALIBRATION_CAP);
    if (calibration->counts[lang] < VN_LANGUAGE_CALIBRATION_CAP) calibration->counts[lang]++;
    return 0;
}

static int route_supported(const vn_language_route_t *route, uint32_t best_strong,
                           uint32_t best_lexical, float margin) {
    if (!route || margin < 0.18f || route->confidence < 0.62f) return 0;
    return best_strong >= 2u || best_lexical >= 2u || (best_strong >= 1u && best_lexical >= 1u);
}

int vn_language_route_calibrated(kpgr_t *pager, const char *utf8_text,
                                 const vn_language_calibration_t *calibration,
                                 vn_language_route_t *route) {
    if (!utf8_text || !route) return -1;
    size_t len = strlen(utf8_text);
    if (len == 0u || len > 4096u) return -2;
    memset(route, 0, sizeof(*route));
    if (calibration) {
        for (size_t lang = 0; lang < VN_LANGUAGE_COUNT; lang++) {
            if (calibration->counts[lang] > VN_LANGUAGE_CALIBRATION_CAP ||
                calibration->next[lang] >= VN_LANGUAGE_CALIBRATION_CAP) return -5;
            for (uint8_t i = 0; i < calibration->counts[lang]; i++) {
                float value = calibration->nonconformity[lang][i];
                if (!isfinite(value) || value < 0.0f || value > 1.0f) return -5;
            }
        }
    }
    int scores[VN_LANGUAGE_COUNT] = { 0 };
    uint32_t strong_count[VN_LANGUAGE_COUNT] = { 0 };
    uint32_t lexical_by_language[VN_LANGUAGE_COUNT] = { 0 };
    uint32_t codepoints = 0, decisive = 0, lexical_cues = 0;
    uint32_t han = 0, kana = 0;
    char word[64]; size_t word_len = 0;
    size_t byte_pos = 0;
    while (byte_pos < len) {
        uint32_t cp;
        if (utf8_next((const unsigned char *)utf8_text, len, &byte_pos, &cp) != 0) return -3;
        codepoints++;
        if (is_kana(cp)) { kana++; scores[VN_LANG_JA] += 3; strong_count[VN_LANG_JA]++; decisive++; }
        else if (is_han(cp)) { han++; scores[VN_LANG_ZH] += 2; strong_count[VN_LANG_ZH]++; decisive++; }
        if (is_hangul(cp)) { scores[VN_LANG_KO] += 3; strong_count[VN_LANG_KO]++; decisive++; }
        if (is_arabic(cp)) { scores[VN_LANG_AR] += 3; strong_count[VN_LANG_AR]++; decisive++; }
        if (is_cyrillic(cp)) { scores[VN_LANG_RU] += 3; strong_count[VN_LANG_RU]++; decisive++; }
        if (is_vietnamese_specific(cp)) { scores[VN_LANG_VI] += 3; strong_count[VN_LANG_VI]++; decisive++; }
        if (cp == 0x00f1u || cp == 0x00d1u || cp == 0x00a1u || cp == 0x00bfu) {
            scores[VN_LANG_ES] += 2; strong_count[VN_LANG_ES]++; decisive++;
        }
        if (cp == 0x00e0u || cp == 0x00e8u || cp == 0x00ecu || cp == 0x00f2u || cp == 0x00f9u) {
            scores[VN_LANG_VI] += 2;
            strong_count[VN_LANG_VI]++;
            decisive++;
        }
        if (cp < 0x80u && isalpha((unsigned char)cp)) {
            if (word_len + 1u < sizeof(word)) word[word_len++] = (char)cp;
        } else if (word_len > 0u) {
            word[word_len] = '\0'; lower_ascii_word(word);
            score_word(word, scores, lexical_by_language, &lexical_cues);
            word_len = 0;
        }
        if (cp >= 0x80u && cp < 0x300u && cp != 0x00f1u && cp != 0x00d1u &&
            cp != 0x00a1u && cp != 0x00bfu && !is_vietnamese_specific(cp)) {
            /* Other Latin accents weakly support Spanish but cannot outweigh a Vietnamese cue. */
            if (cp == 0x00e1u || cp == 0x00e9u || cp == 0x00edu || cp == 0x00f3u || cp == 0x00fau)
                scores[VN_LANG_ES]++;
        }
    }
    if (word_len > 0u) {
        word[word_len] = '\0'; lower_ascii_word(word);
        score_word(word, scores, lexical_by_language, &lexical_cues);
    }
    if (kana > 0u) {
        scores[VN_LANG_JA] += (int)(3u * han);
        strong_count[VN_LANG_JA] += han;
        scores[VN_LANG_ZH] = 0;
        strong_count[VN_LANG_ZH] = 0;
    }

    int best = VN_LANG_EN;
    for (int i = 0; i < (int)VN_LANGUAGE_COUNT; i++) {
        if (scores[i] > scores[best]) best = i;
    }
    route->language = (vn_language_t)best;
    route->codepoints = codepoints;
    route->decisive_script_codepoints = decisive;

    int max_score = scores[best];
    if (max_score > 0) {
        float total = 0.0f;
        for (int i = 0; i < (int)VN_LANGUAGE_COUNT; i++) {
            route->class_scores[i] = expf((float)(scores[i] - max_score));
            total += route->class_scores[i];
        }
        if (total > 0.0f) {
            for (size_t i = 0; i < VN_LANGUAGE_COUNT; i++) route->class_scores[i] /= total;
        }
    } else {
        for (size_t i = 0; i < VN_LANGUAGE_COUNT; i++) route->class_scores[i] = 1.0f / (float)VN_LANGUAGE_COUNT;
    }

    uint32_t total_strong = 0, best_strong = strong_count[best];
    float second_score = 0.0f;
    for (int i = 0; i < (int)VN_LANGUAGE_COUNT; i++) {
        total_strong += strong_count[i];
        if (i != best && route->class_scores[i] > second_score) second_score = route->class_scores[i];
    }
    uint32_t best_lexical = lexical_by_language[best];
    float margin = route->class_scores[best] - second_score;
    if (total_strong > 0u && best_strong > 0u) {
        float dominance = (float)best_strong / (float)total_strong;
        route->confidence = 0.80f + 0.19f * dominance;
    } else if (lexical_cues > 0u) {
        uint32_t cues = lexical_cues > 3u ? 3u : lexical_cues;
        route->confidence = 0.62f + 0.08f * (float)cues;
    } else {
        route->confidence = 0.55f;
    }
    if (route->confidence > 0.99f) route->confidence = 0.99f;

    int supported = route_supported(route, best_strong, best_lexical, margin);
    if (!calibration) {
        route->accepted = (uint8_t)supported;
    } else {
        unsigned candidates = 0u;
        int best_in_set = 0;
        for (unsigned lang = 0; lang < VN_LANGUAGE_COUNT; lang++) {
            unsigned n = calibration->counts[lang];
            float p_value = 1.0f;
            if (n > 0u) {
                float nonconformity = 1.0f - route->class_scores[lang];
                unsigned at_least_as_unusual = 0u;
                for (unsigned j = 0; j < n; j++) {
                    if (calibration->nonconformity[lang][j] >= nonconformity) at_least_as_unusual++;
                }
                p_value = (float)(1u + at_least_as_unusual) / (float)(n + 1u);
            }
            if (lang == (unsigned)best) route->conformal_p_value = p_value;
            if (p_value > 0.10f) {
                candidates++;
                if (lang == (unsigned)best) best_in_set = 1;
            }
        }
        route->conformal_candidates = (uint8_t)(candidates > UINT8_MAX ? UINT8_MAX : candidates);
        route->accepted = (uint8_t)(supported && best_in_set && candidates == 1u);
    }

    if (vn_ipa_fingerprint_utf8(utf8_text, route->ipa_fingerprint) != 0) return -3;
    if (pager && !vn_language_seed_fetch(pager, route->language, NULL)) return -4;
    return 0;
}

int vn_language_route(kpgr_t *pager, const char *utf8_text, vn_language_route_t *route) {
    return vn_language_route_calibrated(pager, utf8_text, NULL, route);
}

static int valid_app_id(const char *id) {
    if (!id || !id[0]) return 0;
    size_t n = 0;
    for (; id[n]; n++) {
        unsigned char c = (unsigned char)id[n];
        if (n >= 95u || !(isalnum(c) || c == '.' || c == '_' || c == '-' || c == ':' || c == '/')) return 0;
    }
    return n > 0u;
}

static int parse_lock_text(const char *text, const char *app_id,
                           vn_language_t *source_out, vn_language_t *target_out) {
    static const char prefix[] = "VN_LANG_LOCK|";
    if (!text || strncmp(text, prefix, sizeof(prefix) - 1u) != 0) return 0;
    const char *p = text + sizeof(prefix) - 1u;
    const char *sep = strchr(p, '|');
    if (!sep || (size_t)(sep - p) != strlen(app_id) || memcmp(p, app_id, (size_t)(sep - p)) != 0) return 0;
    p = sep + 1;
    if (*p < '0' || *p > '7') return 0;
    unsigned source = (unsigned)(*p++ - '0');
    if (*p++ != '|' || *p < '0' || *p > '7') return 0;
    unsigned target = (unsigned)(*p++ - '0');
    if (*p != '\0') return 0;
    if (source_out) *source_out = (vn_language_t)source;
    if (target_out) *target_out = (vn_language_t)target;
    return 1;
}

int vn_language_lock_set(hdcmem_db_t *db, const char *app_or_game_id,
                         vn_language_t source, vn_language_t target, uint32_t *record_id_out) {
    if (!db || !valid_app_id(app_or_game_id) || !language_valid(source) || !language_valid(target)) return -1;
    char record[HDCMEM_MAX_TEXT];
    int n = snprintf(record, sizeof(record), "VN_LANG_LOCK|%.95s|%u|%u",
                     app_or_game_id, (unsigned)source, (unsigned)target);
    if (n <= 0 || (size_t)n >= sizeof(record)) return -1;
    uint32_t new_id = 0;
    if (hdcmem_remember(db, MEM_PREF, record, &new_id) != 0) return -2;
    for (size_t i = 0; i < db->count; i++) {
        hdcmem_entry_t *e = &db->entries[i];
        if (e->id != new_id && !e->deleted && e->kind == MEM_PREF &&
            parse_lock_text(e->text, app_or_game_id, NULL, NULL)) (void)hdcmem_forget(db, e->id);
    }
    if (record_id_out) *record_id_out = new_id;
    return 0;
}

int vn_language_lock_get(const hdcmem_db_t *db, const char *app_or_game_id,
                         vn_language_t *source_out, vn_language_t *target_out) {
    if (!db || !valid_app_id(app_or_game_id) || !source_out || !target_out) return -1;
    for (size_t i = db->count; i > 0; i--) {
        const hdcmem_entry_t *e = &db->entries[i - 1u];
        if (e->deleted || e->kind != MEM_PREF) continue;
        if (parse_lock_text(e->text, app_or_game_id, source_out, target_out)) return 0;
    }
    return -2;
}

int vn_language_lock_clear(hdcmem_db_t *db, const char *app_or_game_id) {
    if (!db || !valid_app_id(app_or_game_id)) return -1;
    size_t found = 0;
    int failed = 0;
    for (size_t i = 0; i < db->count; i++) {
        hdcmem_entry_t *e = &db->entries[i];
        if (!e->deleted && e->kind == MEM_PREF && parse_lock_text(e->text, app_or_game_id, NULL, NULL)) {
            found++;
            if (hdcmem_forget(db, e->id) != 0) failed = 1;
        }
    }
    if (found == 0u) return -2;
    return failed ? -3 : 0;
}

typedef struct { const char *phrase[VN_LANGUAGE_COUNT]; } phrase_row_t;
static const phrase_row_t PHRASES[] = {
    { { "xin chào", "hello", "こんにちは", "안녕하세요", "你好", "مرحبا", "привет", "hola" } },
    { { "chào buổi sáng", "good morning", "おはようございます", "좋은 아침", "早上好", "صباح الخير", "доброе утро", "buenos días" } },
    { { "chào buổi tối", "good evening", "こんばんは", "좋은 저녁", "晚上好", "مساء الخير", "добрый вечер", "buenas tardes" } },
    { { "cảm ơn", "thank you", "ありがとう", "감사합니다", "谢谢", "شكرا", "спасибо", "gracias" } },
    { { "làm ơn", "please", "お願いします", "부탁합니다", "请", "من فضلك", "пожалуйста", "por favor" } },
    { { "vâng", "yes", "はい", "네", "是", "نعم", "да", "sí" } },
    { { "không", "no", "いいえ", "아니요", "不是", "لا", "нет", "no" } },
    { { "tạm biệt", "goodbye", "さようなら", "안녕히 가세요", "再见", "مع السلامة", "до свидания", "hasta luego" } },
    { { "giúp tôi", "help me", "助けて", "도와주세요", "帮帮我", "ساعدني", "помогите мне", "ayúdame" } },
    { { "bạn khỏe không", "how are you", "お元気ですか", "어떻게 지내세요", "你好吗", "كيف حالك", "как дела", "¿cómo estás?" } },
    { { "tôi khỏe", "I am fine", "元気です", "잘 지내요", "我很好", "أنا بخير", "у меня всё хорошо", "estoy bien" } },
    { { "chào mừng", "welcome", "ようこそ", "환영합니다", "欢迎", "أهلا وسهلا", "добро пожаловать", "bienvenido" } },
    { { "tôi không hiểu", "I don't understand", "分かりません", "이해하지 못해요", "我不明白", "أنا لا أفهم", "я не понимаю", "no entiendo" } },
    { { "nhà ga ở đâu", "where is the station", "駅はどこですか", "역이 어디예요", "车站在哪里", "أين المحطة", "где находится станция", "dónde está la estación" } },
    { { "xin lỗi", "sorry", "ごめんなさい", "죄송합니다", "对不起", "آسف", "извините", "lo siento" } },
    { { "nước", "water", "水", "물", "水", "ماء", "вода", "agua" } },
    { { "dừng lại", "stop", "止まって", "멈춰", "停止", "توقف", "остановитесь", "detente" } },
    { { "tên tôi là", "my name is", "私の名前は", "제 이름은", "我的名字是", "اسمي", "меня зовут", "me llamo" } }
};

static int phrase_normalize(const char *input, char *out, size_t cap) {
    if (!input || !out || cap == 0) return -1;
    size_t len = strlen(input);
    if (len >= cap) return -1;
    size_t begin = 0, end = len;
    while (begin < end && (input[begin] == ' ' || input[begin] == '\t' || input[begin] == '\r' || input[begin] == '\n')) begin++;
    while (end > begin && (input[end - 1u] == ' ' || input[end - 1u] == '\t' || input[end - 1u] == '\r' || input[end - 1u] == '\n')) end--;
    while (begin < end && (unsigned char)input[begin] < 0x80u &&
           strchr("\"'([{", (unsigned char)input[begin]) != NULL) begin++;
    if (end - begin >= 2u && (unsigned char)input[begin] == 0xc2u &&
        (unsigned char)input[begin + 1u] == 0xa1u) begin += 2u; /* inverted Spanish exclamation */
    while (end > begin && (unsigned char)input[end - 1u] < 0x80u &&
           strchr(".,!?;:)]}\"'", (unsigned char)input[end - 1u]) != NULL) end--;
    size_t n = end - begin;
    memcpy(out, input + begin, n);
    out[n] = '\0';
    lower_utf8_phrase(out);
    return 0;
}

int vn_translate_conformal(const char *utf8_text, vn_language_t source, vn_language_t target,
                           vn_translation_result_t *result) {
    if (!utf8_text || !result || !language_valid(source) || !language_valid(target)) return VN_TRANSLATE_ERROR;
    size_t len = strlen(utf8_text);
    if (len >= VN_TRANSLATION_TEXT_MAX) return VN_TRANSLATE_ERROR;
    memset(result, 0, sizeof(*result));
    memcpy(result->source, utf8_text, len + 1u);
    result->source_language = source;
    result->target_language = target;
    if (source == target) {
        memcpy(result->target, utf8_text, len + 1u);
        result->conformal_confidence = 1.0f;
        result->translated = 0;
        return VN_TRANSLATE_OK;
    }
    char normalized[VN_TRANSLATION_TEXT_MAX];
    if (phrase_normalize(utf8_text, normalized, sizeof(normalized)) != 0) return VN_TRANSLATE_ERROR;
    for (size_t i = 0; i < sizeof(PHRASES) / sizeof(PHRASES[0]); i++) {
        const char *from = PHRASES[i].phrase[(unsigned)source];
        char normalized_from[VN_TRANSLATION_TEXT_MAX];
        if (phrase_normalize(from, normalized_from, sizeof(normalized_from)) == 0 &&
            strcmp(normalized, normalized_from) == 0) {
            const char *to = PHRASES[i].phrase[(unsigned)target];
            size_t n = strlen(to);
            if (n >= sizeof(result->target)) return VN_TRANSLATE_ERROR;
            memcpy(result->target, to, n + 1u);
            result->conformal_confidence = 0.96f;
            result->translated = 1;
            return VN_TRANSLATE_OK;
        }
    }
    result->conformal_confidence = 0.0f;
    result->translated = 0;
    result->safe_silence = 1;
    return VN_TRANSLATE_SAFE_SILENCE;
}

size_t vn_phrasebook_count(void) {
    return sizeof(PHRASES) / sizeof(PHRASES[0]);
}

int vn_phrasebook_entry(size_t index, vn_language_t source, vn_language_t target,
                        vn_translation_result_t *result) {
    if (!result || index >= vn_phrasebook_count() || !language_valid(source) ||
        !language_valid(target)) return VN_TRANSLATE_ERROR;
    const char *from = PHRASES[index].phrase[(unsigned)source];
    const char *to = PHRASES[index].phrase[(unsigned)target];
    size_t from_len = strlen(from), to_len = strlen(to);
    if (from_len >= sizeof(result->source) || to_len >= sizeof(result->target))
        return VN_TRANSLATE_ERROR;
    memset(result, 0, sizeof(*result));
    memcpy(result->source, from, from_len + 1u);
    memcpy(result->target, to, to_len + 1u);
    result->source_language = source;
    result->target_language = target;
    result->translated = source != target;
    result->conformal_confidence = result->translated ? 0.96f : 1.0f;
    return VN_TRANSLATE_OK;
}

typedef struct {
    int16_t *output;
    size_t cap;
    size_t count;
    int overflow;
} pcm_sink_t;

static int count_pcm_cb(const int16_t *pcm, size_t count, void *ctx) {
    (void)pcm;
    size_t *total = (size_t *)ctx;
    if (count > SIZE_MAX - *total) return -1;
    *total += count;
    return 0;
}

static int write_pcm_cb(const int16_t *pcm, size_t count, void *ctx) {
    pcm_sink_t *sink = (pcm_sink_t *)ctx;
    if (!sink || count > sink->cap - sink->count) { if (sink) sink->overflow = 1; return -1; }
    memcpy(sink->output + sink->count, pcm, count * sizeof(int16_t));
    sink->count += count;
    return 0;
}

static void translation_safe_silence(const char *text, vn_language_t source,
                                     vn_language_t target, vn_translation_result_t *result) {
    memset(result, 0, sizeof(*result));
    size_t len = strlen(text);
    if (len >= sizeof(result->source)) len = sizeof(result->source) - 1u;
    memcpy(result->source, text, len);
    result->source_language = source;
    result->target_language = target;
    result->safe_silence = 1u;
}

static int translate_and_dub_impl(kpgr_t *pager, const char *app_or_game_id,
                                  hdcmem_db_t *db, size_t persona, vn_media_context_t context,
                                  const vn_language_calibration_t *calibration,
                                  const char *utf8_text, int16_t *pcm_out, size_t pcm_cap,
                                  size_t *pcm_samples_out, vn_translation_result_t *translation_out) {
    if (pcm_samples_out) *pcm_samples_out = 0;
    if (!utf8_text || !pcm_out || pcm_cap == 0 || persona >= VN_VOICE_PERSONA_COUNT ||
        context < VN_MEDIA_GAME || context > VN_MEDIA_CALL ||
        strlen(utf8_text) >= VN_TRANSLATION_TEXT_MAX) return VN_TRANSLATE_ERROR;
    vn_language_t source, target;
    int lock_rc = -2;
    if (db && app_or_game_id) lock_rc = vn_language_lock_get(db, app_or_game_id, &source, &target);
    if (lock_rc == -1) return VN_TRANSLATE_ERROR;
    if (lock_rc != 0) {
        vn_language_route_t route;
        if (vn_language_route_calibrated(pager, utf8_text, calibration, &route) != 0)
            return VN_TRANSLATE_ERROR;
        source = route.language;
        target = source == VN_LANG_VI ? VN_LANG_EN : VN_LANG_VI;
        if (!route.accepted) {
            vn_translation_result_t silent;
            translation_safe_silence(utf8_text, source, target, &silent);
            if (translation_out) *translation_out = silent;
            return VN_TRANSLATE_SAFE_SILENCE;
        }
    }
    if (pager && !vn_language_seed_fetch(pager, target, NULL)) return VN_TRANSLATE_ERROR;
    vn_translation_result_t local;
    int trc = vn_translate_conformal(utf8_text, source, target, &local);
    if (translation_out) *translation_out = local;
    if (trc == VN_TRANSLATE_SAFE_SILENCE) return VN_TRANSLATE_SAFE_SILENCE;
    if (trc != VN_TRANSLATE_OK || !local.target[0]) return VN_TRANSLATE_ERROR;

    size_t needed = 0;
    if (vn_voice_synthesize_stream(persona, context, VN_EMOTION_NEUTRAL, NULL,
                                   local.target, count_pcm_cb, &needed) == 0 || needed == 0) return VN_TRANSLATE_ERROR;
    if (needed > pcm_cap) return VN_TRANSLATE_CAPACITY;
    pcm_sink_t sink = { pcm_out, pcm_cap, 0, 0 };
    size_t synthesized = vn_voice_synthesize_stream(persona, context, VN_EMOTION_NEUTRAL, NULL,
                                                    local.target, write_pcm_cb, &sink);
    if (sink.overflow || sink.count != needed || synthesized != needed) return VN_TRANSLATE_ERROR;
    if (pcm_samples_out) *pcm_samples_out = sink.count;
    return VN_TRANSLATE_OK;
}

int vn_translate_and_dub(kpgr_t *pager, const char *app_or_game_id,
                          hdcmem_db_t *db, size_t persona, vn_media_context_t context,
                          const char *utf8_text, int16_t *pcm_out, size_t pcm_cap,
                          size_t *pcm_samples_out, vn_translation_result_t *translation_out) {
    return translate_and_dub_impl(pager, app_or_game_id, db, persona, context, NULL,
                                  utf8_text, pcm_out, pcm_cap, pcm_samples_out, translation_out);
}

int vn_translate_and_dub_calibrated(kpgr_t *pager, const char *app_or_game_id,
                                    hdcmem_db_t *db, size_t persona, vn_media_context_t context,
                                    const vn_language_calibration_t *calibration,
                                    const char *utf8_text, int16_t *pcm_out, size_t pcm_cap,
                                    size_t *pcm_samples_out,
                                    vn_translation_result_t *translation_out) {
    return translate_and_dub_impl(pager, app_or_game_id, db, persona, context, calibration,
                                  utf8_text, pcm_out, pcm_cap, pcm_samples_out, translation_out);
}
