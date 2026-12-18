/*
 * ViNext-OS v8.0 — 10 kHz Deterministic Real-Time Scheduler
 * Hybrid Fixed-Priority (O(1) 8-level bitmap) + Earliest-Deadline-First (EDF tie-break)
 * + Priority Inheritance Protocol (PIP) on shared kernel mutexes.
 */
#include "kernel.h"

static void rebuild_bitmap(ksched_t *s) {
    uint32_t bm = 0u;
    for (uint32_t i = 0; i < VINOS_MAX_TASKS; i++) {
        if (s->tasks[i].state == KTASK_READY || s->tasks[i].state == KTASK_RUNNING) {
            if (s->tasks[i].eff_prio < VINOS_MAX_PRIO) bm |= (1u << s->tasks[i].eff_prio);
        }
    }
    s->ready_bitmap = bm;
}

void ksched_init(ksched_t *s) {
    if (!s) return;
    kmemset(s, 0, sizeof(*s));
    s->current_idx = -1;
    for (uint32_t i = 0; i < VINOS_MAX_MUTEXES; i++) {
        s->mutexes[i].owner_idx = -1;
        s->mutexes[i].lock_count = 0u;
    }
    for (uint32_t i = 0; i < VINOS_MAX_TASKS; i++) {
        s->tasks[i].waiting_mutex = -1;
    }
}

int32_t ksched_spawn(ksched_t *s, const char *name, uint8_t prio, uint64_t period_ticks,
                     uint64_t budget_ticks, const kcap_t *cap, uint8_t is_driver) {
    if (!s || s->task_count >= VINOS_MAX_TASKS) return -1;
    if (prio >= VINOS_MAX_PRIO) prio = (uint8_t)(VINOS_MAX_PRIO - 1u);
    int32_t slot = -1;
    for (uint32_t i = 0; i < VINOS_MAX_TASKS; i++) {
        if (s->tasks[i].state == KTASK_UNUSED) { slot = (int32_t)i; break; }
    }
    if (slot < 0) return -1;
    ktask_t *t = &s->tasks[slot];
    kmemset(t, 0, sizeof(*t));
    t->pid = (uint32_t)slot + 1u;
    t->base_prio = prio;
    t->eff_prio = prio;
    t->state = KTASK_READY;
    t->is_driver = is_driver ? 1u : 0u;
    t->period_ticks = period_ticks;
    t->budget_ticks = budget_ticks ? budget_ticks : (period_ticks ? period_ticks : 10u);
    t->deadline_tick = period_ticks ? (s->tick + period_ticks) : UINT64_MAX;
    t->waiting_mutex = -1;
    if (cap) t->cap = *cap;
    kstrlcpy(t->name, name ? name : "task", sizeof(t->name));
    s->task_count++;
    s->ready_bitmap |= (1u << prio);
    return slot;
}

int32_t ksched_pick_next(ksched_t *s) {
    if (!s || s->ready_bitmap == 0u) return -1;
    uint8_t best_prio = 0u;
    while (best_prio < VINOS_MAX_PRIO && !(s->ready_bitmap & (1u << best_prio))) {
        best_prio++;
    }
    int32_t best = -1;
    uint64_t best_dl = UINT64_MAX;
    for (uint32_t i = 0; i < VINOS_MAX_TASKS; i++) {
        ktask_t *t = &s->tasks[i];
        if ((t->state == KTASK_READY || t->state == KTASK_RUNNING) && t->eff_prio == best_prio) {
            if (best < 0 || t->deadline_tick < best_dl ||
                (t->deadline_tick == best_dl && t->total_runs < s->tasks[best].total_runs)) {
                best = (int32_t)i;
                best_dl = t->deadline_tick;
            }
        }
    }
    if (best >= 0 && best != s->current_idx) {
        if (s->current_idx >= 0 && s->tasks[s->current_idx].state == KTASK_RUNNING) {
            s->tasks[s->current_idx].state = KTASK_READY;
        }
        s->current_idx = best;
        s->tasks[best].state = KTASK_RUNNING;
        s->switches++;
    } else if (best >= 0) {
        s->tasks[best].state = KTASK_RUNNING;
    }
    return best;
}

