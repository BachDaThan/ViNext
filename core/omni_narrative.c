/* ViNext v10.0 — Pillar 5 (Miền 10): OMNI-NARRATIVE implementation. */
#define _POSIX_C_SOURCE 200809L
#include "omni_narrative.h"
#include "../core/smt.h"
#include "../security/security.h"

#include <stdio.h>
#include <string.h>

#define NRT_STORY_WINDOW  (1ULL << 40)   /* chapter-domain MFOTL window */
#define NRT_OPEN          NRT_OPEN_END

/* ------------------------------------------------------------- init ------ */
void nrt_init(omni_narrative_t *n) {
    memset(n, 0, sizeof(*n));
    mfotl_init(&n->mon);
}

void nrt_set_chapter(omni_narrative_t *n, uint32_t ch) {
    if (n) n->chapter = ch;
}

/* --------------------------------------------------- bi-temporal KG ------ */
static int name_ok(const char *s, size_t max) {
    if (!s || !s[0] || strlen(s) >= max) return 0;
    return strchr(s, '|') == NULL;      /* '|' is the record separator */
}

int nrt_assert(omni_narrative_t *n, const char *subj, const char *pred,
               const char *obj) {
    if (!n || !name_ok(subj, NRT_NAME_MAX) || !name_ok(pred, NRT_PRED_MAX) ||
        !name_ok(obj, NRT_NAME_MAX))
        return -1;
    if (n->n_triples >= NRT_TRIPLE_MAX) return -2;
    /* idempotent re-assert of an open window is a no-op */
    for (size_t i = 0; i < n->n_triples; i++) {
        nrt_triple_t *t = &n->triples[i];
        if (t->chapter_end == NRT_OPEN &&
            strcmp(t->subj, subj) == 0 && strcmp(t->pred, pred) == 0 &&
            strcmp(t->obj, obj) == 0)
            return 0;
    }
    nrt_triple_t *t = &n->triples[n->n_triples++];
    snprintf(t->subj, sizeof(t->subj), "%s", subj);
    snprintf(t->pred, sizeof(t->pred), "%s", pred);
    snprintf(t->obj, sizeof(t->obj), "%s", obj);
    t->chapter_start = n->chapter;
    t->chapter_end = NRT_OPEN;
    return 0;
}

int nrt_close_triple(omni_narrative_t *n, const char *subj,
                     const char *pred, const char *obj) {
    if (!n) return -1;
    int closed = 0;
    for (size_t i = 0; i < n->n_triples; i++) {
        nrt_triple_t *t = &n->triples[i];
        if (t->chapter_end == NRT_OPEN &&
            strcmp(t->subj, subj) == 0 && strcmp(t->pred, pred) == 0 &&
            strcmp(t->obj, obj) == 0) {
            t->chapter_end = n->chapter;
            closed++;
        }
    }
    return closed > 0 ? 0 : -1;
}

int nrt_query(const omni_narrative_t *n, const char *subj,
              const char *pred, const char *obj, uint32_t ch) {
    if (!n) return 0;
    for (size_t i = 0; i < n->n_triples; i++) {
        const nrt_triple_t *t = &n->triples[i];
        if (strcmp(t->subj, subj) == 0 && strcmp(t->pred, pred) == 0 &&
            strcmp(t->obj, obj) == 0 &&
            t->chapter_start <= ch && ch < t->chapter_end)
            return 1;
    }
    return 0;
}

/* --------------------------------------------------- lifecycle ----------- */
static nrt_char_t *cast_intern(omni_narrative_t *n, const char *name) {
    if (!name_ok(name, NRT_NAME_MAX)) return NULL;
    for (size_t i = 0; i < n->n_cast; i++)
        if (strcmp(n->cast[i].name, name) == 0) return &n->cast[i];
    if (n->n_cast >= NRT_CAST_MAX) return NULL;
    nrt_char_t *c = &n->cast[n->n_cast++];
    memset(c, 0, sizeof(*c));
    snprintf(c->name, sizeof(c->name), "%s", name);
    return c;
}

