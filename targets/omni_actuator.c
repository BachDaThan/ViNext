/* ViNext v10.0 — Pillar 4: OMNI-ACTUATOR (Miền 8 & 9) implementation. */
#define _POSIX_C_SOURCE 200809L
#include "omni_actuator.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ===================================================== Miền 8: SoM ===== */
int oa_som_encode(const oa_mark_t *marks, size_t n, char *out, size_t cap) {
    if (!marks || !out || n == 0 || n > OA_MAX_MARKS) return -1;

    /* role dictionary: first-seen order */
    uint8_t roles[OA_MAX_ROLES];
    size_t n_roles = 0;
    for (size_t i = 0; i < n; i++) {
        int seen = 0;
        for (size_t r = 0; r < n_roles; r++)
            if (roles[r] == marks[i].role) { seen = 1; break; }
        if (!seen) {
            if (n_roles >= OA_MAX_ROLES) return -2;
            roles[n_roles++] = marks[i].role;
        }
    }

    size_t pos = 0;
#define APPEND(...)                                                          \
    do {                                                                     \
        int w = snprintf(out + pos, cap - pos, __VA_ARGS__);                 \
        if (w <= 0 || (size_t)w >= cap - pos) return -3;                     \
        pos += (size_t)w;                                                    \
    } while (0)

    APPEND("m8;R=");
    for (size_t r = 0; r < n_roles; r++)
        APPEND(r ? ",%u" : "%u", (unsigned)roles[r]);
    APPEND(";M=");
    int32_t prev_id = 0;
    for (size_t i = 0; i < n; i++) {
        const oa_mark_t *m = &marks[i];
        uint8_t ri = 0;
        for (size_t r = 0; r < n_roles; r++)
            if (roles[r] == m->role) { ri = (uint8_t)r; break; }
        int32_t id = m->id;
        if (i == 0) APPEND("%d", id);
        else APPEND("%+d", id - prev_id);            /* TOON delta id */
        prev_id = id;
        if (strchr(m->label, ';') != NULL ||
            strcmp(m->label, "-") == 0)
            return -4;                          /* reserved label forms */
        APPEND(":%u:%d:%d:%u:%u:%s", (unsigned)ri, (int)m->x, (int)m->y,
               (unsigned)m->w, (unsigned)m->h,
               m->label[0] ? m->label : "-");
        if (i + 1 < n) APPEND(";");
    }
#undef APPEND
    return 0;
}

static int parse_i(const char *s, char delim, long *out, const char **next) {
    char *end = NULL;
    long v = strtol(s, &end, 10);
    if (end == s) return -1;
    if (delim && *end != delim) return -1;
    *out = v;
    *next = end + (delim ? 1 : 0);
    return 0;
}

