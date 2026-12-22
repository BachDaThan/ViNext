#ifndef VINEXT_DOMAIN_FUNCTOR_H
#define VINEXT_DOMAIN_FUNCTOR_H

#include "../ai_train/omni_lexicon.h"
#include <stddef.h>
#include <stdint.h>

/*
 * ViNext v10.0 — Pillar 5 extension: Dynamic Domain Generator 11..255
 * (Category Theory Functor)
 *
 * Maps ANY novel real-world domain (declared as a small state graph)
 * into the NUM-3 universe without pre-programming:
 *
 *   objects   = states            (F(obj) = state id in the microprogram)
 *   morphisms = labeled edges     (F(mor) = dispatch clauses in .vn)
 *   functoriality = path preservation: F(g∘f) = F(g)∘F(f) is checked by
 *   exhaustive 2-step path comparison against the synthesized dispatch,
 *   so the generated microprogram cannot silently reorder transitions.
 *
 * Pipeline (all fail-closed):
 *   1. df_verify   — BFS reachability from s0, deadlock freedom, optional
 *                    forbidden-state exclusion, and TERMINATION RANKING
 *                    synthesized by the Difference-Logic solver: for every
 *                    edge (f->t) add rank[t] - rank[f] <= -1; dl_check_sat
 *                    returns a model iff the graph is acyclic — the model
 *                    IS the ranking certificate (real SMT synthesis).
 *   2. df_synthesize — emit a freestanding `.vn` microprogram
 *                    (df_step/df_rank) from the preserved path structure.
 *   3. df_allocate  — first free NUM-3 domain in 11..255 (scan lexicon),
 *                    then mint the domain root code.
 *
 * Domain numbering: v9.0 statically assigned 0..15; v10.0 opens the
 * directive range 11..255 as the dynamic band — the allocator scans for
 * a domain with ZERO lexicon entries so legacy static codes (0..15) are
 * never hijacked, and 16..255 remain free even when 11..15 are unused.
 */

#define DF_MAX_STATES    16u
#define DF_MAX_TRANS     48u
#define DF_MAX_NAME      24u
#define DF_DOMAIN_MIN    11u
#define DF_DOMAIN_MAX    255u

typedef struct {
    uint8_t from;
    uint8_t to;
    uint16_t event;                   /* event id (0..999) */
} df_edge_t;

typedef struct {
    char     name[DF_MAX_NAME];
    uint8_t  n_states;
    uint8_t  n_trans;
    uint8_t  start;                   /* initial state */
    uint8_t  forbidden;               /* 0xFF = none; else must be unreachable */
    uint8_t  require_acyclic;         /* 1 = demand a ranking certificate */
    uint16_t terminal;                /* bit i = state i is a GOAL state:
                                       * 0 out-edges allowed (finite DAGs
                                       * need sinks; they are goals, not
                                       * deadlocks) */
    df_edge_t edges[DF_MAX_TRANS];
    char     state_names[DF_MAX_STATES][DF_MAX_NAME];
} df_spec_t;

/* rank_out[i] == -128  =>  no ranking certificate for state i
 * (certified states are normalized to 0..n-1 topological order). */
#define DF_RANK_NONE  ((int8_t)-128)

void df_spec_init(df_spec_t *s, const char *name, uint8_t start);

/* Add transition (from -x event-> to). 0 = ok. */
int  df_add_edge(df_spec_t *s, uint8_t from, uint16_t event, uint8_t to);

/* Full verification: reachability + deadlock + forbidden + (optional)
 * DL-ranked termination. rank_out may be NULL; otherwise receives the
 * synthesized ranking (or -1 where unranked). 0 = ok, <0 = rejected. */
int  df_verify(const df_spec_t *s, int8_t rank_out[DF_MAX_STATES]);

/* Emit freestanding .vn microprogram. 0 = ok. */
int  df_synthesize(const df_spec_t *s, char *vn_out, size_t cap);

/* First free NUM-3 domain in 11..255 (no lexicon entries). 0 = ok. */
int  df_allocate_domain(const omni_lexicon_t *lx, uint8_t *domain_out);

/* allocate + verify + synthesize + mint domain root in one shot. */
int  df_ingest(const df_spec_t *s, omni_lexicon_t *lx,
               uint8_t *domain_out, char *vn_out, size_t cap);

#endif /* VINEXT_DOMAIN_FUNCTOR_H */