static const nrt_char_t *cast_find(const omni_narrative_t *n,
                                   const char *name) {
    for (size_t i = 0; i < n->n_cast; i++)
        if (strcmp(n->cast[i].name, name) == 0) return &n->cast[i];
    return NULL;
}

static nrt_char_t *cast_find_mut(omni_narrative_t *n, const char *name) {
    for (size_t i = 0; i < n->n_cast; i++)
        if (strcmp(n->cast[i].name, name) == 0) return &n->cast[i];
    return NULL;
}

int nrt_kill(omni_narrative_t *n, const char *name, uint32_t chapter) {
    if (!n) return -1;
    nrt_char_t *c = cast_intern(n, name);
    if (!c) return -2;
    if (c->death_ch != 0) return -3;           /* already dead: immutable */
    c->death_ch = chapter ? chapter : 1u;
    mfotl_record(&n->mon, c->death_ch, "dead", name);
    /* close every open triple whose subject/object is the character */
    for (size_t i = 0; i < n->n_triples; i++) {
        nrt_triple_t *t = &n->triples[i];
        if (t->chapter_end != NRT_OPEN) continue;
        if (strcmp(t->subj, name) == 0 || strcmp(t->obj, name) == 0)
            t->chapter_end = c->death_ch;
    }
    return 0;
}

int nrt_exile(omni_narrative_t *n, const char *name, uint32_t chapter) {
    if (!n) return -1;
    nrt_char_t *c = cast_intern(n, name);
    if (!c) return -2;
    if (c->exiled) return -3;
    c->exiled = 1;
    if (c->death_ch == 0) c->death_ch = chapter ? chapter : 1u;
    mfotl_record(&n->mon, c->death_ch, "dead", name);   /* exile = civic death */
    mfotl_record(&n->mon, c->death_ch, "exiled", name);
    for (size_t i = 0; i < n->n_triples; i++) {
        nrt_triple_t *t = &n->triples[i];
        if (t->chapter_end == NRT_OPEN &&
            (strcmp(t->subj, name) == 0 || strcmp(t->obj, name) == 0))
            t->chapter_end = c->death_ch;
    }
    return 0;
}

int nrt_resurrect(omni_narrative_t *n, const char *name, uint32_t chapter) {
    if (!n) return -1;
    nrt_char_t *c = cast_find_mut(n, name);
    if (!c || c->death_ch == 0) return -2;     /* nothing to bring back */
    if (c->resurrected) return -3;             /* one-shot comeback */
    if (chapter <= c->death_ch) return -4;     /* must come back AFTER death */
    c->resurrected = 1;
    mfotl_record(&n->mon, chapter, "resurrect", name);
    return 0;
}

int nrt_gate_appear(omni_narrative_t *n, const char *name, uint32_t ch) {
    if (!n || !name_ok(name, NRT_NAME_MAX)) return 0;
    const nrt_char_t *c = cast_find(n, name);
    if (!c || c->death_ch == 0) {              /* never died: free to appear */
        n->gate_allowed++;
        return 1;
    }
    if (c->resurrected && ch > c->death_ch) {
        /* approved comeback: appearance AFTER the recorded resurrection.
         * Belt: the durable MFOTL event must exist (names are <= 23 chars
         * so the monitor arg never truncates). */
        if (mfotl_once(&n->mon, ch, 0, NRT_STORY_WINDOW, "resurrect", name)) {
            n->gate_allowed++;
            return 1;
        }
        /* flag without event = corrupt state -> fall through to refutation */
    }
    /* ---- PROOF: encode lifecycle and refute ----
     * appear <= death (alive at appearance) AND appear == ch, death == dch.
     * When ch > dch the constraint set is UNSAT -> the scene is logically
     * inconsistent -> BLOCK. This is a real Bellman-Ford refutation. */
    dl_solver_t d;
    dl_init(&d, 3);                            /* 1 = appear, 2 = death */
    dl_add_diff(&d, 1, 2, 0);                  /* appear <= death       */
    dl_add_le(&d, 1, (int64_t)ch);             /* appear == ch          */
    dl_add_ge(&d, 1, (int64_t)ch);
    dl_add_le(&d, 2, (int64_t)c->death_ch);    /* death == dch          */
    dl_add_ge(&d, 2, (int64_t)c->death_ch);
    int sat = dl_check_sat(&d);

    /* cross-check with the durable MFOTL ledger */
    int dead_event = mfotl_once(&n->mon, ch, 0, NRT_STORY_WINDOW,
                                "dead", name);
    int resurrect_event = mfotl_once(&n->mon, ch, 0, NRT_STORY_WINDOW,
                                     "resurrect", name);

    int block = (sat == 0) || (dead_event && !resurrect_event);
    if (block) {
        n->gate_blocked++;
        return 0;
    }
    n->gate_allowed++;
    return 1;
}