int oa_som_decode(const char *in, oa_mark_t *marks, size_t max,
                  size_t *n_out) {
    if (!in || !marks || !n_out) return -1;
    if (strncmp(in, "m8;R=", 5) != 0) return -1;
    const char *p = in + 5;

    /* role dictionary */
    uint8_t roles[OA_MAX_ROLES];
    size_t n_roles = 0;
    const char *semi = strchr(p, ';');
    if (!semi) return -1;
    {
        const char *q = p;
        while (q < semi) {
            char *end = NULL;
            long v = strtol(q, &end, 10);
            if (end == q || v < 0 || v > 255) return -1;
            if (n_roles >= OA_MAX_ROLES) return -1;
            roles[n_roles++] = (uint8_t)v;
            if (end == semi) { q = semi; break; }
            if (*end != ',') return -1;
            q = end + 1;
        }
        if (q != semi) return -1;
    }
    p = semi + 1;
    if (strncmp(p, "M=", 2) != 0) return -1;
    p += 2;

    size_t n = 0;
    long prev_id = 0;
    while (*p) {
        if (n >= max) return -2;
        char *end = NULL;
        long id;
        if (n == 0) {
            id = strtol(p, &end, 10);
            if (end == p) return -1;
        } else {
            if (*p != '+' && *p != '-') return -1;
            id = strtol(p, &end, 10);
            if (end == p + 1) return -1;
            id += prev_id;
        }
        if (id < 0 || id > 65535) return -1;
        if (*end != ':') return -1;
        p = end + 1;

        long ri, x, y, w, h;
        if (parse_i(p, ':', &ri, &p) != 0 || ri < 0 ||
            (size_t)ri >= n_roles) return -1;
        if (parse_i(p, ':', &x, &p) != 0 || x < -32768 || x > 32767) return -1;
        if (parse_i(p, ':', &y, &p) != 0 || y < -32768 || y > 32767) return -1;
        if (parse_i(p, ':', &w, &p) != 0 || w < 0 || w > 65535) return -1;
        if (parse_i(p, ':', &h, &p) != 0 || h < 0 || h > 65535) return -1;

        const char *lab = p;
        const char *sep = strchr(p, ';');
        size_t lab_len = sep ? (size_t)(sep - p) : strlen(p);
        if (lab_len == 0 || lab_len >= OA_LABEL_MAX) return -1;

        oa_mark_t *m = &marks[n];
        memset(m, 0, sizeof(*m));
        m->id = (uint16_t)id;
        m->role = roles[ri];
        m->x = (int16_t)x;
        m->y = (int16_t)y;
        m->w = (uint16_t)w;
        m->h = (uint16_t)h;
        if (!(lab_len == 1 && lab[0] == '-'))
            memcpy(m->label, lab, lab_len);
        m->label[lab_len < OA_LABEL_MAX ? lab_len : OA_LABEL_MAX - 1] = '\0';

        prev_id = id;
        n++;
        if (!sep) break;
        p = sep + 1;
    }
    *n_out = n;
    return 0;
}

size_t oa_som_bytes_json(const oa_mark_t *marks, size_t n) {
    size_t total = 2; /* [] */
    for (size_t i = 0; i < n; i++) {
        char buf[256];
        int w = snprintf(buf, sizeof(buf),
                         "%s{\"id\":%u,\"role\":%u,\"x\":%d,\"y\":%d,"
                         "\"w\":%u,\"h\":%u,\"label\":\"%s\"}",
                         i ? "," : "", (unsigned)marks[i].id,
                         (unsigned)marks[i].role, (int)marks[i].x,
                         (int)marks[i].y, (unsigned)marks[i].w,
                         (unsigned)marks[i].h, marks[i].label);
        total += w > 0 ? (size_t)w : 0;
    }
    return total;
}

/* ============================================== Miền 8: OS-CATALYST ===== */
static const char VERB_CH[] = { 'T', 'W', 'K', 'Y' };

static int verb_of(char c) {
    for (int v = 0; v < 4; v++)
        if (VERB_CH[v] == c) return v;
    return -1;
}

int oa_catalyst_encode(const oa_action_t *acts, size_t n, char *out,
                       size_t cap) {
    if (!acts || !out || n == 0 || n > OA_MAX_ACTIONS) return -1;
    size_t pos = 0;
#define APPEND(...)                                                          \
    do {                                                                     \
        int w = snprintf(out + pos, cap - pos, __VA_ARGS__);                 \
        if (w <= 0 || (size_t)w >= cap - pos) return -3;                     \
        pos += (size_t)w;                                                    \
    } while (0)
    APPEND("a8");
    size_t i = 0;
    while (i < n) {
        uint8_t v = acts[i].verb;
        if (v > OA_ACT_TYPE) return -1;
        size_t j = i;
        while (j < n && acts[j].verb == v) j++;
        APPEND(";%c%zu", VERB_CH[v], j - i);           /* run-length record */
        for (size_t k = i; k < j; k++) {
            const oa_action_t *a = &acts[k];
            switch (v) {
            case OA_ACT_TAP:   APPEND("[%d,%d]", a->a, a->b); break;
            case OA_ACT_SWIPE: APPEND("[%d,%d,%d,%d]", a->a, a->b, a->c, a->d); break;
            case OA_ACT_KEY:   APPEND("[%d]", a->a); break;
            default: {
                if (strchr(a->text, ']') || strchr(a->text, ';'))
                    return -1;                          /* reserved chars */
                APPEND("[%s]", a->text[0] ? a->text : "-");
                break;
            }
            }
        }
        i = j;
    }
#undef APPEND
    return 0;
}

