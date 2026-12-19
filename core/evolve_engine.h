#ifndef VINEXT_EVOLVE_ENGINE_H
#define VINEXT_EVOLVE_ENGINE_H

#include <stdint.h>

#define EV_OMNI_GRAPH_VERSION 1u
#define EV_OMNI_GRAPH_VERTICES 4u

#define EV_DYNAMIC_VERSION 2u
#define EV_DYNAMIC_TRIALS 5u
#define EV_DYNAMIC_BUDGET 256u

static inline int ev_dynamic_zpd(unsigned solved) {
    return solved >= 1 && solved <= 4;
}

/* One credit epoch per bounded curriculum. Escrow is not a guild. */
enum ev_guild {
    EV_MINERS, EV_PROPOSERS, EV_SOLVERS, EV_TOOLSMITHS, EV_JUDGES,
    EV_GOVERNORS, EV_ESCROW, EV_GUILD_ACCOUNTS
};
#define EV_CIVITAS_VERSION 1u
#define EV_CIVITAS_CREDITS 65536u

typedef struct {
    uint32_t balance[EV_GUILD_ACCOUNTS];
    uint32_t transfers, bounties, accepted, royalties, penalties, reallocations;
} ev_civitas_t;

static inline void ev_civitas_init(ev_civitas_t *ledger) {
    *ledger = (ev_civitas_t){0};
    ledger->balance[EV_GOVERNORS] = EV_CIVITAS_CREDITS;
}

static inline int ev_civitas_move(ev_civitas_t *ledger, unsigned from, unsigned to, uint32_t amount) {
    if (!ledger || from >= EV_GUILD_ACCOUNTS || to >= EV_GUILD_ACCOUNTS || from == to || !amount ||
        ledger->balance[from] < amount || UINT32_MAX - ledger->balance[to] < amount ||
        ledger->transfers == UINT32_MAX) return 0;
    ledger->balance[from] -= amount;
    ledger->balance[to] += amount;
    ++ledger->transfers;
    return 1;
}

#endif
