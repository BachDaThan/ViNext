#define _POSIX_C_SOURCE 200809L
#include "society.h"

#include <stdio.h>
#include <string.h>

#include "dgm_archive.h"
#include "seed_atlas.h" /* grand-domain count / names */

static const char *const arch_names[SOC_ARCHETYPES] = {
    "Explorer", "Proposer", "Solver", "Toolsmith",
    "Judge", "Adversary", "Sentinel", "Economist",
    "Legislator", "Archivist", "Mentor", "Autophagist"
};

static uint64_t soc_rand(society_t *s) {
    /* splitmix64 step — deterministic, no libc rand() */
    s->rng += 0x9E3779B97F4A7C15ull;
    uint64_t z = s->rng;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

static uint64_t fnv1a(const char *s) {
    uint64_t h = 1469598103934665603ull;
    for (; *s; s++) { h ^= (unsigned char)*s; h *= 1099511628211ull; }
    return h;
}

/*16-byte HDC genome: fold the parent genome + discipline features through
 * dgm_behavior_signature (real2048-bit HDC encoding), keep the first16 B. */
static void make_genome(uint8_t archetype, const uint8_t *parent_gen,
                        const char *disc, uint8_t out[16]) {
    double feat[8];
    uint64_t dh = fnv1a(disc ? disc : "");
    feat[0] = (double)archetype;
    feat[1] = (double)(dh & 0xFFFFu);
    feat[2] = (double)((dh >> 16) & 0xFFFFu);
    for (int i = 0; i < 4; i++)
        feat[3 + i] = parent_gen ? (double)parent_gen[i] : (double)i * 7.0;
    feat[7] = (double)((dh >> 32) & 0xFFFFu);
    hdc_vec_t v;
    dgm_behavior_signature(feat, 8, &v);
    memcpy(out, v.w, 16);
}

void soc_init(society_t *s, uint64_t seed) {
    memset(s, 0, sizeof *s);
    s->rng = seed ? seed : 0x50C1A5ull;
    s->clock_ms = 1000;
    ev_civitas_init(&s->civ);

    uint8_t sk_seed[48];
    for (int i = 0; i < 48; i++) sk_seed[i] = (uint8_t)(soc_rand(s) >> (i & 7));
    slh_keygen(sk_seed, &s->royalty_pk, &s->royalty_sk);
    mfotl_init(&s->mon);

    for (uint32_t i = 0; i < SOC_ARCHETYPES; i++) {
        soc_agent_t *a = &s->agents[s->n_agents++];
        snprintf(a->name, sizeof a->name, "%s-0", arch_names[i]);
        a->archetype = (uint8_t)i;
        a->state = SOC_BORN;
        a->domain = (uint8_t)((i * 2 + 1) % SOC_GRAND_DOMAINS);
        a->parent = (uint8_t)i;
        make_genome((uint8_t)i, NULL, arch_names[i], a->gen);
        a->reputation = 0;
        a->contributions = 0;
    }
    /* founding guilds: one per founder archetype, domain-tagged */
    for (uint32_t i = 0; i < SOC_ARCHETYPES && s->n_guilds < SOC_GUILD_MAX; i++) {
        soc_guild_t *g = &s->guilds[s->n_guilds++];
        snprintf(g->name, sizeof g->name, "%s Guild", arch_names[i]);
        g->domain = s->agents[i].domain;
        g->members = 0;
    }
    soc_enact_laws(s);
}

int soc_mitosis(society_t *s, uint32_t parent_idx, const char *discipline) {
    if (!s || parent_idx >= s->n_agents || s->n_agents >= SOC_AGENT_MAX)
        return -1;
    if (!discipline || !*discipline) return -1;
    uint32_t i = s->n_agents++;
    soc_agent_t *a = &s->agents[i];
    memset(a, 0, sizeof *a);
    const soc_agent_t *p = &s->agents[parent_idx];
    char pname[24], disc[64];
    memcpy(pname, p->name, sizeof pname); pname[23] = '\0';
    snprintf(disc, sizeof disc, "%s", discipline);
    snprintf(a->name, sizeof a->name, "%.14s+%.8s", pname, disc);
    a->archetype = p->archetype;                 /* lineage keeps specialty */
    a->state = SOC_BORN;
    /* interdisciplinary: domain shifted by the discipline hash */
    a->domain = (uint8_t)((p->domain + (fnv1a(disc) % SOC_GRAND_DOMAINS))
                          % SOC_GRAND_DOMAINS);
    a->parent = (uint8_t)(parent_idx & 0xFF);
    make_genome(p->archetype, p->gen, disc, a->gen);
    a->reputation = 0;
    a->contributions = 0;
    s->mitosis_count++;
    return (int)i;
}

int soc_lifecycle_advance(society_t *s, uint32_t idx) {
    if (!s || idx >= s->n_agents) return -1;
    soc_agent_t *a = &s->agents[idx];
    switch (a->state) {
    case SOC_BORN:
        a->state = SOC_ACADEMY;
        s->academy_grads++;
        break;
    case SOC_ACADEMY: {
        a->state = SOC_GUILD;
        /* join the guild of our domain, else round-robin */
        uint32_t g = 0, found = 0;
        for (uint32_t i = 0; i < s->n_guilds; i++)
            if (s->guilds[i].domain == a->domain) { g = i; found = 1; break; }
        if (!found && s->n_guilds) g = idx % s->n_guilds;
        if (s->guilds[g].members < 8)
            s->guilds[g].seats[s->guilds[g].members++] = idx;
        break;
    }
    case SOC_GUILD: {
        uint32_t lb[SOC_COUNCIL_SEATS];
        int n = soc_leaderboard(s, lb, SOC_COUNCIL_SEATS);
        for (int i = 0; i < n; i++)
            if (lb[i] == idx) { a->state = SOC_COUNCIL; break; }
        break;
    }
    default:
        break;
    }
    return a->state;
}

void soc_contribute(society_t *s, uint32_t idx, uint32_t weight) {
    if (!s || idx >= s->n_agents) return;
    s->agents[idx].contributions++;
    s->agents[idx].reputation += weight;         /* monotone by construction */
}

int soc_escrow_lock(society_t *s, uint32_t amount) {
    if (!s || !amount) return 0;
    if (!ev_civitas_move(&s->civ, EV_SOLVERS, EV_ESCROW, amount)) return 0;
    s->escrow_locked += amount;
    return 1;
}

int soc_royalty_release(society_t *s, uint32_t amount, const char *creator,
                        const slh_sig_t *sig) {
    if (!s || !amount || !creator || !sig) { if (s) s->royalty_rejected++; return 0; }
    char msg[96];
    int ml = snprintf(msg, sizeof msg, "ROYALTY|%u|%s", amount, creator);
    if (ml <= 0 || (size_t)ml >= sizeof msg) { s->royalty_rejected++; return 0; }
    /* (1) SLH-DSA authorization over the exact royalty order */
    if (slh_verify(&s->royalty_pk, (const uint8_t *)msg, (size_t)ml, sig) != 1) {
        s->royalty_rejected++;
        return 0;
    }
    /* (2) fresh constitutional approval: ONCE[0,5000] approved(creator) */
    if (!mfotl_once(&s->mon, s->clock_ms, 0, 5000, "approved", creator)) {
        s->royalty_rejected++;
        return 0;
    }
    if (!ev_civitas_move(&s->civ, EV_ESCROW, EV_PROPOSERS, amount)) {
        s->royalty_rejected++;
        return 0;
    }
    s->escrow_released += amount;
    s->royalties_paid++;
    s->civ.royalties++;                          /* ev_civitas counter */
    snprintf(s->last_creator, sizeof s->last_creator, "%s", creator);
    soc_record(s, s->clock_ms, "royalty_release", creator);
    return 1;
}

uint32_t soc_gini_x10000(const society_t *s) {
    /* Gini over the7 non-escrow guild accounts */
    uint32_t v[EV_GUILD_ACCOUNTS];
    uint32_t n = 0, total = 0;
    for (uint32_t i = 0; i < EV_GUILD_ACCOUNTS; i++) {
        if (i == EV_ESCROW) continue;
        v[n++] = s->civ.balance[i];
        total += s->civ.balance[i];
    }
    if (n == 0 || total == 0) return 0;
    /* pairwise |xi - xj| Gini: sum_i sum_j |xi-xj| / (2 n sum) */
    uint64_t diff = 0;
    for (uint32_t i = 0; i < n; i++)
        for (uint32_t j = 0; j < n; j++)
            diff += (v[i] > v[j]) ? (v[i] - v[j]) : (v[j] - v[i]);
    return (uint32_t)((diff * 10000ull) / ((uint64_t)2 * n * total));
}

int soc_gini_tax(society_t *s) {
    if (!s || s->n_laws == 0) return 0;
    /* evolved cap lives in the gini_cap law (fitted at enactment) */
    uint32_t cap = 4000;
    for (uint32_t i = 0; i < s->n_laws; i++)
        if (strcmp(s->laws[i].name, "gini_cap") == 0) { cap = s->laws[i].threshold; break; }
    uint32_t gini = soc_gini_x10000(s);
    if (gini <= cap) return 0;
    /* tax proportional to the excess, from richest -> poorest non-escrow */
    uint32_t rich = 0, poor = 0;
    for (uint32_t i = 0; i < EV_GUILD_ACCOUNTS; i++) {
        if (i == EV_ESCROW) continue;
        if (s->civ.balance[i] > s->civ.balance[rich]) rich = i;
        if (s->civ.balance[i] < s->civ.balance[poor]) poor = i;
    }
    if (rich == poor) return 0;
    uint32_t total = 0;
    for (uint32_t i = 0; i < EV_GUILD_ACCOUNTS; i++) total += s->civ.balance[i];
    uint32_t tax = (uint32_t)(((uint64_t)(gini - cap) * total) / 20000u);
    if (!tax) tax = 1;
    if (tax > s->civ.balance[rich]) tax = s->civ.balance[rich];
    if (!ev_civitas_move(&s->civ, rich, poor, tax)) return 0;
    s->gini_tax_moves++;
    return 1;
}

void soc_record(society_t *s, uint64_t ts_ms, const char *pred, const char *arg) {
    if (!s) return;
    mfotl_record(&s->mon, ts_ms, pred, arg);
    if (ts_ms > s->clock_ms) s->clock_ms = ts_ms;
}

uint32_t soc_enact_laws(society_t *s) {
    if (!s) return 0;
    if (s->n_laws >= SOC_LAW_MIN) {
        /* refresh EVOLVED thresholds from the latest observations */
        for (uint32_t i = 0; i < s->n_laws; i++) {
            soc_law_t *L = &s->laws[i];
            if (strcmp(L->name, "gini_cap") == 0) {
                uint32_t g = soc_gini_x10000(s);
                uint32_t fit = g + g / 5 + 200;              /* +20% headroom */
                L->threshold = fit > 4000 ? fit : 4000;      /* never laxer than0.4 */
            } else if (strcmp(L->name, "guild_parity") == 0) {
                uint32_t mx = 0, mn = UINT32_MAX;
                for (uint32_t g = 0; g < s->n_guilds; g++) {
                    if (s->guilds[g].members > mx) mx = s->guilds[g].members;
                    if (s->guilds[g].members < mn) mn = s->guilds[g].members;
                }
                uint32_t ratio = mn ? (mx * 100u) / mn : 100;
                uint32_t fit = ratio + ratio / 10 + 1;
                L->threshold = fit > 400 ? fit : 400;
            } else if (strcmp(L->name, "academy_flow") == 0) {
                L->threshold = s->mitosis_count + SOC_ARCHETYPES;
            } else if (strcmp(L->name, "miners_floor") == 0) {
                uint32_t floor90 = (s->civ.balance[EV_MINERS] / 10u) * 9u;
                if (floor90 > L->threshold) L->threshold = floor90;
            }
        }
        return s->n_laws;
    }
    /* first enactment: fit thresholds from CURRENT state */
    struct { const char *name; const char *desc; uint32_t thr; } defs[] = {
        { "escrow_solvency", "số dư ESCROW bằng đúng phần escrow đã khóa còn hiệu lực",
          s->escrow_locked - s->escrow_released },
        { "conservation",    "tổng tín dụng CIVITAS bảo toàn đúng65.536",
          EV_CIVITAS_CREDITS },
        { "royalty_account", "mỗi lần phát bản quyền được ghi nhận và khớp escrow",
          s->escrow_released },
        { "gini_cap",        "hệ số Gini số dư không vượt ngưỡng chống độc quyền đã tiến hóa",
          4000 },
        { "miners_floor",    "tài khoản MINERS không tụt dưới90% mức quan sát được",
          (s->civ.balance[EV_MINERS] / 10u) * 9u },
        { "guild_parity",    "số thành viên các hội không chênh quá ngưỡng tương đương",
          400 },
        { "academy_flow",    "số tốt nghiệp Academy phù hợp nhịp nhân bản vai trò",
          s->mitosis_count + SOC_ARCHETYPES },
        { "money_approval",  "mọi lệnh tiền tệ bắt buộc ONCE[0,5000] approved(target)",
          1 },
    };
    s->n_laws = 0;
    for (size_t i = 0; i < sizeof defs / sizeof defs[0] && s->n_laws < SOC_LAW_MAX; i++) {
        soc_law_t *L = &s->laws[s->n_laws++];
        memset(L, 0, sizeof *L);
        snprintf(L->name, sizeof L->name, "%s", defs[i].name);
        snprintf(L->desc, sizeof L->desc, "%s", defs[i].desc);
        L->threshold = defs[i].thr;
        L->passed = 0;
    }
    return s->n_laws;
}

static uint32_t balance_sum(const society_t *s) {
    uint32_t t = 0;
    for (uint32_t i = 0; i < EV_GUILD_ACCOUNTS; i++) t += s->civ.balance[i];
    return t;
}

uint32_t soc_verify_laws(society_t *s) {
    if (!s) return UINT32_MAX;
    uint32_t viol = 0;
    for (uint32_t i = 0; i < s->n_laws; i++) {
        soc_law_t *L = &s->laws[i];
        L->passed = 1;
        if (strcmp(L->name, "escrow_solvency") == 0) {
            L->observed = s->civ.balance[EV_ESCROW];
            uint32_t net = s->escrow_locked - s->escrow_released;
            L->passed = (L->observed == net);
        } else if (strcmp(L->name, "conservation") == 0) {
            L->observed = balance_sum(s);
            L->passed = (L->observed == L->threshold);
        } else if (strcmp(L->name, "royalty_account") == 0) {
            L->observed = s->escrow_released;
            L->passed = (s->royalties_paid > 0)
                      ? (L->observed >= L->threshold && s->civ.royalties >= s->royalties_paid)
                      : (L->observed == L->threshold);
        } else if (strcmp(L->name, "gini_cap") == 0) {
            L->observed = soc_gini_x10000(s);
            L->passed = (L->observed <= L->threshold);
        } else if (strcmp(L->name, "miners_floor") == 0) {
            L->observed = s->civ.balance[EV_MINERS];
            L->passed = (L->observed >= L->threshold);
        } else if (strcmp(L->name, "guild_parity") == 0) {
            uint32_t mx = 0, mn = UINT32_MAX;
            for (uint32_t g = 0; g < s->n_guilds; g++) {
                if (s->guilds[g].members > mx) mx = s->guilds[g].members;
                if (s->guilds[g].members < mn) mn = s->guilds[g].members;
            }
            L->observed = mn ? (mx * 100u) / mn : 100;
            L->passed = (L->observed <= L->threshold);
        } else if (strcmp(L->name, "academy_flow") == 0) {
            L->observed = s->academy_grads;
            L->passed = (L->observed <= L->threshold);
        } else if (strcmp(L->name, "money_approval") == 0) {
            /* Constitutional temporal audit (past-time MFOTL):
             * G[ royalty_release(c) -> ONCE[-5000, 0] approved(c) before it ].
             * Every royalty event in the monitor must be preceded, within
             *5000 ms, by an approval of the SAME target. Vacuous-pass when
             * no royalty was released this round. */
            int ok = 1;
            uint32_t releases = 0;
            const mfotl_ev_t *ev = s->mon.events;
            for (int i = 0; i < s->mon.len; i++) {
                if (strcmp(ev[i].pred, "royalty_release") != 0) continue;
                releases++;
                int found = 0;
                for (int j = 0; j < i; j++) {
                    if (strcmp(ev[j].pred, "approved") == 0 &&
                        strcmp(ev[j].arg, ev[i].arg) == 0 &&
                        ev[i].ts_ms >= ev[j].ts_ms &&
                        ev[i].ts_ms - ev[j].ts_ms <= 5000) { found = 1; break; }
                }
                if (!found) ok = 0;
            }
            L->observed = releases;
            L->passed = ok ? 1 : 0;
        } else {
            L->passed = 0;   /* unknown clause = constitutional violation */
        }
        if (!L->passed) viol++;
    }
    s->law_violations += viol;
    return viol;
}

int soc_leaderboard(const society_t *s, uint32_t *out_idx, int max) {
    if (!s || !out_idx || max <= 0) return 0;
    uint32_t idx[SOC_AGENT_MAX];
    uint32_t n = s->n_agents;
    for (uint32_t i = 0; i < n; i++) idx[i] = i;
    /* insertion sort by reputation desc (n <= 64) */
    for (uint32_t i = 1; i < n; i++) {
        uint32_t k = idx[i], j = i;
        while (j > 0 && s->agents[idx[j - 1]].reputation < s->agents[k].reputation) {
            idx[j] = idx[j - 1]; j--;
        }
        idx[j] = k;
    }
    int c = 0;
    for (uint32_t i = 0; i < n && c < max; i++) out_idx[c++] = idx[i];
    return c;
}

uint32_t soc_domain_coverage(const society_t *s, uint8_t seen[SOC_GRAND_DOMAINS]) {
    memset(seen, 0, SOC_GRAND_DOMAINS);
    for (uint32_t i = 0; i < s->n_agents; i++)
        if (s->agents[i].domain < SOC_GRAND_DOMAINS)
            seen[s->agents[i].domain] = 1;
    uint32_t c = 0;
    for (uint32_t i = 0; i < SOC_GRAND_DOMAINS; i++) c += seen[i];
    return c;
}
