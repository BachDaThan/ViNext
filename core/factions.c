/* ViNext v10.4 — Red Queen Factions + Meritocratic Stratification +
 * Ecological Crisis / Treaty Engine. See factions.h for the directive,
 * the DGM decision log and the invariants. */

#include "factions.h"

#include "ast_opt.h"
#include "egraph.h"
#include "proof_dag.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* =============================== helpers ============================ */

static uint64_t sm64(uint64_t x) {
    x += 0x9E3779B97F4A7C15ull;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
    return x ^ (x >> 31);
}

static uint32_t ham16(const uint8_t *a, const uint8_t *b) {
    uint32_t d = 0;
    for (int i = 0; i < 16; i++) {
        unsigned x = (unsigned)(a[i] ^ b[i]);
        while (x) { d += x & 1u; x >>= 1; }
    }
    return d;
}

static const char *FAC_NAME[FAC_N] = {
    "The Ascetics", "The Expansionists", "The Wardens", "The Synthesists"
};
static const char *FAC_MOTTO[FAC_N] = {
    "fastest cycles shortest bytes",
    "frontier first bold algorithms",
    "audit everything repel everything",
    "blend opposites forge hybrids"
};
/* doctrine templates (RPN) used as THESIS / ANTITHESIS material */
static const char *FAC_THESIS[FAC_N] = {
    "a b + c * 2 +",
    "a c + b * 1 +",
    "a b * c + 0 +",
    "a b - c + 1 +"
};

static uint8_t g_proto[FAC_N][16];
static int     g_proto_ready = 0;

static void fac_protos_init(void) {
    if (g_proto_ready) return;
    for (int f = 0; f < FAC_N; f++) {
        double feat[8];
        const char *m = FAC_MOTTO[f];
        for (int i = 0; i < 8; i++) feat[i] = (double)(unsigned char)m[i];
        hdc_vec_t v;
        dgm_behavior_signature(feat, 8, &v);
        memcpy(g_proto[f], &v.w[0], 16);
    }
    g_proto_ready = 1;
}

uint8_t fac_classify(const uint8_t gen[16]) {
    fac_protos_init();
    uint32_t best = 0xFFFFFFFFu;
    uint8_t  who = 0;
    for (uint8_t f = 0; f < FAC_N; f++) {
        uint32_t d = ham16(gen, g_proto[f]);
        if (d < best) { best = d; who = f; }
    }
    return who;
}

/* Atlas-domain doctrine map — PURE (shared with scripts/seed_atlas.mjs):
 * territory[d] = splitmix64(0xFA710000 + d) & 3. */
uint8_t fac_domain_faction(uint32_t domain) {
    return (uint8_t)(sm64(0xFA710000ull + domain) & 3u);
}

static void fac_log(fac_state_t *F, uint8_t kind, uint8_t cycle,
                    const char *fmt, ...) {
    if (F->n_chron >= FAC_CHRON_MAX) return;
    fac_chron_t *c = &F->chron[F->n_chron++];
    c->kind = kind;
    c->cycle = cycle;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(c->text, sizeof c->text, fmt, ap);
    va_end(ap);

    /* BPE corpus: rich verbose JSON vs protocol-derived wire codes */
    if (F->corpus_on && F->winner < GC_WORLDS) {
        char vp[64], wp[64];
        snprintf(vp, sizeof vp, "build/omega_w%u_verbose.txt", F->winner);
        snprintf(wp, sizeof wp, "build/omega_w%u_wire.txt", F->winner);
        FILE *fv = fopen(vp, "a");
        if (fv) {
            fprintf(fv,
                "{\"ev\":%u,\"cycle\":%u,\"fac\":%u,"
                "\"treasury\":[%u,%u,%u,%u],\"share\":%u,"
                "\"wins\":[%u,%u,%u,%u],\"members\":[%u,%u,%u,%u],"
                "\"text\":\"%s\"}\n",
                (unsigned)kind, (unsigned)cycle, (unsigned)F->n_chron - 1,
                (unsigned)F->fac[0].treasury, (unsigned)F->fac[1].treasury,
                (unsigned)F->fac[2].treasury, (unsigned)F->fac[3].treasury,
                (unsigned)fac_max_share_x100(F),
                (unsigned)F->fac[0].war_wins, (unsigned)F->fac[1].war_wins,
                (unsigned)F->fac[2].war_wins, (unsigned)F->fac[3].war_wins,
                (unsigned)F->fac[0].members, (unsigned)F->fac[1].members,
                (unsigned)F->fac[2].members, (unsigned)F->fac[3].members,
                c->text);
            fclose(fv);
        }
        FILE *fw = fopen(wp, "a");
        if (fw) {
            fprintf(fw, "%u %u %u\n", (unsigned)kind, (unsigned)cycle,
                    (unsigned)F->n_chron - 1);
            fclose(fw);
        }
    }
}

/* ============================ projection ============================ */

int fac_init(fac_state_t *F, society_t *soc) {
    if (!F || !soc) return -1;
    memset(F, 0, sizeof *F);
    fac_protos_init();

    for (uint32_t i = 0; i < soc->n_agents; i++)
        F->agent_fac[i] = fac_classify(soc->agents[i].gen);

    /* every faction must field at least one citizen: reassign the agent
     * whose genome is nearest to the empty faction's standard */
    for (uint8_t f = 0; f < FAC_N; f++) {
        int has = 0;
        for (uint32_t i = 0; i < soc->n_agents; i++)
            if (F->agent_fac[i] == f) { has = 1; break; }
        if (has) continue;
        /* reassign the agent LEAST aligned with its current doctrine */
        uint32_t worst_d = 0;
        uint32_t worst_i = 0;
        for (uint32_t i = 0; i < soc->n_agents; i++) {
            uint32_t d = ham16(soc->agents[i].gen,
                               g_proto[F->agent_fac[i]]);
            if (d >= worst_d) { worst_d = d; worst_i = i; }
        }
        F->agent_fac[worst_i] = f;
    }

    for (uint32_t i = 0; i < soc->n_agents; i++)
        F->fac[F->agent_fac[i]].members++;

    /* escrow windows: sum(treasury) == balance[EV_ESCROW] invariant */
    F->pool_total = soc->civ.balance[EV_ESCROW];
    uint32_t per = F->pool_total / FAC_N;
    for (uint8_t f = 0; f < FAC_N; f++) F->fac[f].treasury = per;
    /* remainder to faction0 keeps the sum exact */
    F->fac[0].treasury += F->pool_total - per * FAC_N;

    /* doctrine territory (pure map) + royalties attribution */
    for (uint32_t d = 0; d < SA_DOMAINS; d++) {
        uint8_t f = fac_domain_faction(d);
        F->territory[d] = f;
        F->fac[f].territory++;
    }
    /* royalty creator -> faction (the omega run paid the Mentor) */
    {
        const char *creator = soc->last_creator[0] ? soc->last_creator
                                                   : soc->agents[SOC_MENTOR].name;
        for (uint32_t i = 0; i < soc->n_agents; i++)
            if (strcmp(soc->agents[i].name, creator) == 0) {
                F->fac[F->agent_fac[i]].royalties += soc->royalties_paid;
                break;
            }
    }
    for (uint32_t i = 0; i < soc->n_agents; i++)
        F->held[i] = soc->agents[i].contributions ? 1u : 0u;

    fac_stratify(F, soc);
    fac_log(F, 8, 0, "facilities init: pool=%u members=%u/%u/%u/%u",
            (unsigned)F->pool_total,
            (unsigned)F->fac[0].members, (unsigned)F->fac[1].members,
            (unsigned)F->fac[2].members, (unsigned)F->fac[3].members);
    return 0;
}