static int parse_int32(const char **p, char endc, int32_t *out) {
    char *end = NULL;
    long v = strtol(*p, &end, 10);
    if (end == *p) return -1;
    if (endc && *end != endc) return -1;
    if (v < INT32_MIN || v > INT32_MAX) return -1;
    *out = (int32_t)v;
    *p = end + (endc ? 1 : 0);
    return 0;
}

int oa_catalyst_decode(const char *in, oa_action_t *acts, size_t max,
                       size_t *n_out) {
    if (!in || !acts || !n_out) return -1;
    if (strncmp(in, "a8", 2) != 0) return -1;
    const char *p = in + 2;
    size_t n = 0;
    while (*p) {
        if (*p != ';') return -1;
        p++;
        int verb = verb_of(*p);
        if (verb < 0) return -1;
        p++;
        char *end = NULL;
        long run = strtol(p, &end, 10);
        if (end == p || run <= 0) return -1;
        p = end;
        if (n + (size_t)run > max) return -2;
        for (long k = 0; k < run; k++) {
            if (*p != '[') return -1;
            p++;
            oa_action_t *a = &acts[n++];
            memset(a, 0, sizeof(*a));
            a->verb = (uint8_t)verb;
            switch (verb) {
            case OA_ACT_TAP:
                if (parse_int32(&p, ',', &a->a) != 0) return -1;
                if (parse_int32(&p, ']', &a->b) != 0) return -1;
                break;
            case OA_ACT_SWIPE:
                if (parse_int32(&p, ',', &a->a) != 0) return -1;
                if (parse_int32(&p, ',', &a->b) != 0) return -1;
                if (parse_int32(&p, ',', &a->c) != 0) return -1;
                if (parse_int32(&p, ']', &a->d) != 0) return -1;
                break;
            case OA_ACT_KEY:
                if (parse_int32(&p, ']', &a->a) != 0) return -1;
                break;
            default: {
                const char *close = strchr(p, ']');
                if (!close) return -1;
                size_t tl = (size_t)(close - p);
                if (tl == 0 || tl >= OA_LABEL_MAX) return -1;
                if (tl == 1 && p[0] == '-') { /* "-" = empty text */ }
                else memcpy(a->text, p, tl);
                p = close + 1;
                break;
            }
            }
        }
    }
    *n_out = n;
    return 0;
}

size_t oa_catalyst_bytes_naive(const oa_action_t *acts, size_t n) {
    static const char *VN[] = { "tap", "swipe", "key", "type" };
    size_t total = 0;
    for (size_t i = 0; i < n; i++) {
        char buf[96];
        int w;
        switch (acts[i].verb) {
        case OA_ACT_TAP:
            w = snprintf(buf, sizeof(buf), "%s(%d,%d);",
                         VN[0], acts[i].a, acts[i].b);
            break;
        case OA_ACT_SWIPE:
            w = snprintf(buf, sizeof(buf), "%s(%d,%d,%d,%d);",
                         VN[1], acts[i].a, acts[i].b, acts[i].c, acts[i].d);
            break;
        case OA_ACT_KEY:
            w = snprintf(buf, sizeof(buf), "%s(%d);", VN[2], acts[i].a);
            break;
        default:
            w = snprintf(buf, sizeof(buf), "%s(%s);", VN[3], acts[i].text);
            break;
        }
        total += w > 0 ? (size_t)w : 0;
    }
    return total;
}

