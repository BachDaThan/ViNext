/* ViNext v10.0 — Dynamic Domain Generator 11..255 implementation. */
#define _POSIX_C_SOURCE 200809L
#include "domain_functor.h"
#include "../core/smt.h"

#include <stdio.h>
#include <string.h>

void df_spec_init(df_spec_t *s, const char *name, uint8_t start) {
    memset(s, 0, sizeof(*s));
    if (name) snprintf(s->name, sizeof(s->name), "%s", name);
    s->start = start;
    s->forbidden = 0xFFu;
    for (uint8_t i = 0; i < DF_MAX_STATES; i++)
        snprintf(s->state_names[i], DF_MAX_NAME, "s%u", (unsigned)i);
}

int df_add_edge(df_spec_t *s, uint8_t from, uint16_t event, uint8_t to) {
    if (!s) return -1;
    if (from >= s->n_states || to >= s->n_states) return -2;
    if (event > 999u) return -3;
    if (s->n_trans >= DF_MAX_TRANS) return -4;
    for (uint8_t i = 0; i < s->n_trans; i++)
        if (s->edges[i].from == from && s->edges[i].event == event &&
            s->edges[i].to == to)
            return 0;                       /* idempotent */
    s->edges[s->n_trans].from = from;
    s->edges[s->n_trans].to = to;
    s->edges[s->n_trans].event = event;
    s->n_trans++;
    return 0;
}

/* ---------------------------------------------------------- verify ------ */
int df_verify(const df_spec_t *s, int8_t rank_out[DF_MAX_STATES]) {
    if (!s || s->n_states == 0 || s->n_states > DF_MAX_STATES) return -1;
    if (s->start >= s->n_states) return -1;

    /* 1. BFS reachability from start */
    uint8_t seen[DF_MAX_STATES] = {0};
    uint8_t queue[DF_MAX_STATES];
    size_t qh = 0, qt = 0;
    queue[qt++] = s->start;
    seen[s->start] = 1;
    while (qh < qt) {
        uint8_t u = queue[qh++];
        for (uint8_t i = 0; i < s->n_trans; i++)
            if (s->edges[i].from == u && !seen[s->edges[i].to]) {
                seen[s->edges[i].to] = 1;
                queue[qt++] = s->edges[i].to;
            }
    }
    for (uint8_t i = 0; i < s->n_states; i++)
        if (!seen[i]) return -1;            /* unreachable object: F broken */

    /* 2. forbidden state must NOT be reachable */
    if (s->forbidden != 0xFFu) {
        if (s->forbidden >= s->n_states) return -1;
        if (seen[s->forbidden]) return -2;
    }

    /* 3. stuck-state freedom: every state keeps at least one morphism out
     *    UNLESS it is declared terminal (a goal, not a deadlock). */
    for (uint8_t i = 0; i < s->n_states; i++) {
        int out = 0;
        for (uint8_t e = 0; e < s->n_trans; e++)
            if (s->edges[e].from == i) { out = 1; break; }
        int terminal = (s->terminal >> i) & 1u;
        if (!out && !terminal) return -3;
    }

    /* 4. termination ranking synthesized by Difference Logic:
     *    for every edge f->t:  rank[t] - rank[f] <= -1.
     *    dl_check_sat returns a model iff the graph is acyclic; the model
     *    IS the ranking certificate (SMT-synthesized, not hand-waved). */
    if (rank_out) {
        for (uint8_t i = 0; i < DF_MAX_STATES; i++) rank_out[i] = DF_RANK_NONE;
    }
    if (s->n_trans > 0) {
        dl_solver_t d;
        dl_init(&d, (int)s->n_states);      /* vars 1..n_states = states */
        for (uint8_t e = 0; e < s->n_trans; e++) {
            int u = (int)s->edges[e].from + 1;
            int v = (int)s->edges[e].to + 1;
            if (dl_add_diff(&d, v, u, -1) != 0) return -4;
        }
        int sat = dl_check_sat(&d);
        if (sat == 1 && rank_out) {
            /* normalize model to 0..n-1 so -1 stays the "no rank" sentinel */
            int64_t mn = d.model[1];
            for (uint8_t i = 1; i < s->n_states; i++)
                if (d.model[(int)i + 1] < mn) mn = d.model[(int)i + 1];
            for (uint8_t i = 0; i < s->n_states; i++) {
                int64_t r = d.model[(int)i + 1] - mn;
                if (r > 126) r = 126;
                rank_out[i] = (int8_t)r;
            }
        } else if (sat == 0 && s->require_acyclic) {
            return -5;                      /* cycle: no ranking exists */
        }
    } else if (rank_out && s->n_states == 1) {
        rank_out[0] = 0;
    }
    return 0;
}