/* ------------------------------------------------ foreshadowing --------- */
int nrt_plant(omni_narrative_t *n, const char *clue, uint32_t payoff_ch) {
    if (!n || !name_ok(clue, NRT_CLUE_MAX)) return -1;
    if (n->n_ledger >= NRT_LEDGER_MAX) return -2;
    if (payoff_ch <= n->chapter) return -3;    /* payoff must be future */
    for (size_t i = 0; i < n->n_ledger; i++)
        if (strcmp(n->ledger[i].clue, clue) == 0) return -4; /* dup */
    nrt_clue_t *c = &n->ledger[n->n_ledger++];
    snprintf(c->clue, sizeof(c->clue), "%s", clue);
    c->planted_ch = n->chapter;
    c->payoff_ch = payoff_ch;
    c->resolved = 0;
    return 0;
}

int nrt_resolve(omni_narrative_t *n, const char *clue) {
    if (!n) return -1;
    for (size_t i = 0; i < n->n_ledger; i++) {
        nrt_clue_t *c = &n->ledger[i];
        if (strcmp(c->clue, clue) == 0) {
            if (c->resolved) return -2;
            if (n->chapter < c->planted_ch) return -3;
            c->resolved = 1;
            return 0;
        }
    }
    return -4;
}

size_t nrt_ledger_audit(const omni_narrative_t *n, size_t *resolved_out) {
    size_t overdue = 0, resolved = 0;
    if (!n) { if (resolved_out) *resolved_out = 0; return 0; }
    for (size_t i = 0; i < n->n_ledger; i++) {
        const nrt_clue_t *c = &n->ledger[i];
        if (c->resolved) { resolved++; continue; }
        if (c->payoff_ch < n->chapter) overdue++;
    }
    if (resolved_out) *resolved_out = resolved;
    return overdue;
}

/* ---------------------------------------------- bi-temporal audit ------- */
size_t nrt_bitemporal_audit(const omni_narrative_t *n, size_t *pairs_out) {
    size_t conflicts = 0, pairs = 0;
    if (!n) { if (pairs_out) *pairs_out = 0; return 0; }
    for (size_t i = 0; i < n->n_triples; i++) {
        const nrt_triple_t *a = &n->triples[i];
        for (size_t j = i + 1; j < n->n_triples; j++) {
            const nrt_triple_t *b = &n->triples[j];
            if (strcmp(a->subj, b->subj) != 0) continue;
            if (strcmp(a->pred, b->pred) != 0) continue;
            if (strcmp(a->obj, b->obj) == 0) continue;   /* same claim */
            /* windows [start, end) with end==OPEN -> +inf */
            uint32_t as = a->chapter_start, ae = a->chapter_end;
            uint32_t bs = b->chapter_start, be = b->chapter_end;
            uint32_t lo = as > bs ? as : bs;
            uint32_t hi = (ae < be) ? ae : be;
            int overlap = (ae == NRT_OPEN_END || be == NRT_OPEN_END)
                              ? (lo < (ae > be ? ae : be))
                              : (lo < hi);
            if (overlap) conflicts++;
            pairs++;
        }
    }
    if (pairs_out) *pairs_out = pairs;
    return conflicts;
}

