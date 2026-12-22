/* ViNext v10.1 — EvoPathBench implementation. */
#define _POSIX_C_SOURCE 200809L
#include "evopath.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void ev_chain_init(ev_chain_t *c) {
    if (!c) return;
    memset(c, 0, sizeof(*c));
    mfotl_init(&c->mfotl);
    snprintf(c->chain_sha8, sizeof(c->chain_sha8), "00000000");
}

int ev_chain_add(ev_chain_t *c, ev_kind_t kind, const char *label) {
    if (!c || !label || !label[0] || c->n_steps >= EV_PATH_MAX) return -1;
    ev_step_t *s = &c->steps[c->n_steps];
    memset(s, 0, sizeof(*s));
    s->kind = kind;
    snprintf(s->label, sizeof(s->label), "%s", label);
    s->claimed = 1;
    return (int)c->n_steps++;
}

/* ---------------------------------------------------- RPN -> E-Graph -- */
static int eg_build_rpn(egraph_t *eg, const char *rpn, int *out_id) {
    int stack[32];
    int sp = 0;
    char buf[EV_EXPR_MAX];
    snprintf(buf, sizeof(buf), "%s", rpn);
    char *save = NULL;
    for (char *tok = strtok_r(buf, " ", &save); tok;
         tok = strtok_r(NULL, " ", &save)) {
        if (sp >= 32) return -1;
        if ((tok[0] >= '0' && tok[0] <= '9') ||
            (tok[0] == '-' && tok[1] >= '0' && tok[1] <= '9')) {
            char *end = NULL;
            long v = strtol(tok, &end, 10);
            if (!end || *end) return -1;
            stack[sp++] = eg_add_const(eg, v);
        } else if (tok[0] == 'v' && tok[1] >= '0' && tok[1] <= '9') {
            char *end = NULL;
            long id = strtol(tok + 1, &end, 10);
            if (!end || *end) return -1;
            stack[sp++] = eg_add_var(eg, (int)id);
        } else if (strlen(tok) <= 2) {
            eop_t op;
            if (strcmp(tok, "+") == 0) op = EN_ADD;
            else if (strcmp(tok, "-") == 0) op = EN_SUB;
            else if (strcmp(tok, "*") == 0) op = EN_MUL;
            else if (strcmp(tok, "/") == 0) op = EN_DIV;
            else if (strcmp(tok, "<<") == 0) op = EN_SHL;
            else if (strcmp(tok, ">>") == 0) op = EN_SHR;
            else if (strcmp(tok, "&") == 0) op = EN_AND;
            else if (strcmp(tok, "|") == 0) op = EN_OR;
            else if (strcmp(tok, "^") == 0) op = EN_XOR;
            else return -1;
            if (sp < 2) return -1;
            int r = stack[--sp], l = stack[--sp];
            stack[sp++] = eg_add(eg, op, 0, l, r);
        } else return -1;
    }
    if (sp != 1) return -1;
    *out_id = stack[0];
    return 0;
}

static int verify_eg(const ev_step_t *s) {
    egraph_t eg;
    eg_init(&eg);
    int l = -1, r = -1;
    if (eg_build_rpn(&eg, s->lhs, &l) != 0) return 0;
    if (eg_build_rpn(&eg, s->rhs, &r) != 0) return 0;
    if (eg_saturate(&eg, 64) < 0) return 0;
    return eg_equiv(&eg, l, r) ? 1 : 0;
}

/* ----------------------------------------------- SMT claim re-proving -- */
static int verify_smt(const ev_step_t *s) {
    /* premises live in rhs: "u,v,c;u,v,c;..." (may be empty) */
    dl_solver_t d;
    int max_var = (int)((s->u > s->v ? s->u : s->v));
    char buf[EV_EXPR_MAX];
    snprintf(buf, sizeof(buf), "%s", s->rhs);
    char *save = NULL;
    for (char *prem = strtok_r(buf, ";", &save); prem;
         prem = strtok_r(NULL, ";", &save)) {
        long long u = 0, v = 0, c = 0;
        if (sscanf(prem, "%lld,%lld,%lld", &u, &v, &c) != 3) return 0;
        if (u > max_var) max_var = (int)u;
        if (v > max_var) max_var = (int)v;
    }
    dl_init(&d, max_var + 1);
    snprintf(buf, sizeof(buf), "%s", s->rhs);
    save = NULL;
    for (char *prem = strtok_r(buf, ";", &save); prem;
         prem = strtok_r(NULL, ";", &save)) {
        long long u = 0, v = 0, c = 0;
        if (sscanf(prem, "%lld,%lld,%lld", &u, &v, &c) != 3) return 0;
        if (dl_add_diff(&d, (int)u, (int)v, c) != 0) return 0;
    }
    if (dl_check_sat(&d) == 0) return 0;        /* premises inconsistent */
    return dl_prove_diff(&d, (int)s->u, (int)s->v, s->c) ? 1 : 0;
}

/* ----------------------------------------------------- MFOTL replay --- */
static int verify_mfotl(mfotl_mon_t *mon, const ev_step_t *s) {
    mfotl_record(mon, (uint64_t)s->ts, s->lhs, s->rhs);
    /* verdict: is the action safe under the policy at this timestamp? */
    return mfotl_check_agent_policy(mon, (uint64_t)s->ts, s->lhs, s->rhs)
           ? 1 : 0;
}

/* ------------------------------------------------------------ chain ---- */
int ev_verify(ev_chain_t *c) {
    if (!c || c->n_steps == 0) return 0;
    mfotl_init(&c->mfotl);                      /* fresh monitor */
    uint64_t fnv = 1469598103934665603ULL;
    int ok = 1;
    for (uint8_t i = 0; i < c->n_steps; i++) {
        ev_step_t *s = &c->steps[i];
        int verdict = 0;
        switch (s->kind) {
        case EV_STEP_EG:    verdict = verify_eg(s); break;
        case EV_STEP_SMT:   verdict = verify_smt(s); break;
        case EV_STEP_MFOTL: verdict = verify_mfotl(&c->mfotl, s); break;
        default:            verdict = 0; break;
        }
        s->verdict = (uint8_t)verdict;
        s->verified = 1;
        if (verdict != (s->claimed ? 1 : 0)) ok = 0;  /* claim mismatch */
        fnv ^= (uint64_t)verdict;
        fnv *= 1099511628211ULL;
        fnv ^= (uint64_t)s->kind;
        fnv *= 1099511628211ULL;
    }
    snprintf(c->chain_sha8, sizeof(c->chain_sha8), "%08x",
             (unsigned)(fnv >> 32));
    c->all_verified = (uint8_t)ok;
    return ok;
}