/* ============================================ Miền 8: Macro 8.9xx ====== */
static uint64_t fnv1a(const void *data, size_t n, uint64_t h) {
    const uint8_t *d = (const uint8_t *)data;
    if (h == 0) h = 1469598103934665603ULL;
    for (size_t i = 0; i < n; i++) {
        h ^= d[i];
        h *= 1099511628211ULL;
    }
    return h;
}

/* Slot-normalize: unique numeric param values sorted -> slot ids. */
static void macro_slots(const oa_action_t *acts, size_t n,
                        int32_t *uniq, size_t *n_uniq) {
    size_t nu = 0;
    for (size_t i = 0; i < n; i++) {
        const int32_t vals[4] = { acts[i].a, acts[i].b, acts[i].c, acts[i].d };
        int nv = (acts[i].verb == OA_ACT_TAP) ? 2 :
                 (acts[i].verb == OA_ACT_SWIPE) ? 4 :
                 (acts[i].verb == OA_ACT_KEY) ? 1 : 0;
        for (int k = 0; k < nv; k++) {
            int seen = 0;
            for (size_t u = 0; u < nu; u++)
                if (uniq[u] == vals[k]) { seen = 1; break; }
            if (!seen && nu < 32u) uniq[nu++] = vals[k];
        }
    }
    /* FIRST-OCCURRENCE order: slot id = equality class. Two macros with
     * identical structure but different coordinates normalize identically
     * (relational fingerprint, not numeric rank). */
    *n_uniq = nu;
}

static int slot_of(const int32_t *uniq, size_t nu, int32_t v) {
    for (size_t u = 0; u < nu; u++)
        if (uniq[u] == v) return (int)u;
    return -1;
}

uint64_t oa_macro_fingerprint(const oa_action_t *acts, size_t n,
                              uint8_t *nslots_out) {
    if (!acts || n == 0 || n > OA_MACRO_MAX) {
        if (nslots_out) *nslots_out = 0;
        return 0;
    }
    int32_t uniq[32];
    size_t nu = 0;
    macro_slots(acts, n, uniq, &nu);

    uint64_t h = 1469598103934665603ULL;
    h = fnv1a(&n, sizeof(n), h);
    for (size_t i = 0; i < n; i++) {
        uint8_t v = acts[i].verb;
        h = fnv1a(&v, 1, h);
        const int32_t vals[4] = { acts[i].a, acts[i].b, acts[i].c, acts[i].d };
        int nv = (v == OA_ACT_TAP) ? 2 : (v == OA_ACT_SWIPE) ? 4 :
                 (v == OA_ACT_KEY) ? 1 : 0;
        for (int k = 0; k < nv; k++) {
            int s = slot_of(uniq, nu, vals[k]);
            int32_t sl = s;                      /* structure, not coords */
            h = fnv1a(&sl, sizeof(sl), h);
        }
        if (v == OA_ACT_TYPE)
            h = fnv1a(acts[i].text, strlen(acts[i].text), h);
    }
    if (nslots_out) *nslots_out = (uint8_t)nu;
    return h;
}

int oa_macro_record(oa_macro_t *m, uint16_t concept,
                    const oa_action_t *acts, size_t n) {
    if (!m || !acts || n == 0 || n > OA_MACRO_MAX) return -1;
    if (concept < 900u || concept > 999u) return -2;   /* 8.9xx band */
    memset(m, 0, sizeof(*m));
    m->concept = concept;
    m->n = (uint8_t)n;
    memcpy(m->acts, acts, n * sizeof(oa_action_t));
    m->fp = oa_macro_fingerprint(acts, n, &m->nslots);
    if (m->fp == 0) return -3;
    return 0;
}