/* ---------------------------------------------------- Voice DNA --------- */
static void voice_fingerprint(const char *const *utts, size_t n,
                              hdc_vec_t *out) {
    hdc_vec_t tmp[NRT_UTTERANCES_MAX];
    size_t k = n < NRT_UTTERANCES_MAX ? n : NRT_UTTERANCES_MAX;
    for (size_t i = 0; i < k; i++) {
        uint8_t d[32];
        sha3_256((const uint8_t *)utts[i], strlen(utts[i]), d);
        uint64_t seed = 0;
        for (int b = 0; b < 8; b++) seed = (seed << 8) | d[b];
        hdc_random(&tmp[i], seed);
    }
    hdc_bundle(tmp, (int)k, out);
}

int nrt_voice_enroll(omni_narrative_t *n, const char *name,
                     const char *const *utts, size_t n_utts) {
    if (!n || !utts || n_utts == 0 || n_utts > NRT_UTTERANCES_MAX) return -1;
    nrt_char_t *c = cast_intern(n, name);
    if (!c) return -2;
    voice_fingerprint(utts, n_utts, &c->voice);
    c->voice_enrolled = 1;
    c->voice_utterances = (uint16_t)n_utts;
    return 0;
}

int nrt_voice_match(const omni_narrative_t *n, const char *name,
                    const char *const *utts, size_t n_utts) {
    if (!n || !utts || n_utts == 0 || n_utts > NRT_UTTERANCES_MAX) return -1;
    const nrt_char_t *c = cast_find(n, name);
    if (!c || !c->voice_enrolled) return -1;
    hdc_vec_t q;
    voice_fingerprint(utts, n_utts, &q);
    return hdc_hamming(&c->voice, &q);
}

int nrt_voice_identify(const omni_narrative_t *n,
                       const char *const *utts, size_t n_utts,
                       int *dist_out) {
    if (!n || !utts || n_utts == 0) return -1;
    hdc_vec_t q;
    voice_fingerprint(utts, n_utts, &q);
    int best = -1, best_d = 1 << 30;
    for (size_t i = 0; i < n->n_cast; i++) {
        if (!n->cast[i].voice_enrolled) continue;
        int d = hdc_hamming(&n->cast[i].voice, &q);
        if (d < best_d) { best_d = d; best = (int)i; }
    }
    if (best < 0 || best_d > 400) {           /* impostor fail-closed */
        if (dist_out) *dist_out = best_d;
        return -1;
    }
    if (dist_out) *dist_out = best_d;
    return best;
}

/* -------------------------------------------------- anti-slop ----------- */
typedef struct { const char *phrase; int weight; } slop_phrase_t;

static const slop_phrase_t SLOP_PHRASES[] = {
    /* Vietnamese */
    { "không thể tin được", 18 },
    { "trong thế giới này", 16 },
    { "một cách kỳ diệu",   16 },
    { "sự kỳ diệu của",     14 },
    { "nơi mà thời gian",   14 },
    { "không ngờ",          10 },
    /* English clichés */
    { "it was a dark and stormy night", 20 },
    { "delve into",         12 },
    { "tapestry of",        12 },
    { "in today's fast-paced", 14 },
    { "it's important to note", 12 },
    { "unlock the potential", 14 },
    { "a testament to",     12 },
    { "in the realm of",    12 },
};

static int count_ci(const char *hay, const char *needle) {
    /* ASCII case-insensitive substring count */
    size_t nl = strlen(needle), hl = strlen(hay);
    if (nl == 0 || hl < nl) return 0;
    int n = 0;
    for (size_t i = 0; i + nl <= hl; i++) {
        size_t k = 0;
        while (k < nl) {
            char a = hay[i + k], b = needle[k];
            if (a >= 'A' && a <= 'Z') a += 32;
            if (b >= 'A' && b <= 'Z') b += 32;
            if (a != b) break;
            k++;
        }
        if (k == nl) n++;
    }
    return n;
}

