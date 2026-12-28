/*
 * ViNext v12.0 — causal_weaver implementation. See causal_weaver.h.
 * 0 malloc; all replay state is caller-provided or fixed stack arrays.
 */
#include "causal_weaver.h"
#include "../security/q_entropy.h"

#include <string.h>

static uint64_t cw_default_clock(void *ctx) {
    (void)ctx;
    return qe_physical_ns();
}

void cw_init(cw_engine_t *e, uint32_t n_vars) {
    if (!e) return;
    memset(e, 0, sizeof(*e));
    if (n_vars > CW_MAX_VARS) n_vars = CW_MAX_VARS;
    if (n_vars == 0) n_vars = 1;
    e->n_vars = (uint8_t)n_vars;
    e->clock_fn = cw_default_clock;
}

void cw_set_clock(cw_engine_t *e, cw_clock_fn fn, void *ctx) {
    if (!e) return;
    e->clock_fn = fn ? fn : cw_default_clock;
    e->clock_ctx = ctx;
}

uint64_t cw_now_tx(cw_engine_t *e) {
    if (!e) return 0;
    uint64_t t = e->clock_fn ? e->clock_fn(e->clock_ctx) : 0;
    if (t > e->last_tx) {
        e->last_tx = t;
        return t;
    }
    /* Physical clock stalled or absent: logical monotone fallback. */
    e->last_tx += 1u;
    e->phys_fallbacks++;
    return e->last_tx;
}

uint64_t cw_now_valid(cw_engine_t *e) {
    if (!e) return 0;
    uint64_t t = e->clock_fn ? e->clock_fn(e->clock_ctx) : 0;
    return t ? t : e->last_tx + 1u;
}

static int64_t cw_apply_op(uint8_t op, int64_t a, int64_t b) {
    switch (op) {
    case CW_OP_ADD: return a + b;
    case CW_OP_SUB: return a - b;
    case CW_OP_MUL: return a * b;
    case CW_OP_MAX: return a > b ? a : b;
    case CW_OP_MIN: return a < b ? a : b;
    default: return a;
    }
}

int cw_add(cw_engine_t *e, uint64_t valid_time, uint8_t kind, uint8_t var,
           int64_t value, uint8_t op, int8_t a, int8_t b,
           const uint32_t *causes, uint32_t n_causes) {
    if (!e) return CW_E_ARG;
    if (e->n_events >= CW_MAX_EVENTS) return CW_E_FULL;
    if (var >= e->n_vars) return CW_E_VAR;
    if (kind != CW_EV_SET && kind != CW_EV_ADD && kind != CW_EV_COMPUTE)
        return CW_E_KIND;
    if (kind == CW_EV_COMPUTE) {
        if (a < 0 || b < 0 || a >= (int8_t)e->n_vars || b >= (int8_t)e->n_vars)
            return CW_E_VAR;
        if (op > CW_OP_MIN) return CW_E_KIND;
    }
    if (n_causes > CW_MAX_CAUSES) return CW_E_CAUSE;
    if (n_causes > 0 && !causes) return CW_E_ARG;
    for (uint32_t i = 0; i < n_causes; i++)
        if (causes[i] >= e->n_events) return CW_E_CAUSE;   /* past only */
    cw_event_t *ev = &e->events[e->n_events];
    memset(ev, 0, sizeof(*ev));
    ev->tx_time = cw_now_tx(e);
    ev->valid_time = valid_time;
    ev->kind = kind;
    ev->var = var;
    ev->value = value;
    ev->op = op;
    ev->arg_a = a;
    ev->arg_b = b;
    ev->n_causes = (uint8_t)n_causes;
    for (uint32_t i = 0; i < n_causes; i++) ev->causes[i] = causes[i];
    return (int)e->n_events++;
}

static void cw_apply_event(const cw_event_t *ev, int64_t st[CW_MAX_VARS]) {
    switch (ev->kind) {
    case CW_EV_SET: st[ev->var] = ev->value; break;
    case CW_EV_ADD: st[ev->var] += ev->value; break;
    case CW_EV_COMPUTE:
        st[ev->var] = cw_apply_op(ev->op, st[ev->arg_a], st[ev->arg_b]);
        break;
    default: break;
    }
}

/* Replay events with index < idx_limit, filtered by (valid_q, tx_q). */
static void cw_replay_upto(const cw_engine_t *e, uint32_t idx_limit,
                           uint64_t valid_q, uint64_t tx_q,
                           int64_t st[CW_MAX_VARS]) {
    for (uint32_t v = 0; v < CW_MAX_VARS; v++) st[v] = 0;
    uint32_t lim = idx_limit < e->n_events ? idx_limit : e->n_events;
    for (uint32_t i = 0; i < lim; i++) {
        const cw_event_t *ev = &e->events[i];
        if (ev->tx_time > tx_q) continue;
        if (ev->valid_time > valid_q) continue;
        cw_apply_event(ev, st);
    }
}