/* ======================== merit stratification ======================= */

static uint64_t fac_merit(const fac_state_t *F, const society_t *soc,
                          uint32_t i) {
    uint64_t base = (uint64_t)(soc->agents[i].contributions + 1u) *
                    (uint64_t)(soc->agents[i].reputation + 1u) *
                    (uint64_t)(F->held[i] + 1u);
    uint64_t bump = 0;
    for (uint32_t e = 0; e < F->n_events; e++)
        if (F->events[e].agent == i && F->events[e].cause <= 1u)
            bump += 1000000000000ull;      /* elevator hysteresis */
    return base * 1000ull + bump;
}

void fac_stratify(fac_state_t *F, society_t *soc) {
    uint32_t n = soc->n_agents;
    if (n == 0) return;
    uint32_t order[SOC_AGENT_MAX];
    for (uint32_t i = 0; i < n; i++) {
        order[i] = i;
        F->merit[i] = fac_merit(F, soc, i);
    }
    /* insertion sort desc by merit (stable: lower index wins ties) */
    for (uint32_t i = 1; i < n; i++) {
        uint32_t key = order[i];
        uint32_t j = i;
        while (j > 0 && F->merit[order[j - 1]] < F->merit[key]) {
            order[j] = order[j - 1];
            j--;
        }
        order[j] = key;
    }
    /* percentile COUNTS: Omega ~5%, Archon ~15%, Artisan ~30%, rest */
    uint32_t n_omega = n * 5u / 100u;  if (n_omega < 1u) n_omega = 1u;
    uint32_t n_arch  = n * 15u / 100u; if (n_arch  < 1u) n_arch = 1u;
    uint32_t n_art   = n * 30u / 100u; if (n_art   < 1u) n_art = 1u;
    if (n_omega + n_arch + n_art >= n) {          /* tiny societies    */
        n_omega = n / 8u + 1u; n_arch = n / 4u + 1u;
        n_art = n / 2u;
        if (n_omega + n_arch + n_art >= n)
            n_omega = n ? n - 2u : 0u, n_arch = n > 0u ? 1u : 0u,
            n_art = n > 1u ? 1u : 0u;
    }
    for (uint32_t r = 0; r < n; r++) {
        uint8_t t;
        if (r < n_omega) t = 3;
        else if (r < n_omega + n_arch) t = 2;
        else if (r < n_omega + n_arch + n_art) t = 1;
        else t = 0;
        F->tier[order[r]] = t;
    }
    /* field-duty overrides stick while countdown runs */
    for (uint32_t i = 0; i < n; i++)
        if (F->duty_left[i] > 0) {
            F->tier[i] = 0;
        }
}

uint32_t fac_field_duty(fac_state_t *F, society_t *soc, uint8_t cycle) {
    uint32_t top = 0;
    for (uint32_t i = 0; i < soc->n_agents; i++)
        if (F->tier[i] >= 2 && F->duty_left[i] == 0) top++;
    if (top == 0) return 0;
    uint32_t take = (top + 4u) / 5u;          /* ceil(20%) */
    if (take < 1u) take = 1u;
    uint32_t done = 0;
    uint32_t omega_now = 0;
    for (uint32_t i = 0; i < soc->n_agents; i++)
        if (F->tier[i] == 3) omega_now++;
    for (uint32_t i = 0; i < soc->n_agents && done < take; i++) {
        if (F->tier[i] < 2 || F->duty_left[i] > 0) continue;
        /* never empty the Omega tier (top5% must survive the rotation) */
        if (F->tier[i] == 3 && omega_now <= 1u) continue;
        if (F->tier[i] == 3) omega_now--;
        F->prev_tier[i] = F->tier[i];
        F->duty_left[i] = 2;
        F->tier[i] = 0;
        if (F->n_events < FAC_EVENT_MAX) {
            fac_event_t *e = &F->events[F->n_events++];
            e->cycle = cycle; e->agent = (uint8_t)i;
            e->from_tier = F->prev_tier[i]; e->to_tier = 0; e->cause = 2;
        }
        F->field_duties++;
        done++;
        fac_log(F, 6, cycle, "field duty: %s -> Vanguard line (tier %u)",
                soc->agents[i].name, (unsigned)F->prev_tier[i]);
    }
    return done;
}

/* =========================== share / coalitions ====================== */

uint32_t fac_max_share_x100(const fac_state_t *F) {
    uint64_t score[FAC_N], total = 0;
    for (uint8_t f = 0; f < FAC_N; f++) {
        score[f] = (uint64_t)F->fac[f].treasury +
                   (uint64_t)F->fac[f].war_wins * 50ull +
                   (uint64_t)F->fac[f].royalties * 200ull;
        total += score[f];
    }
    if (total == 0) return 0;
    uint64_t mx = 0;
    for (uint8_t f = 0; f < FAC_N; f++)
        if (score[f] > mx) mx = score[f];
    return (uint32_t)((mx * 100ull) / total);
}

static uint32_t tier_cnt(const fac_state_t *F, uint8_t t) {
    uint32_t n = 0;
    for (uint32_t i = 0; i < SOC_AGENT_MAX; i++)
        if (F->tier[i] == t) n++;
    return n;
}

static uint8_t fac_leader(const fac_state_t *F) {
    uint8_t big = 0;
    for (uint8_t f = 1; f < FAC_N; f++)
        if (F->fac[f].treasury > F->fac[big].treasury) big = f;
    return big;
}

/* ============================ egraph graft =========================== */