int oa_macro_replay(const oa_macro_t *m, const int32_t *bindings, size_t nbind,
                    oa_action_t *out, size_t max, size_t *n_out) {
    if (!m || !bindings || !out || !n_out) return -1;
    if (nbind != m->nslots) return -2;
    if (m->n > max) return -3;

    /* rebuild the recorded unique list to map slot -> field */
    int32_t uniq[32];
    size_t nu = 0;
    macro_slots(m->acts, m->n, uniq, &nu);
    if (nu != m->nslots) return -4;

    for (size_t i = 0; i < m->n; i++) {
        out[i] = m->acts[i];                     /* verb + text preserved */
        int nv = (m->acts[i].verb == OA_ACT_TAP) ? 2 :
                 (m->acts[i].verb == OA_ACT_SWIPE) ? 4 :
                 (m->acts[i].verb == OA_ACT_KEY) ? 1 : 0;
        const int32_t oldv[4] = { m->acts[i].a, m->acts[i].b,
                                  m->acts[i].c, m->acts[i].d };
        int32_t *newv[4] = { &out[i].a, &out[i].b, &out[i].c, &out[i].d };
        for (int k = 0; k < nv; k++) {
            int s = slot_of(uniq, nu, oldv[k]);
            if (s < 0) return -4;
            *newv[k] = bindings[s];
        }
    }
    *n_out = m->n;
    return 0;
}

/* ========================================== Miền 9: tactical loop ======= */
int oa_tactical_summary(const oa_game_state_t *cur,
                        const oa_game_state_t *prev, char *out, size_t cap) {
    if (!cur || !out || cap < 16u) return -1;
    size_t pos = 0;
#define APPEND(...)                                                          \
    do {                                                                     \
        int w = snprintf(out + pos, cap - pos, __VA_ARGS__);                 \
        if (w <= 0 || (size_t)w >= cap - pos) return -3;                     \
        pos += (size_t)w;                                                    \
    } while (0)
    APPEND("t9|hp%d", cur->hp);              /* hp always (critical) */
    const oa_game_state_t *p = prev;
    if (p) {
        if (p->mana != cur->mana)   APPEND("|m%+d", cur->mana - p->mana);
        if (p->enemy_hp != cur->enemy_hp)
            APPEND("|e%+d", cur->enemy_hp - p->enemy_hp);
        if (p->x != cur->x || p->y != cur->y) APPEND("|xy%d,%d", cur->x, cur->y);
        for (int i = 0; i < 3; i++)
            if (p->cd[i] != cur->cd[i]) APPEND("|c%d:%u", i, (unsigned)cur->cd[i]);
        if (p->flags != cur->flags)
            APPEND("|f%llx", (unsigned long long)(cur->flags ^ p->flags));
    } else {
        APPEND("|e%d|xy%d,%d", cur->enemy_hp, cur->x, cur->y);
    }
#undef APPEND
    if (on_est_tokens(pos) > OA_SUMMARY_TOK) return -4;  /* hard budget */
    return 0;
}

/* ============================================ Miền 9: reflex loop ======= */
void oa_reflex_init(oa_reflex_t *r) {
    memset(r, 0, sizeof(*r));
    /* ptrace_calls / ram_reads are struct-zeroed and NEVER written again:
     * the reflex loop only sees caller-provided frame buffers (0 ptrace,
     * 0 game-RAM reads by construction). */
}

int oa_sad_velocity(const uint8_t *prev, const uint8_t *cur, int w, int h,
                    int *vx, int *vy) {
    if (!prev || !cur || !vx || !vy || w < 4 || h < 4 ||
        w > 1024 || h > 1024) return -1;
    int best = INT32_MAX, bdx = 0, bdy = 0;
    for (int dy = -8; dy <= 8; dy++) {
        int y0 = dy > 0 ? 0 : -dy;
        int y1 = dy > 0 ? h - dy : h;
        for (int dx = -8; dx <= 8; dx++) {
            int x0 = dx > 0 ? 0 : -dx;
            int x1 = dx > 0 ? w - dx : w;
            int sad = 0;
            for (int y = y0; y < y1; y++) {
                const uint8_t *pr = prev + (size_t)(y + dy) * w;
                const uint8_t *cu = cur + (size_t)y * w;
                for (int x = x0; x < x1; x++) {
                    int d = (int)cu[x] - (int)pr[x + dx];
                    sad += d < 0 ? -d : d;
                }
            }
            if (sad < best) { best = sad; bdx = dx; bdy = dy; }
        }
    }
    *vx = bdx;
    *vy = bdy;
    return 0;
}

