#ifndef VINEXT_PROOF_DAG_H
#define VINEXT_PROOF_DAG_H

#include "../ai_train/omni_lexicon.h"
#include <stddef.h>
#include <stdint.h>

/*
 * ViNext v10.1 — AND-OR Proof-DAG (learn from failed solutions)
 *
 * A proof attempt is an AND-OR graph:
 *   OR  node  = alternative sub-approaches (any one suffices),
 *   AND node  = premises that must ALL hold,
 *   LEAF      = primitive claim checked by E-Graph equality or SMT.
 * Failed attempts still yield VALUE: every maximal sub-DAG whose leaves
 * are all proven gets extracted and minted into OMNI-LEXICON as a
 * reusable proof pattern (domain 0, layer DRQ, concepts 940..949) so the
 * next solver starts from yesterday's verified fragments.
 *
 * DGM >=3 approaches compared:
 *   1. maximal proven-subtree extraction bottom-up (CHOSEN): one O(V+E)
 *      pass, deterministic, fail-closed on any unproven leaf,
 *   2. enumerate all proven paths: rejected — exponential in fan-out and
 *      produces overlapping fragments that double-mint,
 *   3. SMT-core minimization of the whole failed goal: rejected — needs
 *      assumptions/restarts we do not have on the hot path, and a core is
 *      AND-only (loses OR alternatives).
 *
 * 0 malloc: nodes live in the caller-provided static table.
 */

#define PD_NODE_MAX    64u
#define PD_NAME_MAX    24u
#define PD_MINT_BASE   940u        /* concept band 940..949 */

typedef enum { PD_LEAF = 0, PD_AND = 1, PD_OR = 2 } pd_kind_t;

#define PD_KID_MAX      8u

typedef struct {
    pd_kind_t kind;
    char      name[PD_NAME_MAX];
    uint8_t   proven;              /* LEAF: E-Graph/SMT verdict        */
    uint8_t   extracted;           /* set when harvested into a fragment*/
    uint8_t   n_kid;
    uint16_t  kid[PD_KID_MAX];     /* AND/OR children (contiguous)     */
    uint16_t  parent;
} pd_node_t;

typedef struct {
    pd_node_t nodes[PD_NODE_MAX];
    uint16_t  n_nodes;
    uint16_t  root;
} pd_dag_t;

void pd_init(pd_dag_t *g);
/* Add node; returns index or -1 (full/duplicate). */
int  pd_add_node(pd_dag_t *g, pd_kind_t kind, const char *name);
/* Add edge parent->child (appends to parent's kid list). 0=ok. */
int  pd_add_edge(pd_dag_t *g, uint16_t parent, uint16_t child);
/* Record the E-Graph/SMT verdict for a LEAF. */
void pd_set_leaf_proven(pd_dag_t *g, uint16_t node, int proven);

/* Bottom-up evaluation: AND = all kids proven, OR = any kid proven.
 * Returns 1/0 for the root; annotates every node's proven flag. */
int  pd_eval(pd_dag_t *g);

/* Extract maximal proven fragments from a FAILED attempt (root not
 * proven). For each proven OR/AND subtree whose parent failed, emit a
 * fragment record. Returns count; fills names[] with fragment labels. */
int  pd_extract(const pd_dag_t *g, char names[][PD_NAME_MAX], size_t max);

/* Mint extracted fragments into the lexicon (concept PD_MINT_BASE+i).
 * Returns number minted; 0 = nothing new (fail-closed on duplicates). */
int  pd_mint_fragments(const pd_dag_t *g, omni_lexicon_t *lx);

#endif /* VINEXT_PROOF_DAG_H */