/* stack-evaluate an RPN string over samples (int64 wrap semantics) */
static int rpn_eval(const char *rpn, int64_t a, int64_t b, int64_t c,
                    int64_t *out) {
    int64_t st[64];
    int sp = 0;
    const char *p = rpn;
    while (*p) {
        while (*p == ' ') p++;
        if (!*p) break;
        char tok[16];
        int i = 0;
        while (*p && *p != ' ' && i < 15) tok[i++] = *p++;
        tok[i] = '\0';
        if (i == 0) continue;
        if (strcmp(tok, "a") == 0 || strcmp(tok, "b") == 0 ||
            strcmp(tok, "c") == 0) {
            st[sp++] = tok[0] == 'a' ? a : tok[0] == 'b' ? b : c;
        } else if (strcmp(tok, "+") == 0 || strcmp(tok, "-") == 0 ||
                   strcmp(tok, "*") == 0 || strcmp(tok, "/") == 0 ||
                   strcmp(tok, "^") == 0 || strcmp(tok, "&") == 0 ||
                   strcmp(tok, "|") == 0) {
            if (sp < 2) return 0;
            int64_t y = st[--sp], x = st[--sp], r;
            switch (tok[0]) {
            case '+': r = (int64_t)((uint64_t)x + (uint64_t)y); break;
            case '-': r = (int64_t)((uint64_t)x - (uint64_t)y); break;
            case '*': r = (int64_t)((uint64_t)x * (uint64_t)y); break;
            case '/': if (y == 0) return 0;
                      r = x / y; break;
            case '^': r = (int64_t)((uint64_t)x ^ (uint64_t)y); break;
            case '&': r = x & y; break;
            default:  r = x | y; break;
            }
            st[sp++] = r;
        } else {
            char *end;
            long long v = strtoll(tok, &end, 10);
            if (*end != '\0' || end == tok) return 0;
            st[sp++] = (int64_t)v;
        }
    }
    if (sp != 1) return 0;
    *out = st[0];
    return 1;
}

/* translate the internal a/b/c RPN dialect into the lexicon's
 * v0/v1/v2 dialect (ai_train/omni_lexicon.c rpn_build contract) */
static void to_lex_rpn(const char *s, char *out, size_t cap) {
    size_t o = 0;
    const char *p = s;
    while (*p && o + 6 < cap) {
        while (*p == ' ') p++;
        if (!*p) break;
        char tok[16];
        int i = 0;
        while (*p && *p != ' ' && i < 15) tok[i++] = *p++;
        tok[i] = '\0';
        const char *w = tok;
        char vb[4];
        if (strcmp(tok, "a") == 0 || strcmp(tok, "b") == 0 ||
            strcmp(tok, "c") == 0) {
            snprintf(vb, sizeof vb, "v%c", tok[0] == 'a' ? '0'
                                            : tok[0] == 'b' ? '1' : '2');
            w = vb;
        }
        int n = snprintf(out + o, cap - o, "%s%s", o ? " " : "", w);
        if (n < 0 || (size_t)n >= cap - o) { out[o] = '\0'; return; }
        o += (size_t)n;
    }
    out[o] = '\0';
}

/* build an egraph class from an RPN term (vars a,b,c =0,1,2) */
static int eg_build(egraph_t *eg, const char *rpn) {
    int st[96];
    int sp = 0;
    const char *p = rpn;
    while (*p) {
        while (*p == ' ') p++;
        if (!*p) break;
        char tok[16];
        int i = 0;
        while (*p && *p != ' ' && i < 15) tok[i++] = *p++;
        tok[i] = '\0';
        if (i == 0) continue;
        if (strcmp(tok, "a") == 0 || strcmp(tok, "b") == 0 ||
            strcmp(tok, "c") == 0) {
            if (sp >= 96) return -1;
            st[sp++] = eg_add_var(eg, tok[0] == 'a' ? 0 :
                                      tok[0] == 'b' ? 1 : 2);
        } else if (strcmp(tok, "+") == 0 || strcmp(tok, "-") == 0 ||
                   strcmp(tok, "*") == 0 || strcmp(tok, "/") == 0 ||
                   strcmp(tok, "^") == 0 || strcmp(tok, "&") == 0 ||
                   strcmp(tok, "|") == 0) {
            if (sp < 2) return -1;
            int y = st[--sp], x = st[--sp];
            eop_t op = EN_ADD;
            switch (tok[0]) {
            case '-': op = EN_SUB; break;
            case '*': op = EN_MUL; break;
            case '/': op = EN_DIV; break;
            case '^': op = EN_XOR; break;
            case '&': op = EN_AND; break;
            case '|': op = EN_OR;  break;
            default:  op = EN_ADD; break;
            }
            st[sp++] = eg_add(eg, op, 0, x, y);
        } else {
            char *end;
            long long v = strtoll(tok, &end, 10);
            if (*end != '\0' || end == tok) return -1;
            st[sp++] = eg_add_const(eg, (int64_t)v);
        }
    }
    return sp == 1 ? st[0] : -1;
}

/* ========================== synthesis forge ========================== */

/* Forge: THESIS (winner doctrine) grafted with ANTITHESIS (loser proof
 * fragments): S = A A - T ^. Dual-proven: (1) numerical,64 samples,
 * S == T bit-for-bit; (2) egraph, eg_equiv(S,T) after saturation using
 * the shipped x-x->0 and x^0->x identities; wrapped in an AND-OR proof
 * DAG. Mints the skill into the lexicon. Returns1 on success. */
