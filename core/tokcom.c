/* ViNext v10.1 — Session-Adaptive TokCom + C-GRiD implementation. */
#define _POSIX_C_SOURCE 200809L
#include "tokcom.h"

#include <stdio.h>
#include <string.h>

/* ------------------------------------------------------------ helpers -- */
static int is_word_ch(unsigned char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c >= 0x80u;   /* UTF-8 letters (VI) */
}

static void lower_copy(char *dst, size_t cap, const char *src, size_t n) {
    if (n >= cap) n = cap - 1;
    for (size_t i = 0; i < n; i++) {
        char c = src[i];
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
        dst[i] = c;
    }
    dst[n] = '\0';
}

void tc_session_init(tc_session_t *s, uint32_t id) {
    if (!s) return;
    memset(s, 0, sizeof(*s));
    s->session_id = id;
}

/* -------------------------------------------------------------- learn -- */
#define TC_NGRAM_SLOTS 512u

typedef struct {
    char     phrase[TC_PHRASE_MAX];
    uint32_t hits;
    uint8_t  used;
} tc_slot_t;

static uint32_t tc_hash(const char *p) {
    uint32_t h = 2166136261u;
    for (; *p; p++) { h ^= (unsigned char)*p; h *= 16777619u; }
    return h;
}

static tc_slot_t g_slots[TC_NGRAM_SLOTS];   /* static, 0 malloc */

static tc_slot_t *tc_slot_for(const char *phrase, int create) {
    uint32_t h = tc_hash(phrase) % TC_NGRAM_SLOTS;
    for (uint32_t probe = 0; probe < 8u; probe++) {
        tc_slot_t *s = &g_slots[(h + probe) % TC_NGRAM_SLOTS];
        if (s->used && strncmp(s->phrase, phrase, TC_PHRASE_MAX) == 0)
            return s;
        if (!s->used) {
            if (!create) return NULL;
            s->used = 1;
            snprintf(s->phrase, sizeof(s->phrase), "%s", phrase);
            s->hits = 0;
            return s;
        }
    }
    return NULL;
}

int tc_learn(tc_session_t *s, const char *corpus, uint32_t min_hits) {
    if (!s || !corpus) return -1;
    memset(g_slots, 0, sizeof(g_slots));
    s->n_entries = 0;

    /* stream words; count 2..4-grams with hash slots */
    const char *p = corpus;
    char w[6][TC_PHRASE_MAX];
    int nw = 0;
    char ngram[TC_PHRASE_MAX];
    while (*p) {
        while (*p && !is_word_ch((unsigned char)*p)) p++;
        if (!*p) break;
        const char *st = p;
        while (*p && is_word_ch((unsigned char)*p)) p++;
        size_t len = (size_t)(p - st);
        if (len >= TC_PHRASE_MAX) len = TC_PHRASE_MAX - 1;
        if (nw < 6) {
            lower_copy(w[nw], TC_PHRASE_MAX, st, len);
            nw++;
        } else {
            for (int i = 0; i < 5; i++) memcpy(w[i], w[i + 1], TC_PHRASE_MAX);
            lower_copy(w[5], TC_PHRASE_MAX, st, len);
        }
        int have = nw < 6 ? nw : 6;
        for (int gram = 2; gram <= 4 && gram <= have; gram++) {
            ngram[0] = '\0';
            for (int i = have - gram; i < have; i++) {
                if (i > have - gram) strncat(ngram, " ",
                                              TC_PHRASE_MAX - strlen(ngram) - 1);
                strncat(ngram, w[i], TC_PHRASE_MAX - strlen(ngram) - 1);
            }
            tc_slot_t *sl = tc_slot_for(ngram, 1);
            if (sl) sl->hits++;
        }
    }

    /* rank: score = hits x (words-1); keep top TC_ENTRY_MAX with hits>=min */
    for (uint32_t i = 0; i < TC_NGRAM_SLOTS; i++) {
        tc_slot_t *sl = &g_slots[i];
        if (!sl->used || sl->hits < min_hits) continue;
        int words = 1;
        for (const char *c = sl->phrase; *c; c++)
            if (*c == ' ' && is_word_ch((unsigned char)c[1])) words++;
        if (words < 2) continue;
        uint32_t score = sl->hits * (uint32_t)(words - 1);
        /* insertion into entries by score desc */
        tc_entry_t e;
        memset(&e, 0, sizeof(e));
        snprintf(e.phrase, sizeof(e.phrase), "%.*s",
                     TC_PHRASE_MAX - 1, sl->phrase);
        e.hits = sl->hits;
        e.score = (uint16_t)(score > 65535u ? 65535u : score);
        int pos = s->n_entries;
        while (pos > 0 && s->entries[pos - 1].score < e.score) {
            if (pos < (int)TC_ENTRY_MAX) s->entries[pos] = s->entries[pos - 1];
            pos--;
        }
        if (pos < (int)TC_ENTRY_MAX) {
            s->entries[pos] = e;
            if (s->n_entries < TC_ENTRY_MAX) s->n_entries++;
        }
    }
    /* assign codes in rank order */
    for (int i = 0; i < s->n_entries; i++)
        snprintf(s->entries[i].code, TC_CODE_MAX, "T%02u",
                 (unsigned)(i % 100));   /* <= "T99" fits TC_CODE_MAX */
    memset(g_slots, 0, sizeof(g_slots));      /* session data only */
    return s->n_entries;
}