int nrt_slop_score(const char *text) {
    if (!text || !text[0]) return 0;
    int score = 0;

    /* 1. phrase blacklist (cap 60) */
    int phrase_hits = 0;
    for (size_t i = 0; i < sizeof(SLOP_PHRASES) / sizeof(SLOP_PHRASES[0]); i++)
        phrase_hits += count_ci(text, SLOP_PHRASES[i].phrase);
    score += phrase_hits * 14;
    if (score > 60) score = 60;

    /* 2. exclamation density: >4 '!' in a short text is slop */
    size_t len = strlen(text);
    int bangs = 0;
    for (size_t i = 0; i < len; i++) if (text[i] == '!') bangs++;
    if (len < 400 && bangs > 4) score += 12;
    else if (len < 400 && bangs > 2) score += 6;

    /* 3. ellipsis abuse */
    if (strstr(text, "...") != NULL) score += 8;

    /* 4. repeated sentence openings (>=3 sentences start with same word) */
    {
        char first_words[12][24];
        int fw_n = 0, reps = 0;
        const char *p = text;
        while (*p) {
            while (*p == ' ' || *p == '\n' || *p == '\t' || *p == '.' ||
                   *p == '!' || *p == '?') p++;
            if (!*p) break;
            char w[24];
            size_t k = 0;
            while (*p && *p != ' ' && *p != '\n' && *p != '\t' &&
                   *p != '.' && *p != '!' && *p != '?' && k < 23u)
                w[k++] = *p++;
            w[k] = '\0';
            if (k >= 3u) {
                int seen = 0;
                for (int i = 0; i < fw_n; i++)
                    if (strcmp(first_words[i], w) == 0) { seen = 1; break; }
                if (!seen && fw_n < 12) {
                    snprintf(first_words[fw_n], sizeof(first_words[0]), "%s", w);
                    fw_n++;
                } else if (seen) {
                    reps++;
                }
            }
            /* skip rest of sentence */
            while (*p && *p != '.' && *p != '!' && *p != '?' && *p != '\n')
                p++;
            if (*p) p++;
        }
        if (reps >= 3) score += 16;
        else if (reps == 2) score += 8;
    }

    if (score > 100) score = 100;
    return score;
}

/* ------------------------------------------------ persistence ----------- */
static void line_tag(const char *body, char tag[9]) {
    uint8_t d[32];
    sha3_256((const uint8_t *)body, strlen(body), d);
    for (int i = 0; i < 4; i++) {
        static const char H[] = "0123456789abcdef";
        tag[2 * i] = H[d[i] >> 4];
        tag[2 * i + 1] = H[d[i] & 0xF];
    }
    tag[8] = '\0';
}

static int emit(FILE *f, const char *body) {
    char tag[9];
    line_tag(body, tag);
    if (fprintf(f, "%s|%s\n", body, tag) < 0) return -1;
    return 0;
}