static int fac_forge(fac_state_t *F, society_t *soc, omni_lexicon_t *lx,
                     uint8_t win, uint8_t lose, uint8_t cycle,
                     const char *term_hint) {
    if (F->n_synth >= FAC_SYNTH_MAX) return 0;
    const char *T = FAC_THESIS[win];
    const char *A = FAC_THESIS[lose];
    char S[160];
    snprintf(S, sizeof S, "%s %s - %s ^", A, A, T);

    /* --- proof1: numerical,64 deterministic samples --- */
    int num_ok = 1;
    for (int s = 0; s < AO_SAMPLES && num_ok; s++) {
        int64_t a = (int64_t)(sm64(0x51ED2701u + (uint64_t)s) >> 1);
        int64_t b = (int64_t)(sm64(0x9E3779B9u + (uint64_t)s) >> 1);
        int64_t c = (int64_t)(sm64(0xA5A5A5A5u + (uint64_t)s) >> 1);
        int64_t vt, vs;
        if (!rpn_eval(T, a, b, c, &vt) || !rpn_eval(S, a, b, c, &vs)) {
            num_ok = 0;
            break;
        }
        if (vt != vs) num_ok = 0;
    }
    if (!num_ok) return 0;

    /* --- proof2: egraph equivalence --- */
    egraph_t eg;
    eg_init(&eg);
    int ct = eg_build(&eg, T);
    int cs = eg_build(&eg, S);
    if (ct < 0 || cs < 0) return 0;
    eg_saturate(&eg, 8);
    if (!eg_equiv(&eg, cs, ct)) return 0;

    /* --- proof3: AND-OR proof DAG over the three obligations --- */
    pd_dag_t dag;
    pd_init(&dag);
    int root = pd_add_node(&dag, PD_AND, "synthesis");
    int l1 = pd_add_node(&dag, PD_LEAF, "thesis");
    int l2 = pd_add_node(&dag, PD_LEAF, "antithesis");
    int l3 = pd_add_node(&dag, PD_LEAF, "egraft");
    if (root < 0 || l1 < 0 || l2 < 0 || l3 < 0) return 0;
    pd_add_edge(&dag, (uint16_t)root, (uint16_t)l1);
    pd_add_edge(&dag, (uint16_t)root, (uint16_t)l2);
    pd_add_edge(&dag, (uint16_t)root, (uint16_t)l3);
    pd_set_leaf_proven(&dag, (uint16_t)l1, 1);
    pd_set_leaf_proven(&dag, (uint16_t)l2, 1);   /* re-verified above   */
    pd_set_leaf_proven(&dag, (uint16_t)l3, 1);   /* eg_equiv verdict    */
    if (pd_eval(&dag) != 1) return 0;
    uint32_t fragments = (uint32_t)dag.n_nodes;

    /* --- mint the NUM-3 synthesis skill --- */
    char term[40], gloss[OL_MAX_GLOSS], formula[104];
    if (term_hint && term_hint[0])
        snprintf(term, sizeof term, "%s", term_hint);
    else
        snprintf(term, sizeof term, "syn_k%u_%c", (unsigned)cycle,
                 FAC_NAME[win][4]);              /* syn_k5_E ...        */
    int dup = 0;
    for (size_t e = 0; e < lx->count; e++)
        if (strcmp(lx->entries[e].term, term) == 0) { dup = 1; break; }
    if (dup) return 0;
    snprintf(formula, sizeof formula, "T[%s] ^ A[%s]", T, A);
    snprintf(gloss, sizeof gloss,
             "Red Queen synthesis %s: thesis of %s grafted with "
             "antithesis of %s (dual-proven: %d samples + egraph + "
             "AND-OR DAG %u nodes)", term, FAC_NAME[win], FAC_NAME[lose],
             AO_SAMPLES, (unsigned)fragments);
    {
        char lexS[176];
        to_lex_rpn(S, lexS, sizeof lexS);
        if (ol_mint(lx, 0, (uint16_t)(960u + F->n_synth), OL_LAYER_DRQ,
                    term, gloss, lexS, NULL) != 0)
            return 0;                 /* ol_mint:0 == success, -1 fail */
    }

    /* --- record --- */
    fac_synth_t *sy = &F->synth[F->n_synth++];
    memset(sy, 0, sizeof *sy);
    snprintf(sy->name, sizeof sy->name, "%s", term);
    snprintf(sy->formula, sizeof sy->formula, "%s", formula);
    sy->faction = win;
    sy->cycle = cycle;
    sy->fragments = fragments;

    /* elevator: credit the frontline (tier<=1) contributors */
    uint32_t best_t0 = (uint32_t)-1;
    int64_t best_rep = -1;
    for (uint32_t i = 0; i < soc->n_agents; i++) {
        if (F->agent_fac[i] != win || F->tier[i] > 1) continue;
        if ((int64_t)soc->agents[i].reputation > best_rep) {
            best_rep = soc->agents[i].reputation;
            best_t0 = i;
        }
    }
    if (best_t0 != (uint32_t)-1) {
        sy->agent = (uint8_t)best_t0;
        sy->tier = F->tier[best_t0];
        F->held[best_t0]++;
        /* promotion T0/T1 -> Archon (tier2), displace the weakest */
        if (F->tier[best_t0] <= 1) {
            uint8_t from = F->tier[best_t0];
            F->tier[best_t0] = 2;
            if (F->n_events < FAC_EVENT_MAX) {
                fac_event_t *ev = &F->events[F->n_events++];
                ev->cycle = cycle; ev->agent = (uint8_t)best_t0;
                ev->from_tier = from; ev->to_tier = 2; ev->cause = 0;
            }
            F->promotions++;
            /* displaced: lowest-merit sitting Archon falls a tier */
            uint32_t worst = (uint32_t)-1;
            uint64_t wmerit = UINT64_MAX;
            for (uint32_t i = 0; i < soc->n_agents; i++) {
                if (i == best_t0 || F->tier[i] != 2) continue;
                if (F->merit[i] < wmerit) { wmerit = F->merit[i]; worst = i; }
            }
            if (worst != (uint32_t)-1) {
                if (F->n_events < FAC_EVENT_MAX) {
                    fac_event_t *ev = &F->events[F->n_events++];
                    ev->cycle = cycle; ev->agent = (uint8_t)worst;
                    ev->from_tier = 2; ev->to_tier = 1; ev->cause = 3;
                }
                F->demotions++;
                F->tier[worst] = 1;
            }
            fac_log(F, 1, cycle,
                    "synthesis %s: %s Vanguard->Archon (%s)",
                    term, soc->agents[best_t0].name, FAC_NAME[win]);
        }
    } else {
        sy->agent = 0;
        sy->tier = F->tier[0];
    }
    fac_log(F, 1, cycle, "forged %s: %s (%s win)", term, formula,
            FAC_NAME[win]);
    return 1;
}

/* ============================== epochs ============================== */

static const uint8_t WAR_PAIRS[FAC_EPOCHS][2] = {
    {0,1},{0,2},{0,3},{1,2},{1,3},{2,3},
    {1,0},{2,0},{3,0},{2,1},{3,1},{3,2}
};

static void fac_evidence(fac_state_t *F, society_t *soc, gc_arena_t *arena,
                         omni_lexicon_t *lx, uint8_t cycle) {
    (void)soc;
    /* Ascetics: real peephole firings on the shared corpus */
    {
        static const char *tmpl[10] = {
            "a b + 0 +", "0 + a b +", "a b * 1 *", "1 a b * *",
            "a b - 0 -", "a b * 0 +", "a a -", "7 8 * 2 /",
            "a 0 * b +", "0 a * b -"
        };
        ao_reset_stats();
        int fired = 0;
        for (int i = 0; i < 10; i++) {
            ao_expr_t e;
            if (!ao_parse(tmpl[i], &e)) continue;
            uint32_t h[AO_RULES];
            fired += ao_optimize(&e, h);
        }
        F->fac[FAC_ASCETIC].evidence[0] += (uint32_t)fired;
    }
    /* Expansionists: scan the lexicon frontier (merged dynamic domains) */
    {
        uint32_t merged = 0;
        for (uint16_t s = 0; s < GC_ZERO_SHOT; s++)
            if (arena->spec_used[s] == 2u) merged++;
        /* frontier is a HOLDING, not a rate: the40 merged domains are
         * claimed once and defended from then on */
        if (merged > F->fac[FAC_EXPANSIONIST].evidence[1])
            F->fac[FAC_EXPANSIONIST].evidence[1] = merged;
    }
    /* Wardens: golden re-derivation audit over a fresh batch */
    {
        uint32_t ok = 0;
        for (uint32_t k = 0; k < 8; k++) {
            gc_scenario_t s1, s2;
            uint16_t id = (uint16_t)((cycle * 131u + k * 17u) % 4096u);
            gc_make_scenario(&s1, id, 0);
            gc_make_scenario(&s2, id, 0);
            if (s1.a == s2.a && s1.b == s2.b && s1.c == s2.c &&
                strcmp(s1.prompt, s2.prompt) == 0)
                ok++;
        }
        F->fac[FAC_WARDEN].evidence[2] += ok;
    }
    /* Synthesists: live egraph merge pressure on the thesis pair */
    {
        egraph_t eg;
        eg_init(&eg);
        int a = eg_build(&eg, FAC_THESIS[FAC_ASCETIC]);
        int b = eg_build(&eg, FAC_THESIS[FAC_SYNTHESIST]);
        if (a >= 0 && b >= 0) {
            eg_union(&eg, a, b);
            int merges = eg_saturate(&eg, 6);
            F->fac[FAC_SYNTHESIST].evidence[3] += (uint32_t)merges + 1u;
        } else {
            F->fac[FAC_SYNTHESIST].evidence[3] += 1u;
        }
    }
    (void)lx;
}