int32_t ksched_tick(ksched_t *s, uint32_t observed_jitter_us) {
    if (!s) return -1;
    s->tick++;
    if (observed_jitter_us > s->max_jitter_us) s->max_jitter_us = observed_jitter_us;

    if (s->current_idx >= 0 && s->tasks[s->current_idx].state == KTASK_RUNNING) {
        ktask_t *cur = &s->tasks[s->current_idx];
        cur->used_ticks++;
        cur->total_runs++;
        if (cur->period_ticks > 0 && cur->used_ticks >= cur->budget_ticks) {
            /* Periodic job finished budget; advance next release deadline */
            cur->used_ticks = 0u;
            cur->deadline_tick = s->tick + cur->period_ticks;
        }
    }

    for (uint32_t i = 0; i < VINOS_MAX_TASKS; i++) {
        ktask_t *t = &s->tasks[i];
        if ((t->state == KTASK_READY || t->state == KTASK_RUNNING) &&
            t->period_ticks > 0 && s->tick > t->deadline_tick) {
            t->deadline_misses++;
            t->deadline_tick = s->tick + t->period_ticks;
            t->used_ticks = 0u;
        }
    }
    return ksched_pick_next(s);
}

int ksched_mutex_lock(ksched_t *s, uint32_t mid, int32_t tidx) {
    if (!s || mid >= VINOS_MAX_MUTEXES || tidx < 0 || (uint32_t)tidx >= VINOS_MAX_TASKS) return -1;
    kmutex_t *mx = &s->mutexes[mid];
    ktask_t *t = &s->tasks[tidx];
    if (t->state != KTASK_READY && t->state != KTASK_RUNNING) return -2;

    if (mx->owner_idx < 0 || mx->owner_idx == tidx) {
        mx->owner_idx = tidx;
        mx->lock_count++;
        return 0;
    }
    /* Block waiter and apply transitive Priority Inheritance to owner chain */
    t->state = KTASK_BLOCKED;
    t->waiting_mutex = (int32_t)mid;
    int32_t cur = mx->owner_idx;
    for (int hop = 0; hop < 8 && cur >= 0; hop++) {
        if (s->tasks[cur].eff_prio > t->eff_prio) {
            s->tasks[cur].eff_prio = t->eff_prio;
            s->pi_boosts++;
        }
        int32_t wm = s->tasks[cur].waiting_mutex;
        cur = (wm >= 0 && (uint32_t)wm < VINOS_MAX_MUTEXES) ? s->mutexes[wm].owner_idx : -1;
    }
    if (s->current_idx == tidx) s->current_idx = -1;
    rebuild_bitmap(s);
    (void)ksched_pick_next(s);
    return 1; /* blocked */
}

int ksched_mutex_unlock(ksched_t *s, uint32_t mid, int32_t tidx) {
    if (!s || mid >= VINOS_MAX_MUTEXES || tidx < 0 || (uint32_t)tidx >= VINOS_MAX_TASKS) return -1;
    kmutex_t *mx = &s->mutexes[mid];
    if (mx->owner_idx != tidx || mx->lock_count == 0u) return -2;
    mx->lock_count--;
    if (mx->lock_count > 0u) return 0;

    /* Wake highest-priority waiter on this mutex */
    int32_t best = -1;
    for (uint32_t i = 0; i < VINOS_MAX_TASKS; i++) {
        if (s->tasks[i].state == KTASK_BLOCKED && s->tasks[i].waiting_mutex == (int32_t)mid) {
            if (best < 0 || s->tasks[i].eff_prio < s->tasks[best].eff_prio) best = (int32_t)i;
        }
    }
    mx->owner_idx = -1;
    if (best >= 0) {
        s->tasks[best].waiting_mutex = -1;
        s->tasks[best].state = KTASK_READY;
        mx->owner_idx = best;
        mx->lock_count = 1u;
    }
    /* Recompute unlocking task's effective priority from remaining held mutexes */
    uint8_t ep = s->tasks[tidx].base_prio;
    for (uint32_t m = 0; m < VINOS_MAX_MUTEXES; m++) {
        if (s->mutexes[m].owner_idx == tidx) {
            for (uint32_t i = 0; i < VINOS_MAX_TASKS; i++) {
                if (s->tasks[i].state == KTASK_BLOCKED &&
                    s->tasks[i].waiting_mutex == (int32_t)m &&
                    s->tasks[i].eff_prio < ep) {
                    ep = s->tasks[i].eff_prio;
                }
            }
        }
    }
    s->tasks[tidx].eff_prio = ep;
    rebuild_bitmap(s);
    (void)ksched_pick_next(s);
    return 0;
}

void ksched_exit(ksched_t *s, int32_t tidx, int32_t code) {
    if (!s || tidx < 0 || (uint32_t)tidx >= VINOS_MAX_TASKS) return;
    s->tasks[tidx].state = KTASK_EXITED;
    s->tasks[tidx].exit_code = code;
    if (s->current_idx == tidx) s->current_idx = -1;
    rebuild_bitmap(s);
    (void)ksched_pick_next(s);
}