int nrt_save(const omni_narrative_t *n, const char *path) {
    if (!n || !path) return -1;
    FILE *f = fopen(path, "wb");
    if (!f) return -2;
    char body[1024];
    int w = snprintf(body, sizeof(body),
                     "N|v=1|chapter=%u|nt=%zu|nl=%zu|nc=%zu|bl=%llu|al=%llu",
                     n->chapter, n->n_triples, n->n_ledger, n->n_cast,
                     (unsigned long long)n->gate_blocked,
                     (unsigned long long)n->gate_allowed);
    if (w <= 0 || (size_t)w >= sizeof(body) || emit(f, body) != 0)
        goto fail;
    for (size_t i = 0; i < n->n_triples; i++) {
        const nrt_triple_t *t = &n->triples[i];
        w = snprintf(body, sizeof(body), "T|%s|%s|%s|%u|%u",
                     t->subj, t->pred, t->obj, t->chapter_start, t->chapter_end);
        if (w <= 0 || (size_t)w >= sizeof(body) || emit(f, body) != 0)
            goto fail;
    }
    for (size_t i = 0; i < n->n_ledger; i++) {
        const nrt_clue_t *c = &n->ledger[i];
        w = snprintf(body, sizeof(body), "L|%s|%u|%u|%u",
                     c->clue, c->planted_ch, c->payoff_ch, c->resolved);
        if (w <= 0 || (size_t)w >= sizeof(body) || emit(f, body) != 0)
            goto fail;
    }
    for (size_t i = 0; i < n->n_cast; i++) {
        const nrt_char_t *c = &n->cast[i];
        w = snprintf(body, sizeof(body), "C|%s|%u|%u|%u|%u|%u",
                     c->name, c->death_ch, c->exiled, c->resurrected,
                     c->voice_enrolled, c->voice_utterances);
        if (w <= 0 || (size_t)w >= sizeof(body) || emit(f, body) != 0)
            goto fail;
        if (c->voice_enrolled) {
            char hex[2u * sizeof(hdc_vec_t) + 1];
            for (size_t k = 0; k < sizeof(hdc_vec_t); k++) {
                static const char H[] = "0123456789abcdef";
                uint8_t b = ((const uint8_t *)&c->voice)[k];
                hex[2 * k] = H[b >> 4];
                hex[2 * k + 1] = H[b & 0xF];
            }
            hex[2u * sizeof(hdc_vec_t)] = '\0';
            w = snprintf(body, sizeof(body), "V|%s|%s", c->name, hex);
            if (w <= 0 || (size_t)w >= sizeof(body) || emit(f, body) != 0)
                goto fail;
        }
    }
    /* durable MFOTL story events (gate continuity across restarts) */
    for (int i = 0; i < n->mon.len; i++) {
        const mfotl_ev_t *e = &n->mon.events[i];
        w = snprintf(body, sizeof(body), "E|%llu|%s|%s",
                     (unsigned long long)e->ts_ms, e->pred, e->arg);
        if (w <= 0 || (size_t)w >= sizeof(body) || emit(f, body) != 0)
            goto fail;
    }
    if (fclose(f) != 0) return -3;
    return 0;
fail:
    fclose(f);
    return -4;
}

/* Parse helper: verify trailing tag of one line. */
static int tag_ok(const char *line, char *body_out, size_t cap) {
    size_t L = strlen(line);
    if (L < 10 || line[L - 9] != '|') return -1;
    if (L - 9 >= cap) return -1;
    memcpy(body_out, line, L - 9);
    body_out[L - 9] = '\0';
    char tag[9];
    line_tag(body_out, tag);
    return memcmp(tag, line + L - 8, 8) == 0 ? 0 : -1;
}