int oa_reflex_step(oa_reflex_t *r, const seal_net_t *net,
                   const oa_game_state_t *st,
                   const uint8_t *prev_frame, const uint8_t *cur_frame,
                   int w, int h, int *opcode_out, float *conf_out) {
    if (!r || !net || !st || !opcode_out || !conf_out) return -1;
    if (r->ptrace_calls != 0 || r->ram_reads != 0) return -2; /* discipline */

    float sad = 0.0f;
    int vx = 0, vy = 0;
    if (prev_frame && cur_frame) {
        if (oa_sad_velocity(prev_frame, cur_frame, w, h, &vx, &vy) != 0)
            return -3;
        /* total SAD (coarse energy) */
        int acc = 0;
        size_t n = (size_t)w * (size_t)h;
        for (size_t i = 0; i < n; i++) {
            int d = (int)cur_frame[i] - (int)prev_frame[i];
            acc += d < 0 ? -d : d;
            if (acc > 1 << 24) break;
        }
        sad = (float)acc;
    }

    float x[SEAL_IN];
    memset(x, 0, sizeof(x));
    x[0] = (float)st->hp / 100.0f;
    x[1] = (float)st->mana / 100.0f;
    x[2] = (float)st->enemy_hp / 100.0f;
    x[3] = (float)st->x / 1000.0f;
    x[4] = (float)st->y / 1000.0f;
    x[5] = (float)st->cd[0] / 10.0f;
    x[6] = (float)st->cd[1] / 10.0f;
    x[7] = (float)st->cd[2] / 10.0f;
    x[8] = sad / 1000000.0f;
    x[9] = (float)vx / 8.0f;
    x[10] = (float)vy / 8.0f;
    x[11] = (float)(st->flags & 1u);

    float logits[SEAL_OUT], probs[SEAL_OUT];
    /* seal_forward returns the argmax OPCODE (0..9) directly — not a
     * status code; net is pre-checked non-NULL above. */
    int best = seal_forward(net, x, logits, probs);
    if (best < 0 || best >= SEAL_OUT) return -4;
    *opcode_out = best;
    *conf_out = probs[best];
    r->last_opcode = (uint8_t)best;
    r->last_sad = (int)sad;
    r->ticks++;
    return 0;
}

/* ======================================= Miền 9: co-pilot voice cue ===== */
int oa_copilot_cue(const oa_game_state_t *cur,
                   const oa_game_state_t *prev, oa_cue_t *out) {
    if (!cur || !out) return -1;
    memset(out, 0, sizeof(*out));
    out->tone_id = 1;                       /* ngang (neutral) */
    out->dur_ms = 200;
    if (prev) {
        int32_t hp_drop = prev->hp - cur->hp;
        int32_t dmg_dealt = prev->enemy_hp - cur->enemy_hp;
        if (hp_drop >= 30) {                /* urgent: sắc tone, short */
            out->tone_id = 5;
            out->dur_ms = 320;
            out->urgent = 1;
            return 0;
        }
        if (dmg_dealt >= 30) {              /* hit confirm: huyền */
            out->tone_id = 4;
            out->dur_ms = 240;
            return 0;
        }
    }
    if (cur->mana < 20) {                   /* low mana question: hỏi */
        out->tone_id = 3;
        out->dur_ms = 260;
        return 0;
    }
    if (cur->flags & 1u) {                  /* quest ping: ngã */
        out->tone_id = 2;
        out->dur_ms = 220;
        return 0;
    }
    if (out->tone_id < 1 || out->tone_id > 6) return -2;
    return 0;
}
