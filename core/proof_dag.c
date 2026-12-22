/* ViNext v10.1 — AND-OR Proof-DAG implementation. */
#include "proof_dag.h"

#include <stdio.h>
#include <string.h>

void pd_init(pd_dag_t *g) {
    if (!g) return;
    memset(g, 0, sizeof(*g));
    g->root = UINT16_MAX;
}

int pd_add_node(pd_dag_t *g, pd_kind_t kind, const char *name) {
    if (!g || !name || !name[0] || strlen(name) >= PD_NAME_MAX) return -1;
    if (g->n_nodes >= PD_NODE_MAX) return -1;
    for (uint16_t i = 0; i < g->n_nodes; i++)
        if (strcmp(g->nodes[i].name, name) == 0) return -1; /* unique */
    pd_node_t *n = &g->nodes[g->n_nodes];
    memset(n, 0, sizeof(*n));
    n->kind = kind;
    snprintf(n->name, sizeof(n->name), "%s", name);
    n->parent = UINT16_MAX;
    if (g->root == UINT16_MAX) g->root = g->n_nodes;
    return (int)g->n_nodes++;
}

int pd_add_edge(pd_dag_t *g, uint16_t parent, uint16_t child) {
    if (!g || parent >= g->n_nodes || child >= g->n_nodes) return -1;
    if (parent == child) return -1;                       /* no cycles */
    pd_node_t *p = &g->nodes[parent];
    if (p->kind == PD_LEAF) return -1;                    /* leaves kid-free */
    if (p->n_kid >= PD_KID_MAX) return -2;
    /* acyclicity: walk ancestors of parent from child */
    uint16_t walk = child;
    int guard = 0;
    while (walk != UINT16_MAX && guard++ < (int)PD_NODE_MAX) {
        if (walk == parent) return -3;
        walk = g->nodes[walk].parent;
    }
    for (uint8_t i = 0; i < p->n_kid; i++)
        if (p->kid[i] == child) return 0;                 /* idempotent */
    p->kid[p->n_kid++] = child;
    if (g->nodes[child].parent == UINT16_MAX)
        g->nodes[child].parent = parent;
    return 0;
}

void pd_set_leaf_proven(pd_dag_t *g, uint16_t node, int proven) {
    if (!g || node >= g->n_nodes) return;
    if (g->nodes[node].kind == PD_LEAF)
        g->nodes[node].proven = proven ? 1u : 0u;
}

static int pd_eval_node(pd_dag_t *g, uint16_t idx) {
    pd_node_t *n = &g->nodes[idx];
    if (n->kind == PD_LEAF) return n->proven;
    if (n->n_kid == 0) { n->proven = 0; return 0; }       /* fail-closed */
    if (n->kind == PD_AND) {
        int all = 1;
        for (uint8_t i = 0; i < n->n_kid; i++)
            if (!pd_eval_node(g, n->kid[i])) { all = 0; break; }
        n->proven = (uint8_t)all;
        return all;
    }
    int any = 0;                                          /* PD_OR */
    for (uint8_t i = 0; i < n->n_kid; i++)
        if (pd_eval_node(g, n->kid[i])) { any = 1; break; }
    n->proven = (uint8_t)any;
    return any;
}

int pd_eval(pd_dag_t *g) {
    if (!g || g->root == UINT16_MAX) return 0;
    return pd_eval_node(g, g->root);
}

int pd_extract(const pd_dag_t *g, char names[][PD_NAME_MAX], size_t max) {
    if (!g || !names || g->root == UINT16_MAX) return 0;
    size_t n = 0;
    /* maximal proven sub-DAG = structured node that is proven while its
     * parent is not (root included only when the WHOLE attempt failed,
     * in which case root.proven == 0 so it never qualifies). */
    for (uint16_t i = 0; i < g->n_nodes && n < max; i++) {
        const pd_node_t *nd = &g->nodes[i];
        if (nd->kind == PD_LEAF || !nd->proven) continue;
        int parent_proven = (nd->parent != UINT16_MAX) &&
                            g->nodes[nd->parent].proven;
        if (!parent_proven) {
            snprintf(names[n], PD_NAME_MAX, "%s", nd->name);
            n++;
        }
    }
    return (int)n;
}

int pd_mint_fragments(const pd_dag_t *g, omni_lexicon_t *lx) {
    if (!g || !lx) return 0;
    char names[PD_NODE_MAX][PD_NAME_MAX];
    int n = pd_extract(g, names, PD_NODE_MAX);
    int minted = 0;
    for (int i = 0; i < n && minted < 10; i++) {
        char term[PD_NAME_MAX + 8];
        snprintf(term, sizeof(term), "pd_%.*s", PD_NAME_MAX - 1, names[i]);
        /* fail-closed dedup: skip if the term is already in the lexicon */
        int dup = 0;
        for (size_t e = 0; e < lx->count; e++)
            if (strcmp(lx->entries[e].term, term) == 0) { dup = 1; break; }
        if (dup) continue;
        uint16_t concept = (uint16_t)(PD_MINT_BASE + minted);
        if (concept > 949u) break;
        char gloss[96];
        snprintf(gloss, sizeof(gloss),
                 "proven sub-DAG '%.*s' harvested from a failed attempt",
                 PD_NAME_MAX - 1, names[i]);
        if (ol_mint(lx, 0, concept, OL_LAYER_DRQ, term, gloss,
                    names[i], NULL) == 0)
            minted++;
    }
    return minted;
}