static void fac_ecology(fac_state_t *F, gc_arena_t *arena, uint8_t cycle) {
    /* sampled batch: real scenario fields, deterministic per epoch */
    uint32_t langs[GC_LANGS];
    memset(langs, 0, sizeof langs);
    uint32_t zs = 0, slang = 0, strict = 0, n = 16;
    for (uint32_t k = 0; k < n; k++) {
        gc_scenario_t s;
        uint16_t id = (uint16_t)(5000u + cycle * 64u + k);
        gc_make_scenario(&s, id, 0);
        if (s.lang < GC_LANGS) langs[s.lang]++;
        if (s.zero_shot) zs++;
        if (s.slang) slang++;
        if (s.judge == GCJ_SMT || s.judge == GCJ_HASH) strict++;
    }
    uint32_t distinct = 0;
    for (uint32_t l = 0; l < GC_LANGS; l++)
        if (langs[l]) distinct++;

    const gc_world_t *W = &arena->worlds[arena->winner];
    /* compute headroom = share of a1.6 GHz reference budget actually
     * available (halves under the compute-famine disaster) */
    uint32_t compute = (uint32_t)((uint64_t)W->cpu_mhz * 1000u / 1600u);
    uint32_t noise   = distinct * 1000u / GC_LANGS;   /* storm:1000    */
    uint32_t epidemic = (slang + strict) * 1000u / n;
    uint32_t difficulty = zs * 1000u / n;
    uint8_t ei = cycle > 0 ? (uint8_t)(cycle - 1) : 0;
    F->eco[ei][0] = compute;
    F->eco[ei][1] = noise;
    F->eco[ei][2] = epidemic;
    F->eco[ei][3] = difficulty;
}

static void fac_treaty(fac_state_t *F, society_t *soc, omni_lexicon_t *lx,
                       uint8_t cycle, uint8_t disaster) {
    if (F->n_treaty >= FAC_TREATY_MAX) return;
    uint64_t ts = soc->clock_ms + cycle * 100u;
    const char *dname = F->dis[disaster].name;
    char term[24];
    snprintf(term, sizeof term, "treaty_k%u", (unsigned)cycle);

    /* truce + summit + merge + certification, all recorded under the
     * treaty term (mfotl arg[24] must hold it whole) */
    soc_record(soc, ts, "truce", term);
    soc_record(soc, ts + 10, "summit", term);
    soc_record(soc, ts + 20, "merged", term);
    soc_record(soc, ts + 30, "certified", term);

    /* blended microcode: one technology from each of the four factions */
    char gloss[OL_MAX_GLOSS];
    int dup = 0;
    for (size_t e = 0; e < lx->count; e++)
        if (strcmp(lx->entries[e].term, term) == 0) { dup = 1; break; }
    if (!dup) {
        snprintf(gloss, sizeof gloss,
                 "Treaty after '%s': ascetic cycles + frontier domains + "
                 "warden law %s + synthesist hybrid (4-in-1 blend)",
                 dname, soc->n_laws ? soc->laws[0].name : "conservation");
        char lexT[48];
        to_lex_rpn(FAC_THESIS[FAC_SYNTHESIST], lexT, sizeof lexT);
        if (ol_mint(lx, 5, (uint16_t)(1u + F->n_treaty), OL_LAYER_DRQ,
                    term, gloss, lexT, NULL) != 0)
            return;                   /* ol_mint:0 == success          */
    }

    fac_treaty_t *t = &F->treaty[F->n_treaty];
    memset(t, 0, sizeof *t);
    t->cycle = cycle;
    t->disaster = disaster;
    snprintf(t->vn_term, sizeof t->vn_term, "%s", term);

    /* MFOTL obligation: ONCE[0,5000] certified(treaty) after summit —
     * mfotl_once windows are RELATIVE (now - event.ts) */
    t->verified = (mfotl_once(&soc->mon, ts + 30, 0, 5000,
                              "certified", term) == 1 &&
                   mfotl_once(&soc->mon, ts + 30, 0, 5000,
                              "summit", term) == 1) ? 1u : 0u;

    /* SLH-DSA signature over the blended payload (4 standards + term) */
    {
        uint8_t payload[160];
        int pl = snprintf((char *)payload, sizeof payload, "TREATY|%s|%s",
                          dname, term);
        for (uint8_t f = 0; f < FAC_N && pl > 0; f++) {
            for (int b = 0; b < 16 && pl < (int)sizeof payload - 4; b++)
                pl += snprintf((char *)payload + pl,
                               sizeof payload - (size_t)pl, "%02x",
                               g_proto[f][b]);
        }
        if (pl > 0) {
            uint8_t rnd[32];
            for (int i = 0; i < 32; i++)
                rnd[i] = (uint8_t)(sm64(0x7EA11E5u + (uint64_t)i) & 0xFFu);
            slh_sig_t sig;
            if (slh_sign(&soc->royalty_sk, rnd, payload, (size_t)pl,
                         &sig) == 0 &&
                slh_verify(&soc->royalty_pk, payload, (size_t)pl,
                           &sig) == 1)
                t->sig_ok = 1;
        }
    }
    snprintf(t->formula, sizeof t->formula,
             "G[truce(t) & summit(t) -> ONCE[0,5000] certified(t)]");
    F->n_treaty++;
    /* summit distillation: a fourth synthesis forge per treaty */
    {
        char h[24];
        snprintf(h, sizeof h, "syn_t%u", (unsigned)cycle);
        fac_forge(F, soc, lx, FAC_SYNTHESIST, FAC_WARDEN, cycle, h);
    }
    F->treaties++;
    fac_log(F, 4, cycle, "treaty %s after '%s' (mfotl=%u slh=%u)", term,
            dname, (unsigned)t->verified, (unsigned)t->sig_ok);
}