int cw_state_at(const cw_engine_t *e, uint64_t valid_q, uint64_t tx_q,
                int64_t out_state[CW_MAX_VARS]) {
    if (!e || !out_state) return CW_E_ARG;
    cw_replay_upto(e, e->n_events, valid_q, tx_q, out_state);
    return CW_OK;
}

int cw_state_now(const cw_engine_t *e, int64_t out_state[CW_MAX_VARS]) {
    return cw_state_at(e, UINT64_MAX, UINT64_MAX, out_state);
}

/* Affected closure starting from a seed variable, over the var graph. */
static uint32_t cw_closure_from_var(const cw_engine_t *e, uint8_t seed) {
    uint32_t mask = 1u << seed;
    int changed = 1;
    while (changed) {
        changed = 0;
        for (uint32_t i = 0; i < e->n_events; i++) {
            const cw_event_t *ev = &e->events[i];
            if (ev->kind != CW_EV_COMPUTE) continue;
            uint32_t bit = 1u << ev->var;
            if (mask & bit) continue;
            if ((mask >> ev->arg_a) & 1u || (mask >> ev->arg_b) & 1u) {
                mask |= bit;
                changed = 1;
            }
        }
    }
    return mask;
}

uint32_t cw_affected_mask(const cw_engine_t *e, uint32_t event_idx) {
    if (!e || event_idx >= e->n_events) return 0;
    return cw_closure_from_var(e, e->events[event_idx].var);
}

static void cw_audit(cw_engine_t *e, uint8_t kind, uint32_t aux) {
    uint32_t slot = e->audit_seq & 15u;
    e->audit_kind[slot] = kind;
    e->audit_aux[slot] = aux;
    e->audit_seq++;
}

int cw_whatif(cw_engine_t *e, uint32_t event_idx, int64_t new_value,
              int64_t out_state[CW_MAX_VARS], uint32_t *recomputed) {
    if (!e || !out_state || event_idx >= e->n_events) return CW_E_ARG;
    const cw_event_t *target = &e->events[event_idx];
    if (target->kind != CW_EV_SET) return CW_E_KIND;
    uint32_t aff = cw_closure_from_var(e, target->var);
    int64_t st[CW_MAX_VARS];
    /* Snapshot just before the target event (final valid horizon). */
    cw_replay_upto(e, event_idx, UINT64_MAX, UINT64_MAX, st);
    st[target->var] = new_value;
    uint32_t recomp = 0;
    for (uint32_t i = event_idx + 1u; i < e->n_events; i++) {
        const cw_event_t *ev = &e->events[i];
        if (ev->kind == CW_EV_SET || ev->kind == CW_EV_ADD) {
            cw_apply_event(ev, st);
        } else { /* COMPUTE */
            if ((aff >> ev->var) & 1u) {
                st[ev->var] = cw_apply_op(ev->op, st[ev->arg_a], st[ev->arg_b]);
                recomp++;
            } else {
                /* Base-world value of this var right after event i. */
                int64_t base_st[CW_MAX_VARS];
                cw_replay_upto(e, i + 1u, UINT64_MAX, UINT64_MAX, base_st);
                st[ev->var] = base_st[ev->var];
            }
        }
    }
    memcpy(out_state, st, sizeof(st));
    if (recomputed) *recomputed = recomp;
    e->n_whatif++;
    e->total_recomputed += recomp;
    cw_audit(e, 1u, event_idx);
    return CW_OK;
}

int cw_do(cw_engine_t *e, uint8_t var, int64_t value,
          int64_t out_state[CW_MAX_VARS], uint32_t *recomputed) {
    if (!e || !out_state || var >= e->n_vars) return CW_E_VAR;
    int64_t st[CW_MAX_VARS];
    cw_state_now(e, st);
    uint32_t aff = cw_closure_from_var(e, var);
    st[var] = value;
    uint32_t recomp = 0;
    for (uint32_t i = 0; i < e->n_events; i++) {
        const cw_event_t *ev = &e->events[i];
        if (ev->kind != CW_EV_COMPUTE) continue;
        if (!((aff >> ev->var) & 1u)) continue;
        if (ev->var == var) continue;   /* forced var stays forced */
        st[ev->var] = cw_apply_op(ev->op, st[ev->arg_a], st[ev->arg_b]);
        recomp++;
    }
    memcpy(out_state, st, sizeof(st));
    if (recomputed) *recomputed = recomp;
    e->n_do++;
    e->total_recomputed += recomp;
    cw_audit(e, 2u, var);
    return CW_OK;
}

uint32_t cw_check_causality(const cw_engine_t *e) {
    if (!e) return 1;
    uint32_t bad = 0;
    for (uint32_t i = 0; i < e->n_events; i++) {
        const cw_event_t *ev = &e->events[i];
        if (i > 0 && ev->tx_time <= e->events[i - 1].tx_time) bad++;
        for (uint32_t c = 0; c < ev->n_causes; c++)
            if (ev->causes[c] >= i) bad++;
    }
    return bad;
}