int nrt_load(omni_narrative_t *n, const char *path) {
    if (!n || !path) return -1;
    FILE *f = fopen(path, "rb");
    if (!f) return -2;

    static omni_narrative_t tmp;      /* single-writer, fail-closed swap */
    nrt_init(&tmp);

    char line[2048];
    char body[2048];
    int header = 0;
    while (fgets(line, sizeof(line), f)) {
        size_t L = strlen(line);
        while (L && (line[L - 1] == '\n' || line[L - 1] == '\r'))
            line[--L] = '\0';
        if (L == 0) continue;
        if (tag_ok(line, body, sizeof(body)) != 0) { fclose(f); return -3; }

        char kind = body[0];
        char *rest = body + 2;                 /* "X|" */
        if (kind == 'N') {
            unsigned ch = 0;
            unsigned long long bl = 0, al = 0;
            size_t nt = 0, nl = 0, nc = 0;
            if (sscanf(rest, "v=1|chapter=%u|nt=%zu|nl=%zu|nc=%zu|bl=%llu|al=%llu",
                       &ch, &nt, &nl, &nc, &bl, &al) != 6)
                { fclose(f); return -3; }
            tmp.chapter = ch;
            tmp.gate_blocked = bl;
            tmp.gate_allowed = al;
            header = 1;
        } else if (!header) { fclose(f); return -3; }
        else if (kind == 'T') {
            if (tmp.n_triples >= NRT_TRIPLE_MAX) { fclose(f); return -3; }
            nrt_triple_t *t = &tmp.triples[tmp.n_triples];
            char s[NRT_NAME_MAX], p[NRT_PRED_MAX], o[NRT_NAME_MAX];
            unsigned a = 0, b = 0;
            if (sscanf(rest, "%22[^|]|%31[^|]|%22[^|]|%u|%u",
                       s, p, o, &a, &b) != 5)
                { fclose(f); return -3; }
            snprintf(t->subj, sizeof(t->subj), "%s", s);
            snprintf(t->pred, sizeof(t->pred), "%s", p);
            snprintf(t->obj, sizeof(t->obj), "%s", o);
            t->chapter_start = a;
            t->chapter_end = b;
            tmp.n_triples++;
        } else if (kind == 'L') {
            if (tmp.n_ledger >= NRT_LEDGER_MAX) { fclose(f); return -3; }
            nrt_clue_t *c = &tmp.ledger[tmp.n_ledger];
            char cl[NRT_CLUE_MAX];
            unsigned a = 0, b = 0, r = 0;
            if (sscanf(rest, "%63[^|]|%u|%u|%u", cl, &a, &b, &r) != 4)
                { fclose(f); return -3; }
            snprintf(c->clue, sizeof(c->clue), "%s", cl);
            c->planted_ch = a; c->payoff_ch = b; c->resolved = (uint8_t)r;
            tmp.n_ledger++;
        } else if (kind == 'C') {
            if (tmp.n_cast >= NRT_CAST_MAX) { fclose(f); return -3; }
            nrt_char_t *c = &tmp.cast[tmp.n_cast];
            char nm[NRT_NAME_MAX];
            unsigned d = 0, ex = 0, rs = 0, ve = 0, vu = 0;
            if (sscanf(rest, "%22[^|]|%u|%u|%u|%u|%u",
                       nm, &d, &ex, &rs, &ve, &vu) != 6)
                { fclose(f); return -3; }
            snprintf(c->name, sizeof(c->name), "%s", nm);
            c->death_ch = d; c->exiled = (uint8_t)ex;
            c->resurrected = (uint8_t)rs; c->voice_enrolled = (uint8_t)ve;
            c->voice_utterances = (uint16_t)vu;
            tmp.n_cast++;
        } else if (kind == 'V') {
            if (tmp.n_cast == 0) { fclose(f); return -3; }
            nrt_char_t *c = &tmp.cast[tmp.n_cast - 1];
            char nm[NRT_NAME_MAX];
            char hex[2u * sizeof(hdc_vec_t) + 1];
            if (sscanf(rest, "%22[^|]|%512s", nm, hex) != 2) { fclose(f); return -3; }
            if (strcmp(nm, c->name) != 0 || strlen(hex) != 2u * sizeof(hdc_vec_t))
                { fclose(f); return -3; }
            for (size_t k = 0; k < sizeof(hdc_vec_t); k++) {
                unsigned v = 0;
                if (sscanf(hex + 2 * k, "%2x", &v) != 1) { fclose(f); return -3; }
                ((uint8_t *)&c->voice)[k] = (uint8_t)v;
            }
            c->voice_enrolled = 1;
        } else if (kind == 'E') {
            if (tmp.mon.len >= MFOTL_MAX_EVENTS) { fclose(f); return -3; }
            unsigned long long ts = 0;
            char pred[24], arg[24];
            if (sscanf(rest, "%llu|%23[^|]|%23s", &ts, pred, arg) != 3)
                { fclose(f); return -3; }
            mfotl_record(&tmp.mon, ts, pred, arg);
        } else {
            fclose(f); return -3;              /* unknown record: reject */
        }
    }
    fclose(f);
    if (!header) return -3;
    *n = tmp;                                  /* atomic swap on success */
    return 0;
}