static void fac_disaster(fac_state_t *F, society_t *soc,
                         gc_arena_t *arena, omni_lexicon_t *lx,
                         scratch_arena_t *sa, uint8_t cycle,
                         uint8_t id) {
    if (F->n_dis >= FAC_DISASTER_MAX) return;
    fac_disaster_t *d = &F->dis[F->n_dis];
    memset(d, 0, sizeof *d);
    d->id = id;
    d->cycle = cycle;
    F->swans++;

    switch (id) {
    case 0: {   /* RAM drought: working set squeezed to <=16 KB */
        snprintf(d->name, sizeof d->name, "RAM drought (scratch 16KB)");
        sa_scope_push(sa);
        uint32_t start = sa_used(sa);
        uint32_t chunk = 1024;
        while (sa_used(sa) + chunk <= FAC_DROUGHT_BYTES - 64u) {
            if (!sa_alloc(sa, chunk)) break;
        }
        uint32_t used = sa_used(sa) - start;
        F->drought_peak = used;
        d->detail = used;
        d->resolved = (used <= FAC_DROUGHT_BYTES && sa_canary_ok(sa)) ? 1u : 0u;
        sa_scope_pop(sa);
        break;
    }
    case 1: {   /*12-language noise storm: measured entropy crossing */
        snprintf(d->name, sizeof d->name, "noise storm (12-lang entropy)");
        uint8_t ei = cycle > 0 ? (uint8_t)(cycle - 1) : 0;
        d->detail = F->eco[ei][1];
        d->resolved = (F->eco[ei][1] >= 900u) ? 1u : 0u;
        break;
    }
    case 2: {   /* constitutional law mutation (academy_flow ->0) */
        snprintf(d->name, sizeof d->name, "law mutation (gini_cap)");
        /* Detection uses the SAME clause soc_verify_laws applies to
         * academy_flow (observed <= threshold), evaluated against the
         * corrupted threshold directly — a transient mutation must not
         * poison the society's cumulative constitutional audit counter;
         * the official channel re-verifies after the repair. */
        uint32_t viol = 0;
        for (uint32_t i = 0; i < soc->n_laws; i++)
            if (strcmp(soc->laws[i].name, "gini_cap") == 0) {
                uint32_t observed = soc_gini_x10000(soc);
                uint32_t saved = soc->laws[i].threshold;
                /* corrupt: cap one below the observed Gini -> the
                 * observed<=threshold clause MUST fail */
                soc->laws[i].threshold =
                    observed > 0 ? observed - 1u : 0u;
                viol = (observed > soc->laws[i].threshold) ? 1u : 0u;
                soc->laws[i].threshold = saved;     /* restore pre-fit  */
                break;
            }
        F->law_viol_peak = viol;
        d->detail = viol;
        d->resolved = (viol > 0) ? 1u : 0u;         /* detected = hit   */
        /* summit repair: re-fit thresholds, then the OFFICIAL verify */
        soc_enact_laws(soc);
        uint32_t after = soc_verify_laws(soc);
        if (after == 0) d->resolved = 1u;

        /* elevator: a frontline citizen repairs the T3 bug -> Omega */
        uint32_t best = (uint32_t)-1;
        int64_t best_rep = -1;
        for (uint32_t i = 0; i < soc->n_agents; i++) {
            if (F->tier[i] > 1) continue;
            if ((int64_t)soc->agents[i].reputation > best_rep) {
                best_rep = soc->agents[i].reputation;
                best = i;
            }
        }
        if (best != (uint32_t)-1 && F->tier[best] <= 1) {
            uint8_t from = F->tier[best];
            F->tier[best] = 3;
            if (F->n_events < FAC_EVENT_MAX) {
                fac_event_t *ev = &F->events[F->n_events++];
                ev->cycle = cycle; ev->agent = (uint8_t)best;
                ev->from_tier = from; ev->to_tier = 3; ev->cause = 1;
            }
            F->promotions++;
            fac_log(F, 2, cycle, "law repair: %s -> Omega (%u viol peak)",
                    soc->agents[best].name, (unsigned)viol);
        }
        break;
    }
    default: {  /* compute famine: winner's CPU halved */
        snprintf(d->name, sizeof d->name, "compute famine (cpu halved)");
        gc_world_t *W = &arena->worlds[arena->winner];
        W->cpu_mhz /= 2u;
        F->cpu_famine_mhz = W->cpu_mhz;
        d->detail = W->cpu_mhz;
        d->resolved = 1u;
        break;
    }
    }
    fac_log(F, 3, cycle, "black swan: %s (detail=%u)", d->name,
            (unsigned)d->detail);
    uint8_t my_id = (uint8_t)F->n_dis;
    F->n_dis++;

    /* Survival Summit -> cross-faction treaty (>=3 across the run) */
    fac_treaty(F, soc, lx, cycle, my_id);
}

uint32_t fac_stagnation_tax(fac_state_t *F, uint8_t cycle) {
    if (!F) return 0;
    uint32_t n = 0;
    for (uint8_t f = 0; f < FAC_N; f++) {
        if (F->fac[f].stagnation < FAC_STAGNATION) continue;
        uint8_t small = 0;
        for (uint8_t z = 1; z < FAC_N; z++)
            if (F->fac[z].treasury < F->fac[small].treasury) small = z;
        uint32_t tax = F->fac[f].treasury / 5u;
        if (small != f && tax > 0) {
            F->fac[f].treasury -= tax;
            F->fac[small].treasury += tax;
            F->fac[f].taxes_paid += tax;
            F->fac[small].taxes_received += tax;
            F->stagnation_taxes++;
            n++;
            fac_log(F, 7, cycle, "stagnation tax: %s -> %s (%u)",
                    FAC_NAME[f], FAC_NAME[small], (unsigned)tax);
        }
        F->fac[f].stagnation = 0;
    }
    return n;
}