/* ------------------------------------------------------------- encode -- */
int tc_encode(const tc_session_t *s, const char *text, char *out,
              size_t cap) {
    if (!s || !text || !out || cap < 8u) return -1;
    size_t o = 0;
    const char *p = text;
    while (*p) {
        int replaced = 0;
        if (is_word_ch((unsigned char)*p)) {
            for (int i = 0; i < s->n_entries && !replaced; i++) {
                const char *ph = s->entries[i].phrase;
                size_t n = strlen(ph);
                if (strncmp(p, ph, n) != 0) continue;
                /* boundary behind: previous emitted char or start */
                if (o > 0 && is_word_ch((unsigned char)out[o - 1])) continue;
                if (is_word_ch((unsigned char)p[n])) continue;
                size_t cl = strlen(s->entries[i].code);
                if (o + cl + 2 >= cap) return -1;
                memcpy(out + o, s->entries[i].code, cl);
                o += cl;
                /* no trailing space: original inter-word spacing is kept
                 * verbatim, which makes encode/decode byte-exact */
                p += n;
                replaced = 1;
            }
        }
        if (!replaced) {
            if (o + 2 >= cap) return -1;
            out[o++] = *p++;
        }
    }
    out[o] = '\0';
    tc_session_t *m = (tc_session_t *)(uintptr_t)s;   /* counters are
        session stats, not dictionary state; signature stays const */
    m->source_bytes += (uint32_t)strlen(text);
    m->encoded_bytes += (uint32_t)strlen(out);
    return 0;
}

int tc_decode(const tc_session_t *s, const char *text, char *out,
              size_t cap) {
    if (!s || !text || !out || cap < 8u) return -1;
    size_t o = 0;
    const char *p = text;
    while (*p) {
        int expanded = 0;
        if ((*p == 'T') && p[1] >= '0' && p[1] <= '9' &&
            p[2] >= '0' && p[2] <= '9' &&
            !is_word_ch((unsigned char)p[3])) {
            int idx = (p[1] - '0') * 10 + (p[2] - '0');
            if (idx < s->n_entries) {
                size_t pl = strlen(s->entries[idx].phrase);
                if (o + pl + 2 >= cap) return -1;
                memcpy(out + o, s->entries[idx].phrase, pl);
                o += pl;
                p += 3;
                expanded = 1;
            }
        }
        if (!expanded) {
            if (o + 2 >= cap) return -1;
            out[o++] = *p++;
        }
    }
    out[o] = '\0';
    return 0;
}

/* ------------------------------------------------------------- C-GRiD -- */
static int cgrid_token_ok(const char *t) {
    if (!t || !t[0] || strlen(t) > 31u) return 0;
    for (const char *c = t; *c; c++) {
        char ch = *c;
        int ok = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
                 (ch >= '0' && ch <= '9') || ch == '.' || ch == '-' ||
                 ch == '_';
        if (!ok) return 0;
    }
    return 1;
}

int cgrid_notice(const char *var, const char *bad_value,
                 const char *expect, char *out, size_t cap) {
    if (!var || !bad_value || !expect || !out) return -1;
    if (!cgrid_token_ok(var) || !cgrid_token_ok(bad_value) ||
        !cgrid_token_ok(expect))
        return -2;                       /* fail-closed: no injection */
    int w = snprintf(out, cap, "CGR|%s|%s|%s", var, bad_value, expect);
    if (w <= 0 || (size_t)w >= cap) return -1;
    return w;
}