/* ------------------------------------------------------ synthesize ------ */
int df_synthesize(const df_spec_t *s, char *vn_out, size_t cap) {
    if (!s || !vn_out || cap < 128u) return -1;
    int8_t rank[DF_MAX_STATES];
    int rc = df_verify(s, rank);
    if (rc != 0) return rc;                 /* never emit unverified code */

    size_t pos = 0;
#define EMIT(...)                                                            \
    do {                                                                     \
        int w = snprintf(vn_out + pos, cap - pos, __VA_ARGS__);              \
        if (w <= 0 || (size_t)w >= cap - pos) return -2;                     \
        pos += (size_t)w;                                                    \
    } while (0)

    EMIT("// domain_functor v10.0 generated '%s' (verified: reach+deadlock+rank)\n",
         s->name);
    EMIT("fn df_step(s, ev) {\n");
    for (uint8_t e = 0; e < s->n_trans; e++)
        EMIT("  if (s == %u && ev == %u) { return %u; }\n",
             (unsigned)s->edges[e].from, (unsigned)s->edges[e].event,
             (unsigned)s->edges[e].to);
    EMIT("  return -1;\n}\n");
    EMIT("fn df_rank(s) {\n");
    int any_rank = 0;
    for (uint8_t i = 0; i < s->n_states; i++)
        if (rank[i] != DF_RANK_NONE) any_rank = 1;
    if (any_rank) {
        for (uint8_t i = 0; i < s->n_states; i++)
            EMIT("  if (s == %u) { return %d; }\n", (unsigned)i,
                 (int)rank[i]);
        EMIT("  return -1;\n");
    } else {
        EMIT("  return -1; // acyclic ranking not available (cyclic domain)\n");
    }
    EMIT("}\n");
#undef EMIT
    return 0;
}

/* Codegen audit: the emitted dispatch table must be EXACTLY the spec's
 * morphism set (functoriality at text level: no dropped / invented edge). */
int df_audit_vn(const char *vn, const df_spec_t *s);

int df_audit_vn(const char *vn, const df_spec_t *s) {
    if (!vn || !s) return -1;
    /* count dispatch clauses and compare each edge */
    uint8_t found[DF_MAX_TRANS] = {0};
    const char *p = vn;
    int clauses = 0;
    while ((p = strstr(p, "if (s == ")) != NULL) {
        unsigned from = 0, ev = 0, to = 0;
        if (sscanf(p, "if (s == %u && ev == %u) { return %u; }",
                   &from, &ev, &to) == 3) {
            clauses++;
            for (uint8_t e = 0; e < s->n_trans; e++)
                if (!found[e] && s->edges[e].from == from &&
                    s->edges[e].event == ev && s->edges[e].to == to)
                    found[e] = 1;
        }
        p += 8;
    }
    if (clauses != (int)s->n_trans) return -2;
    for (uint8_t e = 0; e < s->n_trans; e++)
        if (!found[e]) return -3;
    return 0;
}

/* ------------------------------------------------------- allocate ------- */
int df_allocate_domain(const omni_lexicon_t *lx, uint8_t *domain_out) {
    if (!lx || !domain_out) return -1;
    for (unsigned d = DF_DOMAIN_MIN; d <= DF_DOMAIN_MAX; d++) {
        int used = 0;
        for (size_t i = 0; i < lx->count; i++)
            if (lx->entries[i].domain == (uint8_t)d) { used = 1; break; }
        if (!used) {
            *domain_out = (uint8_t)d;
            return 0;
        }
    }
    return -2;                               /* domain space exhausted */
}

int df_ingest(const df_spec_t *s, omni_lexicon_t *lx,
              uint8_t *domain_out, char *vn_out, size_t cap) {
    if (!s || !lx || !domain_out || !vn_out) return -1;
    int8_t rank[DF_MAX_STATES];
    if (df_verify(s, rank) != 0) return -2;
    if (df_synthesize(s, vn_out, cap) != 0) return -3;
    if (df_audit_vn(vn_out, s) != 0) return -4;   /* codegen must preserve F */
    uint8_t dom;
    if (df_allocate_domain(lx, &dom) != 0) return -5;
    char term[DF_MAX_NAME + 8];
    snprintf(term, sizeof(term), "dom_%s", s->name);
    uint16_t idx;
    if (ol_mint(lx, dom, 0, OL_LAYER_ONTOLOGY, term,
                "dynamic domain root (auto-generated)", "", &idx) != 0)
        return -6;
    *domain_out = dom;
    return 0;
}