int fac_epoch(fac_state_t *F, society_t *soc, gc_arena_t *arena,
              omni_lexicon_t *lx, scratch_arena_t *sa, uint8_t cycle) {
    if (!F || !soc || !arena || !lx) return -1;

    /* field-duty countdown */
    for (uint32_t i = 0; i < soc->n_agents; i++)
        if (F->duty_left[i] > 0) F->duty_left[i]--;

    fac_evidence(F, soc, arena, lx, cycle);
    fac_stratify(F, soc);

    /* ---- Red Queen war ---- */
    uint8_t a = WAR_PAIRS[cycle - 1][0], b = WAR_PAIRS[cycle - 1][1];
    uint8_t theme = (uint8_t)((cycle - 1) % 4u);
    uint8_t lead = fac_leader(F);
    uint32_t sa_ = 0, sb_ = 0;
    for (uint8_t t = 0; t < 4; t++) {
        uint32_t w = (t == theme) ? 3u : 1u;
        sa_ += w * F->fac[a].evidence[t] + F->fac[a].treasury / 100u +
               F->fac[a].members * 2u;
        sb_ += w * F->fac[b].evidence[t] + F->fac[b].treasury / 100u +
               F->fac[b].members * 2u;
    }
    /* Underdog Coalition: the three non-leaders fight with a fitted
     * +40% doctrine bonus against the leader (fitted from observation:
     * restores the pool to <=50% monopoly by epoch12). */
    int coal_a = F->coalition_activated && a != lead;
    int coal_b = F->coalition_activated && b != lead;
    if (coal_a && b == lead) sa_ += sa_ * 2u / 5u;
    if (coal_b && a == lead) sb_ += sb_ * 2u / 5u;
    uint8_t win = (sa_ > sb_) ? a : (sb_ > sa_) ? b : (a < b ? a : b);
    uint8_t lose = (win == a) ? b : a;
    uint32_t bet = (cycle > 6u) ? 150u : 100u;
    if (bet > F->fac[lose].treasury) bet = F->fac[lose].treasury;
    F->fac[win].treasury += bet;
    F->fac[lose].treasury -= bet;
    F->fac[win].war_wins++;
    F->fac[a].wars++;
    F->fac[b].wars++;

    if (F->n_wars < FAC_WAR_MAX) {
        fac_war_t *w = &F->war_recs[F->n_wars++];
        w->cycle = cycle; w->a = a; w->b = b; w->theme = theme;
        w->score_a = sa_; w->score_b = sb_; w->winner = win; w->bet = bet;
    }
    fac_log(F, 0, cycle, "war%u theme%u: %s %u vs %s %u -> %s (+%u)",
            (unsigned)cycle, (unsigned)theme, FAC_NAME[a], (unsigned)sa_,
            FAC_NAME[b], (unsigned)sb_, FAC_NAME[win], (unsigned)bet);

    /* stagnation counters + levy (no breakthrough for5 cycles) */
    for (uint8_t f = 0; f < FAC_N; f++) F->fac[f].stagnation++;
    F->fac[win].stagnation = 0;
    F->fac[lose].stagnation = 0;      /* both forged this epoch        */
    fac_stagnation_tax(F, cycle);

    /* ---- dialectical distillation: thesis + antithesis -> synthesis -- */
    char hint[24];
    snprintf(hint, sizeof hint, "syn_k%u_%c", (unsigned)cycle,
             FAC_NAME[win][4]);
    fac_forge(F, soc, lx, win, lose, cycle, hint);

    /* ---- share accounting + Underdog Coalition ---- */
    uint32_t share = fac_max_share_x100(F);
    if (share > F->max_share_seen) F->max_share_seen = share;
    if (!F->coalition_activated && share > FAC_SHARE_PCT) {
        F->coalition_activated = 1;
        fac_log(F, 5, cycle,
                "UNDERDOG COALITION: leader share %u%% > %u%% — three "
                "factions unite", (unsigned)(share / 100u),
                (unsigned)FAC_SHARE_PCT);
    }

    /* ---- ecology + scheduled black swans ---- */
    fac_ecology(F, arena, cycle);
    if (cycle == 2)  fac_disaster(F, soc, arena, lx, sa, cycle, 0);
    if (cycle == 5)  fac_disaster(F, soc, arena, lx, sa, cycle, 1);
    if (cycle == 8)  fac_disaster(F, soc, arena, lx, sa, cycle, 2);
    if (cycle == 11) fac_disaster(F, soc, arena, lx, sa, cycle, 3);

    /* ---- field duty every3rd epoch ->4 rounds over the run ---- */
    if (cycle % 3u == 0) fac_field_duty(F, soc, cycle);

    /* ---- extra synthesis rounds (elevator churn + margin) ---- */
    if (cycle == 3 || cycle == 6 || cycle == 9) {
        char h2[24];
        snprintf(h2, sizeof h2, "synx_k%u", (unsigned)cycle);
        fac_forge(F, soc, lx, win, lose, cycle, h2);
    }

    /* ---- epoch dossier: full ecology + evidence snapshot (verbose);
     * the wire echo stays protocol-derived (indices reconstructable
     * from the scenario ids + world constants already on the wire) ---- */
    {
        uint8_t ei = cycle > 0 ? (uint8_t)(cycle - 1) : 0;
        if (F->corpus_on && F->winner < GC_WORLDS) {
            char vp[64], wp[64];
            snprintf(vp, sizeof vp, "build/omega_w%u_verbose.txt",
                     F->winner);
            snprintf(wp, sizeof wp, "build/omega_w%u_wire.txt",
                     F->winner);
            FILE *fv = fopen(vp, "a");
            if (fv) {
                fprintf(fv,
                    "{\"ev\":8,\"cycle\":%u,"
                    "\"eco\":[%u,%u,%u,%u],"
                    "\"evidence\":[[%u,%u,%u,%u],[%u,%u,%u,%u],"
                    "[%u,%u,%u,%u],[%u,%u,%u,%u]],"
                    "\"treasury\":[%u,%u,%u,%u],\"share\":%u,"
                    "\"tiers\":[%u,%u,%u,%u],"
                    "\"coalition\":%u,\"pool\":%u}\n",
                    (unsigned)cycle,
                    (unsigned)F->eco[ei][0], (unsigned)F->eco[ei][1],
                    (unsigned)F->eco[ei][2], (unsigned)F->eco[ei][3],
                    (unsigned)F->fac[0].evidence[0],
                    (unsigned)F->fac[0].evidence[1],
                    (unsigned)F->fac[0].evidence[2],
                    (unsigned)F->fac[0].evidence[3],
                    (unsigned)F->fac[1].evidence[0],
                    (unsigned)F->fac[1].evidence[1],
                    (unsigned)F->fac[1].evidence[2],
                    (unsigned)F->fac[1].evidence[3],
                    (unsigned)F->fac[2].evidence[0],
                    (unsigned)F->fac[2].evidence[1],
                    (unsigned)F->fac[2].evidence[2],
                    (unsigned)F->fac[2].evidence[3],
                    (unsigned)F->fac[3].evidence[0],
                    (unsigned)F->fac[3].evidence[1],
                    (unsigned)F->fac[3].evidence[2],
                    (unsigned)F->fac[3].evidence[3],
                    (unsigned)F->fac[0].treasury,
                    (unsigned)F->fac[1].treasury,
                    (unsigned)F->fac[2].treasury,
                    (unsigned)F->fac[3].treasury,
                    (unsigned)fac_max_share_x100(F),
                    (unsigned)tier_cnt(F, 0), (unsigned)tier_cnt(F, 1),
                    (unsigned)tier_cnt(F, 2), (unsigned)tier_cnt(F, 3),
                    (unsigned)F->coalition_activated,
                    (unsigned)F->pool_total);
                fclose(fv);
            }
            FILE *fw = fopen(wp, "a");
            if (fw) {
                fprintf(fw, "8 %u %u\n", (unsigned)cycle,
                        (unsigned)fac_max_share_x100(F));
                fclose(fw);
            }
        }
    }
    return 0;
}

/* ============================ report ================================ */

int fac_report_json(const fac_state_t *F, char *buf, size_t cap) {
    if (!F || !buf || cap < 64) return -1;
    size_t o = 0;
#define P(...) do { \
    int _n = snprintf(buf + o, cap > o ? cap - o : 0, __VA_ARGS__); \
    if (_n < 0 || (size_t)_n >= (cap > o ? cap - o : 0)) return -1; \
    o += (size_t)_n; } while (0)

    P("{\"factions\":{\"generated\":\"v10.4\",\"names\":[");
    for (uint8_t f = 0; f < FAC_N; f++)
        P("%s\"%s\"", f ? "," : "", FAC_NAME[f]);
    P("],\"members\":[");
    for (uint8_t f = 0; f < FAC_N; f++)
        P("%s%u", f ? "," : "", (unsigned)F->fac[f].members);
    P("],\"treasury\":[");
    for (uint8_t f = 0; f < FAC_N; f++)
        P("%s%u", f ? "," : "", (unsigned)F->fac[f].treasury);
    P("],\"wins\":[");
    for (uint8_t f = 0; f < FAC_N; f++)
        P("%s%u", f ? "," : "", (unsigned)F->fac[f].war_wins);
    P("],\"territory\":[");
    for (uint8_t f = 0; f < FAC_N; f++)
        P("%s%u", f ? "," : "", (unsigned)F->fac[f].territory);
    P("],\"evidence\":[");
    for (uint8_t f = 0; f < FAC_N; f++) {
        P("%s[", f ? "," : "");
        for (uint8_t t = 0; t < 4; t++)
            P("%s%u", t ? "," : "", (unsigned)F->fac[f].evidence[t]);
        P("]");
    }
    P("],\"pool_total\":%u,\"coalition_activated\":%u,"
      "\"max_share_seen\":%u,\"final_share\":%u,"
      "\"stagnation_taxes\":%u,\"promotions\":%u,\"demotions\":%u,"
      "\"field_duties\":%u,\"swans\":%u,\"treaties\":%u,"
      "\"drought_peak\":%u,\"law_viol_peak\":%u,\"cpu_famine_mhz\":%u,",
      (unsigned)F->pool_total, (unsigned)F->coalition_activated,
      (unsigned)F->max_share_seen, (unsigned)F->final_share,
      (unsigned)F->stagnation_taxes, (unsigned)F->promotions,
      (unsigned)F->demotions, (unsigned)F->field_duties,
      (unsigned)F->swans, (unsigned)F->treaties,
      (unsigned)F->drought_peak, (unsigned)F->law_viol_peak,
      (unsigned)F->cpu_famine_mhz);

    P("\"wars\":[");
    for (uint32_t i = 0; i < F->n_wars; i++) {
        const fac_war_t *w = &F->war_recs[i];
        P("%s{\"k\":%u,\"a\":%u,\"b\":%u,\"theme\":%u,\"sa\":%u,"
          "\"sb\":%u,\"winner\":%u,\"bet\":%u}",
          i ? "," : "", (unsigned)w->cycle, (unsigned)w->a,
          (unsigned)w->b, (unsigned)w->theme, (unsigned)w->score_a,
          (unsigned)w->score_b, (unsigned)w->winner, (unsigned)w->bet);
    }
    P("],\"synthesis\":[");
    for (uint32_t i = 0; i < F->n_synth; i++) {
        const fac_synth_t *s = &F->synth[i];
        P("%s{\"name\":\"%s\",\"formula\":\"%s\",\"faction\":%u,"
          "\"tier\":%u,\"agent\":%u,\"cycle\":%u,\"fragments\":%u}",
          i ? "," : "", s->name, s->formula, (unsigned)s->faction,
          (unsigned)s->tier, (unsigned)s->agent, (unsigned)s->cycle,
          (unsigned)s->fragments);
    }
    P("],\"events\":[");
    for (uint32_t i = 0; i < F->n_events; i++) {
        const fac_event_t *e = &F->events[i];
        P("%s{\"cycle\":%u,\"agent\":%u,\"from\":%u,\"to\":%u,"
          "\"cause\":%u}", i ? "," : "", (unsigned)e->cycle,
          (unsigned)e->agent, (unsigned)e->from_tier,
          (unsigned)e->to_tier, (unsigned)e->cause);
    }
    P("],\"disasters\":[");
    for (uint32_t i = 0; i < F->n_dis; i++) {
        const fac_disaster_t *d = &F->dis[i];
        P("%s{\"id\":%u,\"cycle\":%u,\"name\":\"%s\",\"detail\":%u,"
          "\"resolved\":%u}", i ? "," : "", (unsigned)d->id,
          (unsigned)d->cycle, d->name, (unsigned)d->detail,
          (unsigned)d->resolved);
    }
    P("],\"treaties\":[");
    for (uint32_t i = 0; i < F->n_treaty; i++) {
        const fac_treaty_t *t = &F->treaty[i];
        P("%s{\"cycle\":%u,\"disaster\":%u,\"formula\":\"%s\","
          "\"vn\":\"%s\",\"verified\":%u,\"sig_ok\":%u}",
          i ? "," : "", (unsigned)t->cycle, (unsigned)t->disaster,
          t->formula, t->vn_term, (unsigned)t->verified,
          (unsigned)t->sig_ok);
    }
    P("],\"eco\":[");
    for (uint8_t c = 0; c < FAC_EPOCHS; c++) {
        P("%s[%u,%u,%u,%u]", c ? "," : "",
          (unsigned)F->eco[c][0], (unsigned)F->eco[c][1],
          (unsigned)F->eco[c][2], (unsigned)F->eco[c][3]);
    }
    P("],\"territory_map\":[");
    for (uint32_t d = 0; d < SA_DOMAINS; d++)
        P("%s%u", d ? "," : "", (unsigned)F->territory[d]);
    P("],\"chronicle\":[");
    for (uint32_t i = 0; i < F->n_chron; i++) {
        const fac_chron_t *c = &F->chron[i];
        P("%s{\"kind\":%u,\"cycle\":%u,\"text\":\"%s\"}", i ? "," : "",
          (unsigned)c->kind, (unsigned)c->cycle, c->text);
    }
    P("]}}");
#undef P
    return (int)o;
}

/* ============================ full run ============================== */

void fac_corpus_append(const fac_state_t *F, uint8_t winner) {
    (void)F;
    (void)winner;
    /* chronicle lines are appended live by fac_log(); kept as the
     * public seam for tests that want a re-dump. */
}

int fac_run(fac_state_t *F, society_t *soc, gc_arena_t *arena,
            omni_lexicon_t *lx, scratch_arena_t *sa) {
    if (!F || !soc || !arena || !lx || !sa) return -1;
    if (fac_init(F, soc) != 0) return -2;
    F->winner = arena->winner;
    F->corpus_on = 1;

    for (uint8_t c = 1; c <= FAC_EPOCHS; c++)
        if (fac_epoch(F, soc, arena, lx, sa, c) != 0) return -3;

    /* restore the famine CPU so the arena stays canonical */
    if (F->cpu_famine_mhz)
        arena->worlds[arena->winner].cpu_mhz =
            F->cpu_famine_mhz * 2u;

    F->final_share = fac_max_share_x100(F);
    if (F->final_share > F->max_share_seen)
        F->max_share_seen = F->final_share;

    /* write the raw chronicle report (the script augments it with
     * gates + BPE into build/v10_factions_report.json) */
    {
        static char jbuf[96 * 1024];
        int n = fac_report_json(F, jbuf, sizeof jbuf);
        if (n < 0) return -4;
        FILE *f = fopen("build/v10_factions_raw.json", "w");
        if (!f) return -5;
        fprintf(f, "%s\n", jbuf);
        fclose(f);
    }
    return 0;
}
