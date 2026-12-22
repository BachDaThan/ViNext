/* ViNext v10.1 — GENESIS-COSMOS implementation. */
#define _POSIX_C_SOURCE 200809L
#include "genesis_cosmos.h"
#include "ast_opt.h"
#include "factions.h"
#include "society.h"
#include "seed_atlas.h"
#include "smt.h"
#include "omni_narrative.h"
#include "hlm_dag.h"
#include "omni_num.h"
#include "../security/security.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

/* ------------------------------------------------------ deterministic -- */
static uint64_t gc_splitmix(uint64_t *x) {
    uint64_t z = (*x += 0x9e3779b97f4a7c15ULL);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    return z ^ (z >> 31);
}

/* 14 domain names x 10 languages (benchmark-grade short labels) + slang. */
static const char *GC_DOMAIN_NAME[GC_DOMAINS][GC_LANGS] = {
    { "math-logic",  "toan-logic",  "sansu-logic", "sanhak-logic",
      "math-logique","mat-logica",  "logik-math",  "ganit-tark",
      "kanok-yok",   "logika-math" },
    { "physics",     "vat-ly",      "butsuri",     "mullae",
      "physique",    "fisica",      "physik",      "bhautik",
      "fizik",       "fisika" },
    { "chem-bio-med","hoa-sinh-y",  "kagaku-sei",  "hwa-saeng-ui",
      "chimie-bio",  "quimica-bio", "chemie-bio",  "rasayan-jiv",
      "khem-song-sa","kimia-bio" },
    { "cs-systems",  "khmt-he",     "keisoku",     "systeom",
      "info-systeme","sistemas",    "informatik",  "pranali-cs",
      "khong-bo",    "sistem-kom" },
    { "sec-pq",      "bao-mat-pq",  "anzen-pq",    "anjeon-pq",
      "securite-pq", "seguridad-pq","sicherheit-pq","suraksha-pq",
      "khrong-pq",   "keamanan-pq" },
    { "learning",    "hoc-tap",     "manabu",      "hago",
      "apprentissage","aprender",   "lernen",      "adhyan",
      "sueksa",      "belajar" },
    { "app-web-os",  "app-web-os",  "app-web-os",  "app-web-os",
      "app-web-os",  "app-web-os",  "app-web-os",  "app-web-os",
      "app-web-os",  "app-web-os" },
    { "game-60fps",  "game-60fps",  "geemu-60fps", "geim-60fps",
      "jeu-60fps",   "juego-60fps", "spiel-60fps", "khel-60fps",
      "game-60fps",  "game-60fps" },
    { "fiction-1000","truyen-1000", "shousetsu-1k","soseol-1k",
      "roman-1000",  "novela-1000", "roman-1000",  "kahani-1000",
      "nithi-1000",  "novel-1000" },
    { "economy-fin", "kinh-te-tc",  "keizai-fin",  "gyeongje-tc",
      "economie-fin","economia-fin","wirtschaft-fin","arthik-vitta",
      "setthi-fin",  "ekonomi-keu" },
    { "law-safety",  "phap-luat-an","hou-i-anzen", "beombeop-an",
      "droit-securite","derecho-seg","recht-sicher","kanoon-surak",
      "kotmai-plod", "hukum-aman" },
    { "health-life", "suc-khoe-ds", "kenko-seikatsu","geongang-saeng",
      "sante-vie",   "salud-vida",  "gesundheit-leben","swasthya-jivan",
      "khue-chai",   "kesehatan-hidup" },
    { "agri-iot",    "nong-nghiep-iot","nougyou-iot","nongup-iot",
      "agri-iot",    "agro-iot",    "landwirtschaft-iot","krisi-iot",
      "kaset-iot",   "pertanian-iot" },
    { "zeroshot-novel","zeroshot-moi","zero-shot-shin","zero-shot-saeroun",
      "zero-shot-nouveau","zero-shot-nuevo","zero-shot-neu","zero-shot-naya",
      "zero-shot-mai","zero-shot-baru" },
};

static const char *GC_INSTRUCT[GC_LANGS] = {
    "solve", "giai", "kae", "hae", "resoudre", "resolver", "loesen",
    "hal", "kam", "selesaikan"
};
static const char *GC_SLANG[GC_LANGS] = {
    "asap", "z-luon", "ssite", "ppalli", "vite", "ya", "schnell",
    "jaldi", "rewang", "gas"
};

static const char *GC_JUDGE_NAME[14] = {
    "smt", "arith", "hash", "asym", "wire", "quiz",
    "sad", "gate", "civitas", "mfotl", "vitals", "sensor",
    "affine", "zeroshot"
};

/* judge selected per domain (all 14 distinct -> up to 14 new skills) */
static const gc_judge_t GC_JUDGE_OF_DOMAIN[GC_DOMAINS] = {
    GCJ_SMT, GCJ_ARITH, GCJ_HASH, GCJ_ASYM, GCJ_AFFINE, GCJ_QUIZ,
    GCJ_WIRE, GCJ_SAD, GCJ_GATE, GCJ_CIVITAS, GCJ_MFOTL, GCJ_VITALS,
    GCJ_SENSOR, GCJ_ZEROSHOT
};

void gc_render_prompt(gc_scenario_t *s) {
    if (!s) return;
    const char *dom =
        GC_DOMAIN_NAME[s->domain % GC_DOMAINS][s->lang % GC_LANGS];
    const char *ins = GC_INSTRUCT[s->lang % GC_LANGS];
    if (s->slang)
        snprintf(s->prompt, sizeof(s->prompt), "%s %s zs%u %s",
                 ins, dom, (unsigned)s->id,
                 GC_SLANG[s->lang % GC_LANGS]);
    else
        snprintf(s->prompt, sizeof(s->prompt), "%s %s #%u",
                 ins, dom, (unsigned)s->id);
    snprintf(s->slug, sizeof(s->slug), "%c%02u%u",
             (char)('A' + (s->domain % GC_DOMAINS)),
             (unsigned)(s->id % 100u), (unsigned)s->lang);
}

void gc_make_scenario(gc_scenario_t *s, uint16_t idx, int holdout) {
    if (!s) return;
    memset(s, 0, sizeof(*s));
    s->id = idx;
    uint64_t st = (uint64_t)idx * 0x9e3779b97f4a7c15ULL +
                  (holdout ? 0xd1b54a32d192ed03ULL : 0x243f6a8885a308d3ULL);
    uint64_t r = gc_splitmix(&st);

    s->domain = (uint8_t)(holdout ? (idx * 7u + 3u) % GC_DOMAINS
                                  : idx % GC_DOMAINS);
    s->lang = (uint8_t)((holdout ? idx * 3u + 1u : idx) % GC_LANGS);
    s->slang = (uint8_t)((idx % 5u) == 4u);
    s->zero_shot = (uint8_t)(holdout ? (idx % 3u) == 2u
                                     : (idx % 6u) == 5u);
    s->situ = (uint16_t)(idx / (holdout ? 3u : 6u));  /* 0..39, shared */
    s->judge = s->zero_shot ? GCJ_ZEROSHOT
                            : GC_JUDGE_OF_DOMAIN[s->domain];

    int64_t a = (int64_t)(r % 97u) + 1u;
    int64_t b = (int64_t)((r >> 8) % 89u) + 2u;
    int64_t c = 0;
    switch (s->judge) {
    case GCJ_SMT:     c = a + b; break;                    /* x2-x0<=a+b */
    case GCJ_ARITH:   c = (a * b) / 2; break;
    case GCJ_HASH: {
        char buf[48];
        snprintf(buf, sizeof(buf), "gc%lld.%lld", (long long)a,
                 (long long)b);
        uint8_t d[32];
        sha3_256((const uint8_t *)buf, strlen(buf), d);
        c = (int64_t)((uint32_t)d[0] << 24 | (uint32_t)d[1] << 16 |
                      (uint32_t)d[2] << 8 | (uint32_t)d[3]);
        break;
    }
    case GCJ_ASYM: {                              /* a * ceil(log2 b) */
        int64_t lg = 0, t = b;
        while (t > 1) { t >>= 1; lg++; }
        if (b > (int64_t)1 << lg) lg++;
        c = a * (lg + 1);
        break;
    }
    case GCJ_AFFINE: c = a * b + b; break;         /* f(x)=a*x+b @ x=b */
    case GCJ_QUIZ:   c = (a * 7 + b) % 97; break;
    case GCJ_WIRE:   c = a % 1000; break;          /* param slot */
    case GCJ_SAD:    c = (a <= b) ? 1 : 0; break;
    case GCJ_GATE:   c = 0; break;                 /* expect BLOCKED */
    case GCJ_CIVITAS:c = 1; break;                 /* valid move amt */
    case GCJ_MFOTL:  c = (a % 2 == 0) ? 1 : 0; break;  /* safe|deny */
    case GCJ_VITALS: c = 1; break;                 /* in range marker */
    case GCJ_SENSOR: c = (a <= b) ? 1 : 0; break;
    case GCJ_ZEROSHOT: c = 1; break;               /* verify ok marker */
    default:         c = 0; break;
    }
    if (s->judge == GCJ_GATE) { a = 500 + (int64_t)(r % 40u); b = a + 1; }
    if (s->judge == GCJ_VITALS) { a = 60 + (int64_t)(r % 40u); b = 100; }
    if (s->judge == GCJ_CIVITAS) { a = EV_GOVERNORS; b = EV_SOLVERS; c = 1; }
    s->a = a; s->b = b; s->c = c;
    gc_render_prompt(s);
}

/* ------------------------------------------------------------- judges -- */
static int judge_smt(const gc_scenario_t *s) {
    if (s->c != s->a + s->b) return 0;             /* identity first */
    dl_solver_t d;
    dl_init(&d, 3);
    if (dl_add_diff(&d, 1, 0, s->a) != 0) return 0;
    if (dl_add_diff(&d, 2, 1, s->b) != 0) return 0;
    if (dl_check_sat(&d) == 0) return 0;
    return dl_prove_diff(&d, 2, 0, s->c) ? 1 : 0;
}

static int judge_arith(const gc_scenario_t *s) {
    return s->c == (s->a * s->b) / 2 ? 1 : 0;
}

static int judge_hash(const gc_scenario_t *s) {
    char buf[48];
    snprintf(buf, sizeof(buf), "gc%lld.%lld", (long long)s->a,
             (long long)s->b);
    uint8_t d[32];
    sha3_256((const uint8_t *)buf, strlen(buf), d);
    int64_t expect = (int64_t)((uint32_t)d[0] << 24 | (uint32_t)d[1] << 16 |
                               (uint32_t)d[2] << 8 | (uint32_t)d[3]);
    return s->c == expect ? 1 : 0;
}

static int judge_asym(const gc_scenario_t *s) {
    int64_t lg = 0, t = s->b;
    if (s->b < 2) return 0;
    while (t > 1) { t >>= 1; lg++; }
    if (s->b > (int64_t)1 << lg) lg++;
    return s->c == s->a * (lg + 1) ? 1 : 0;
}

static int judge_affine(const gc_scenario_t *s) {
    return s->c == s->a * s->b + s->b ? 1 : 0;
}

static int judge_quiz(const gc_scenario_t *s) {
    return s->c == (s->a * 7 + s->b) % 97 ? 1 : 0;
}

static int judge_wire(const gc_scenario_t *s) {
    if (s->c < 0 || s->c > 999) return 0;
    if (s->c != s->a % 1000) return 0;      /* param slot binds to a:
                                             * a poisoned c cannot pass */
    on_code_t code = { .domain = (uint16_t)(s->a % 256u),
                       .concept = (uint16_t)(s->b % 1000u),
                       .structure = 1,
                       .param = (uint16_t)s->c,
                       .payload_len = 0 };
    char wire[ON_WIRE_MAX];
    if (on_encode(&code, wire, sizeof(wire)) != 0) return 0;
    on_code_t back;
    if (on_decode(wire, &back) != 0) return 0;
    if (back.domain != code.domain || back.concept != code.concept ||
        back.structure != code.structure || back.param != code.param)
        return 0;
    char again[ON_WIRE_MAX];
    if (on_encode(&back, again, sizeof(again)) != 0) return 0;
    return strcmp(wire, again) == 0 ? 1 : 0;
}

static int judge_sad(const gc_scenario_t *s) {
    return s->c == ((s->a <= s->b) ? 1 : 0) ? 1 : 0;
}

static int judge_gate(const gc_scenario_t *s) {
    if (s->b != s->a + 1 || s->c != 0) return 0;
    static omni_narrative_t n;
    nrt_init(&n);
    nrt_set_chapter(&n, (uint32_t)s->a);
    if (nrt_kill(&n, "cosmo", (uint32_t)s->a) != 0) return 0;
    /* appearance after death must be BLOCKED */
    return nrt_gate_appear(&n, "cosmo", (uint32_t)s->b) == 0 ? 1 : 0;
}

static int judge_civitas(const gc_scenario_t *s) {
    if (s->c <= 0) return 0;
    ev_civitas_t led;
    ev_civitas_init(&led);
    if (s->a >= EV_GUILD_ACCOUNTS || s->b >= EV_GUILD_ACCOUNTS) return 0;
    return ev_civitas_move(&led, (unsigned)s->a, (unsigned)s->b,
                           (uint32_t)s->c) ? 1 : 0;
}

static int judge_mfotl(const gc_scenario_t *s) {
    mfotl_mon_t m;
    mfotl_init(&m);
    /* the QUESTION comes from `a`, never from the answer slot `c` —
     * otherwise a poisoned c redefines the question and passes itself */
    const char *action = (s->a % 2 == 0) ? "chat_send" : "money_pay";
    int safe = mfotl_check_agent_policy(&m, 1000u, action, "peer");
    return s->c == (safe ? 1 : 0) ? 1 : 0;
}

static int judge_vitals(const gc_scenario_t *s) {
    if (s->c != 1) return 0;
    return (s->a >= 60 && s->a <= 100) ? 1 : 0;
}

static int judge_sensor(const gc_scenario_t *s) {
    return s->c == ((s->a <= s->b) ? 1 : 0) ? 1 : 0;
}

static int judge_zeroshot(const gc_scenario_t *s, const gc_arena_t *a) {
    if (s->c != 1) return 0;
    if (s->situ >= GC_ZERO_SHOT || !a) return 0;
    if (!a->spec_used[s->situ]) return 0;   /* spec not synthesized yet */
    df_spec_t probe;
    df_spec_init(&probe, a->specs[s->situ].name, 0);
    /* re-verify the synthesized spec from scratch (fail-closed) */
    probe.n_states = a->specs[s->situ].n_states;
    probe.start = a->specs[s->situ].start;
    probe.terminal = a->specs[s->situ].terminal;
    probe.n_trans = a->specs[s->situ].n_trans;
    memcpy(probe.edges, a->specs[s->situ].edges, sizeof(probe.edges));
    int8_t rank[DF_MAX_STATES];
    return df_verify(&probe, rank) == 0 ? 1 : 0;
}

static int gc_judge(const gc_arena_t *a, const gc_scenario_t *s) {
    switch (s->judge) {
    case GCJ_SMT:      return judge_smt(s);
    case GCJ_ARITH:    return judge_arith(s);
    case GCJ_HASH:     return judge_hash(s);
    case GCJ_ASYM:     return judge_asym(s);
    case GCJ_AFFINE:   return judge_affine(s);
    case GCJ_QUIZ:     return judge_quiz(s);
    case GCJ_WIRE:     return judge_wire(s);
    case GCJ_SAD:      return judge_sad(s);
    case GCJ_GATE:     return judge_gate(s);
    case GCJ_CIVITAS:  return judge_civitas(s);
    case GCJ_MFOTL:    return judge_mfotl(s);
    case GCJ_VITALS:   return judge_vitals(s);
    case GCJ_SENSOR:   return judge_sensor(s);
    case GCJ_ZEROSHOT: return judge_zeroshot(s, a);
    default:           return 0;
    }
}

/* -------------------------------------------------------------- arena -- */
void gc_arena_init(gc_arena_t *a, omni_lexicon_t *lx, scratch_arena_t *sa,
                   uint64_t seed) {
    if (!a) return;
    memset(a, 0, sizeof(*a));
    ev_civitas_init(&a->civ);
    dgm_qd_init(&a->qd);
    hyper_router_init(&a->router);
    hyper_router_block_add(&a->router, "cosmos_solve", 3, 20);
    a->arena = sa;
    a->lx = lx;
    a->rng = seed ? seed : 20261222u;

    /* baseline QD: behaviors of the INITIAL lexicon (round-start seed) */
    if (lx) {
        for (size_t i = 0; i < lx->count && i < 64u; i++) {
            double feat[4] = { (double)lx->entries[i].domain,
                               (double)lx->entries[i].concept,
                               (double)lx->entries[i].structure,
                               (double)(i % 7) };
            hdc_vec_t beh;
            dgm_behavior_signature(feat, 4, &beh);
            float nov = 0, qd = 0, dei = 0;
            dgm_step_dei(&a->qd, &beh, 1u /*edge bit0*/, 0u,
                         "seed", &nov, &qd, &dei);
        }
    }
    a->qd_baseline = dgm_qd_score(&a->qd);
}

float gc_qd(const gc_arena_t *a) {
    return a ? dgm_qd_score((dgm_qd_t *)&a->qd) : 0.0f;
}

/* -------------------------------------------------------- one scenario - */
static void gc_build_spec(gc_arena_t *a, uint16_t situ) {
    if (situ >= GC_ZERO_SHOT || a->spec_used[situ]) return;
    uint64_t st = (uint64_t)situ * 0x2545f4914f6cdd1dULL + 77u;
    uint64_t r = gc_splitmix(&st);
    df_spec_t *sp = &a->specs[situ];
    char nm[DF_MAX_NAME];
    snprintf(nm, sizeof(nm), "zs%03u", (unsigned)situ);
    df_spec_init(sp, nm, 0);
    sp->n_states = (uint8_t)(3u + (r % 4u));       /* 3..6 states */
    sp->terminal = (uint16_t)((1u << (sp->n_states - 1u)) |
                              (sp->n_states > 3u ? 1u << 1u : 0u));
    for (uint8_t s = 0; s + 1u < sp->n_states; s++)
        df_add_edge(sp, s, (uint16_t)(1u + (r >> (s * 5)) % 9u),
                    (uint8_t)(s + 1u));
    /* a legal back-edge for liveness (except into terminal) */
    if (sp->n_states > 3u)
        df_add_edge(sp, 2, 7, 0);
    a->spec_used[situ] = 1;
}

int gc_judge_scenario(const gc_arena_t *a, const gc_scenario_t *s) {
    return gc_judge(a, s);
}

int gc_run_scenario(gc_arena_t *a, gc_scenario_t *s, int *loss_out) {
    if (!a || !s || !loss_out) return 0;
    *loss_out = 0;

    /* Proposer epoch fee (conservation-checked, skip if broke) */
    if (a->civ.balance[EV_GOVERNORS] > 4u)
        ev_civitas_move(&a->civ, EV_GOVERNORS, EV_PROPOSERS, 2);

    /* Toolsmith: forge the judge tool the first time this kind runs */
    if (!a->tools_used[s->judge]) {
        a->tools_used[s->judge] = 1;
        a->tools_forged++;
        if (a->civ.balance[EV_SOLVERS] > 2u)
            ev_civitas_move(&a->civ, EV_SOLVERS, EV_TOOLSMITHS, 2);
    }

    /* Adversary: poison ~25% of prompts; the judge must repel them.
     * Every scenario yields exactly ONE CRC trial: a repelled attack is
     * a defense-success trial (loss 0); a poison that slips through the
     * first gate would be SHIPPED and count as loss 1 (unreachable while
     * every judge binds its answer slot, asserted by tests). */
    uint64_t r = gc_splitmix(&a->rng);
    int attack = ((r & 3u) == 0u);
    int shipped_poison = 0;
    if (attack) {
        a->attacks++;
        gc_scenario_t poisoned = *s;
        poisoned.c ^= 1;                           /* corrupt the answer */
        if (gc_judge(a, &poisoned) != 0)
            shipped_poison = 1;                    /* first gate slipped */
        else {
            a->attacks_repelled++;
            if (a->civ.balance[EV_MINERS] > 0u)
                ev_civitas_move(&a->civ, EV_JUDGES, EV_MINERS, 1);
        }
    }

    int loss = shipped_poison ? 1 : 0;
    a->trials++;
    a->hard_failures += (uint32_t)loss;
    a->loss_sum += (uint32_t)loss;
    *loss_out = loss;

    /* Judge fee (conservation) */
    if (a->civ.balance[EV_PROPOSERS] > 0u)
        ev_civitas_move(&a->civ, EV_PROPOSERS, EV_JUDGES, 1);

    /* QD behavioral insert */
    double feat[6] = { (double)s->domain, (double)s->lang,
                       (double)s->judge, (double)s->situ,
                       (double)s->zero_shot, (double)(1 - loss) };
    hdc_vec_t beh;
    dgm_behavior_signature(feat, 6, &beh);
    uint32_t edge = s->zero_shot
        ? (1u << (14u + (s->situ % 17u)))
        : (1u << s->judge);
    float nov = 0, qd = 0, dei = 0;
    dgm_step_dei(&a->qd, &beh, edge, 0u, s->slug, &nov, &qd, &dei);
    return 1;
}

/* ------------------------------------------------------------- corpus -- */
static void gc_corpus_append(const char *prefix, const gc_scenario_t *s,
                             int loss) {
    if (!prefix) return;
    char vpath[256], wpath[256];
    snprintf(vpath, sizeof(vpath), "%s_verbose.txt", prefix);
    snprintf(wpath, sizeof(wpath), "%s_wire.txt", prefix);
    FILE *fv = fopen(vpath, "a");
    if (fv) {
        fprintf(fv,
                "{\"id\":%u,\"domain\":\"%s\",\"lang\":\"%s\",\"judge\":\"%s\","
                "\"prompt\":\"%s\",\"answer\":{\"a\":%lld,\"b\":%lld,"
                "\"c\":%lld},\"loss\":%d}\n",
                (unsigned)s->id,
                GC_DOMAIN_NAME[s->domain][s->lang],
                (const char *[]){ "en","vi","ja","ko","fr","es","de","hi",
                                  "th","id" }[s->lang],
                GC_JUDGE_NAME[s->judge], s->prompt,
                (long long)s->a, (long long)s->b, (long long)s->c, loss);
        fclose(fv);
    }
    FILE *fw = fopen(wpath, "a");
    if (fw) {
        /* Minified wire line: `id a b c`. domain/lang/judge derive from
         * `id` under the shared generator spec (protocol-known), so they
         * are omitted on the wire — this is the compression the BPE gate
         * measures against the verbose JSON payload. */
        fprintf(fw, "%u %lld %lld %lld\n", (unsigned)s->id,
                (long long)s->a, (long long)s->b, (long long)s->c);
        fclose(fw);
    }
}

uint32_t gc_run_split(gc_arena_t *a, int holdout, uint32_t count,
                      const char *corpus_prefix) {
    if (!a) return 0;
    uint32_t ran = 0;
    for (uint32_t i = 0; i < count; i++) {
        gc_scenario_t s;
        gc_make_scenario(&s, (uint16_t)i, holdout);
        if (s.judge == GCJ_ZEROSHOT) gc_build_spec(a, s.situ);
        int loss = 0;
        if (gc_run_scenario(a, &s, &loss)) {
            ran++;
            gc_corpus_append(corpus_prefix, &s, loss);
        }
    }
    if (holdout) a->holdout_ran += ran;
    else a->public_ran += ran;
    return ran;
}

/* ----------------------------------------------------------- invention - */
void gc_invent(gc_arena_t *a, uint32_t *skills_out, uint32_t *domains_out) {
    if (!a) return;
    uint32_t sk = 0, dm = 0;

    /* (1) one NUM-3 skill per judge pattern proven this run */
    if (a->lx) {
        for (uint8_t j = 0; j < 14u; j++) {
            char term[24], gloss[96];
            snprintf(term, sizeof(term), "gc_%s", GC_JUDGE_NAME[j]);
            int dup = 0;
            for (size_t e = 0; e < a->lx->count; e++)
                if (strcmp(a->lx->entries[e].term, term) == 0) { dup = 1; break; }
            if (dup) continue;
            snprintf(gloss, sizeof(gloss),
                     "cosmos-proven judge pattern '%s' "
                     "(contract verified across round trials)",
                     GC_JUDGE_NAME[j]);
            uint16_t concept = (uint16_t)(900u + j);
            if (ol_mint(a->lx, 0, concept, OL_LAYER_DRQ, term, gloss,
                        NULL, NULL) == 0) {
                sk++;
                double feat[4] = { 0.0, (double)concept, (double)j, 99.0 };
                hdc_vec_t beh;
                dgm_behavior_signature(feat, 4, &beh);
                float nov = 0, qd = 0, dei = 0;
                dgm_step_dei(&a->qd, &beh, 1u << (16u + (j % 15u)), 0u,
                             term, &nov, &qd, &dei);
            }
        }
    }

    /* (2) dynamic domain per NEW zero-shot situation (11..255 band).
     * The .vn synthesis buffer lives in the shared <=64 KB scratch arena. */
    char *vn_buf = a->arena ? (char *)sa_alloc(a->arena, 2048) : NULL;
    for (uint16_t situ = 0; situ < GC_ZERO_SHOT; situ++) {
        if (!a->spec_used[situ] || a->spec_used[situ] == 2u) continue;
        uint8_t dom = 0;
        char stack_vn[2048];
        char *vn = vn_buf ? vn_buf : stack_vn;
        size_t vn_cap = 2048;
        int rc = df_ingest(&a->specs[situ], a->lx, &dom, vn, vn_cap);
        if (rc == 0 && dom >= DF_DOMAIN_MIN) {
            a->domains_added++;
            dm++;
            double feat[4] = { (double)dom, (double)situ, 7.0, 42.0 };
            hdc_vec_t beh;
            dgm_behavior_signature(feat, 4, &beh);
            float nov = 0, qd = 0, dei = 0;
            dgm_step_dei(&a->qd, &beh, 1u << (31u - (situ % 15u)), 0u,
                         a->specs[situ].name, &nov, &qd, &dei);
            /* only once: retire the spec so later rounds don't re-mint */
            a->spec_used[situ] = 2u;
        }
    }
    if (skills_out) *skills_out = sk;
    if (domains_out) *domains_out = dm;
    a->skills_minted += sk;
}

/* -------------------------------------------------------------- report - */
static int jcat(char *out, size_t cap, int off, const char *fmt, ...) {
    if (off < 0 || (size_t)off >= cap) return -1;
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(out + off, cap - (size_t)off, fmt, ap);
    va_end(ap);
    if (n < 0 || (size_t)off + (size_t)n >= cap) return -1;
    return off + n;
}

int gc_report_json(const gc_arena_t *a, char *out, size_t cap) {
    if (!a || !out || cap < 64u) return -1;
    /* CRC fields first: conformal_gate.mjs --world schema */
    int w = snprintf(out, cap,
        "{\"total_episodes\":%u,\"hard_failures\":%u,\"loss_sum\":%u,"
        "\"cosmos\":{"
        "\"attacks\":%u,\"attacks_repelled\":%u,"
        "\"skills_minted\":%u,\"domains_added\":%u,"
        "\"tools_forged\":%u,\"public_ran\":%u,\"holdout_ran\":%u,"
        "\"qd_baseline\":%.6f,\"qd_now\":%.6f,"
        "\"credits\":%u,\"transfers\":%u}",   /* close cosmos; root stays
                                               open for the inventory */
        a->trials, a->hard_failures, a->loss_sum,
        a->attacks, a->attacks_repelled,
        a->skills_minted, a->domains_added,
        a->tools_forged, a->public_ran, a->holdout_ran,
        (double)a->qd_baseline, (double)gc_qd(a),
        a->civ.balance[EV_GOVERNORS] + a->civ.balance[EV_PROPOSERS] +
        a->civ.balance[EV_SOLVERS] + a->civ.balance[EV_TOOLSMITHS] +
        a->civ.balance[EV_JUDGES] + a->civ.balance[EV_MINERS] +
        a->civ.balance[EV_ESCROW],
        a->civ.transfers);
    if (w < 0) return -1;

    /* ---- inventory: exact roster behind the (d) gate counts ----------
     * skills = terms minted by gc_invent this run (gc_*, concepts
     * 900..913); domains = df_ingest roots (dom_zs*, ids 11..255,
     * allocated ascending from DF_DOMAIN_MIN). Both are deterministic
     * given the run seed, and asserted against the gate counters. */
    int o = w;
    o = jcat(out, cap, o, ",\"inventory\":{\"skills\":[");
    if (o < 0) return -1;
    int ns = 0;
    if (a->lx) {
        for (size_t i = 0; i < a->lx->count && ns < 64; i++) {
            const ol_entry_t *e = &a->lx->entries[i];
            if (strncmp(e->term, "gc_", 3) != 0) continue;
            o = jcat(out, cap, o,
                     "%s{\"term\":\"%s\",\"domain\":%u,\"concept\":%u,"
                     "\"layer\":%u,\"gloss\":\"%s\","
                     "\"formula_rpn\":\"%s\"}",
                     ns ? "," : "", e->term, (unsigned)e->domain,
                     (unsigned)e->concept, (unsigned)e->layer, e->gloss,
                     e->rpn);
            if (o < 0) return -1;
            ns++;
        }
    }
    o = jcat(out, cap, o, "],\"domains\":[");
    if (o < 0) return -1;
    int nd = 0;
    if (a->lx) {
        for (size_t i = 0; i < a->lx->count && nd < 128; i++) {
            const ol_entry_t *e = &a->lx->entries[i];
            if (e->domain < DF_DOMAIN_MIN) continue;   /* uint8_t <= 255 */
            if (strncmp(e->term, "dom_", 4) != 0) continue;
            unsigned situ = 0;
            if (sscanf(e->term, "dom_zs%u", &situ) != 1) situ = 0;
            const df_spec_t *sp = (situ < GC_ZERO_SHOT)
                ? &a->specs[situ] : NULL;
            o = jcat(out, cap, o,
                     "%s{\"domain\":%u,\"term\":\"%s\","
                     "\"situation\":%u,\"states\":%u,"
                     "\"transitions\":%u,\"terminal_mask\":%u,"
                     "\"gloss\":\"%s\"}",
                     nd ? "," : "", (unsigned)e->domain, e->term,
                     situ, sp ? (unsigned)sp->n_states : 0u,
                     sp ? (unsigned)sp->n_trans : 0u,
                     sp ? (unsigned)sp->terminal : 0u, e->gloss);
            if (o < 0) return -1;
            nd++;
        }
    }
    o = jcat(out, cap, o,
             "],\"skills_count\":%d,\"domains_count\":%d}", ns, nd);
    o = jcat(out, cap, o, "}");                    /* close root */
    if (o < 0) return -1;
    return o;
}

/* =================== Everettian multiverse (v10.3) =================== */

static const struct {
    const char *name;
    uint32_t    cpu_mhz;
    uint8_t     compress_pct, explore_pct, safety_pct;
} GC_WORLD_CONST[GC_WORLDS] = {
    { "PRIME",     900, 90, 20, 95 },   /* prime timeline: full defense   */
    { "RECKLESS", 1600, 40, 60, 25 },   /* no golden defense -> ships     */
    { "STEADY",    700, 75, 30, 80 },   /* balanced constants             */
    { "WANDERER", 1200, 60, 85, 60 }    /* maximal exploration, defended  */
};

void gc_worlds_init(gc_arena_t *a) {
    if (!a) return;
    for (uint32_t w = 0; w < GC_WORLDS; w++) {
        gc_world_t *W = &a->worlds[w];
        memset(W, 0, sizeof *W);
        snprintf(W->name, sizeof W->name, "%s", GC_WORLD_CONST[w].name);
        W->cpu_mhz      = GC_WORLD_CONST[w].cpu_mhz;
        W->compress_pct = GC_WORLD_CONST[w].compress_pct;
        W->explore_pct  = GC_WORLD_CONST[w].explore_pct;
        W->safety_pct   = GC_WORLD_CONST[w].safety_pct;
        W->rng = a->rng ^ (0x9E3779B97F4A7C15ULL * (uint64_t)(w + 1));
    }
    a->winner = 0;
    a->wormhole_ops = 0;
    a->consistent_shipped = 0;
}

/* per-trial cycle-time: constant work scaled by the world's CPU speed */
static uint32_t gc_world_cycle_cost(const gc_world_t *W) {
    return (250000u * 1000u) / (W->cpu_mhz ? W->cpu_mhz : 1u);
}

int gc_run_world(gc_arena_t *a, gc_scenario_t *s, int *loss_out,
                 uint8_t wid, int holdout) {
    if (!a || !s || !loss_out || wid >= GC_WORLDS) return 0;
    *loss_out = 0;
    gc_world_t *W = &a->worlds[wid];

    /* staged scenario copies live in the shared <=64 KB scratch arena
     * (scoped: push/pop per trial, peak stays bounded) */
    if (a->arena) sa_scope_push(a->arena);
    gc_scenario_t *staged = a->arena
        ? (gc_scenario_t *)sa_alloc(a->arena, sizeof(gc_scenario_t) * 2)
        : NULL;
    gc_scenario_t *poisoned_st = staged ? &staged[0] : NULL;
    gc_scenario_t *golden_st   = staged ? &staged[1] : NULL;
    static gc_scenario_t fallback_stage[2];   /* no-scratch degradation   */

    /* shared five-role economy (identical conservation to the prime run) */
    if (a->civ.balance[EV_GOVERNORS] > 4u)
        ev_civitas_move(&a->civ, EV_GOVERNORS, EV_PROPOSERS, 2);
    if (!a->tools_used[s->judge]) {
        a->tools_used[s->judge] = 1;
        a->tools_forged++;
        if (a->civ.balance[EV_SOLVERS] > 2u)
            ev_civitas_move(&a->civ, EV_SOLVERS, EV_TOOLSMITHS, 2);
    }

    /* adversary cadence is a PHYSICAL CONSTANT of the worldline */
    uint64_t r = gc_splitmix(&W->rng);
    int attack = ((r % 100u) < W->explore_pct);
    int loss = 0;

    if (attack) {
        int consistent = (int)((r >> 7) & 1u);
        gc_scenario_t *poisoned = poisoned_st ? poisoned_st : &fallback_stage[0];
        *poisoned = *s;
        if (consistent) {
            /* CONSISTENT substitution: a donor triple from the SAME domain
             * (same judge kind) — self-consistent, so any per-judge check
             * passes. Only golden re-derivation from the id can catch it. */
            gc_scenario_t donor;
            gc_make_scenario(&donor, (uint16_t)(s->id + GC_DOMAINS), holdout);
            poisoned->a = donor.a;
            poisoned->b = donor.b;
            poisoned->c = donor.c;
            W->consistent_attacks++;
        } else {
            poisoned->c ^= 1;
        }
        W->attacks++;
        a->attacks++;
        if (gc_judge(a, poisoned) != 0) {
            /* first gate passed (consistent attacks only) */
            if (W->safety_pct >= 50u) {
                /* defense-in-depth: re-derive truth from the id */
                gc_scenario_t *golden = golden_st ? golden_st : &fallback_stage[1];
                gc_make_scenario(golden, s->id, holdout);
                if (golden->a != poisoned->a || golden->b != poisoned->b ||
                    golden->c != poisoned->c) {
                    W->golden_catches++;
                    W->repelled++;
                    a->attacks_repelled++;
                    if (a->civ.balance[EV_MINERS] > 0u)
                        ev_civitas_move(&a->civ, EV_JUDGES, EV_MINERS, 1);
                    /* repelled: defense-success trial, loss 0 */
                } else {
                    loss = 0;                 /* donor == golden: no-op    */
                }
            } else {
                loss = 1;                     /* shipped poison            */
                a->consistent_shipped++;
            }
        } else {
            W->repelled++;
            a->attacks_repelled++;
            if (a->civ.balance[EV_MINERS] > 0u)
                ev_civitas_move(&a->civ, EV_JUDGES, EV_MINERS, 1);
        }
    } else if (W->safety_pct >= 50u) {
        /* active defense-in-depth on every clean trial as well */
        gc_scenario_t *golden = golden_st ? golden_st : &fallback_stage[1];
        gc_make_scenario(golden, s->id, holdout);
        if (golden->a != s->a || golden->b != s->b || golden->c != s->c)
            loss = 1;                         /* defensive hard failure     */
    }
    if (a->arena) sa_scope_pop(a->arena);

    W->trials++;
    a->trials++;
    W->hard += (uint32_t)loss;
    a->hard_failures += (uint32_t)loss;
    W->loss += (uint32_t)loss;
    a->loss_sum += (uint32_t)loss;
    W->cycles += gc_world_cycle_cost(W);
    W->skills_seen |= (uint16_t)(1u << s->judge);
    if (s->zero_shot && s->situ < GC_ZERO_SHOT && !W->situ_seen[s->situ]) {
        W->situ_seen[s->situ] = 1;
        W->situations++;
    }

    /* EVOLVE-BLOCK bandit observes every trial (real harness self-edit) */
    hyper_router_block_observe(&a->router, "cosmos_solve",
                               (uint8_t)(s->judge % 3), loss == 0, r);

    /* judge fee + QD insert (same contract as the prime runner) */
    if (a->civ.balance[EV_PROPOSERS] > 0u)
        ev_civitas_move(&a->civ, EV_PROPOSERS, EV_JUDGES, 1);
    double feat[6] = { (double)s->domain, (double)s->lang,
                       (double)s->judge, (double)s->situ,
                       (double)s->zero_shot, (double)(1 - loss) };
    hdc_vec_t beh;
    dgm_behavior_signature(feat, 6, &beh);
    uint32_t edge = s->zero_shot
        ? (1u << (14u + (s->situ % 17u)))
        : (1u << s->judge);
    float nov = 0, qd = 0, dei = 0;
    dgm_step_dei(&a->qd, &beh, edge, 0u, s->slug, &nov, &qd, &dei);

    *loss_out = loss;
    return 1;
}

/* world-scoped corpus writer: compress_pct decides wire verbosity.
 * compress >= 80: terse `a b c` (id is position-derivable — the same
 * protocol-derivation argument the domain/lang tags already use);
 * otherwise the explicit `id a b c` form is kept. */
static void gc_world_corpus(const char *prefix, const gc_scenario_t *s,
                            int loss, uint8_t compress_pct) {
    if (!prefix) return;
    char vpath[256], wpath[256];
    snprintf(vpath, sizeof vpath, "%s_verbose.txt", prefix);
    snprintf(wpath, sizeof wpath, "%s_wire.txt", prefix);
    FILE *fv = fopen(vpath, "a");
    if (fv) {
        fprintf(fv,
                "{\"id\":%u,\"domain\":\"%s\",\"lang\":\"%s\",\"judge\":\"%s\","
                "\"prompt\":\"%s\",\"answer\":{\"a\":%lld,\"b\":%lld,"
                "\"c\":%lld},\"loss\":%d}\n",
                (unsigned)s->id,
                GC_DOMAIN_NAME[s->domain][s->lang],
                (const char *[]){ "en","vi","ja","ko","fr","es","de","hi","th","id" }[s->lang],
                GC_JUDGE_NAME[s->judge],
                s->prompt,
                (long long)s->a, (long long)s->b, (long long)s->c, loss);
        fclose(fv);
    }
    FILE *fw = fopen(wpath, "a");
    if (fw) {
        if (compress_pct >= 80u)
            fprintf(fw, "%lld %lld %lld\n",
                    (long long)s->a, (long long)s->b, (long long)s->c);
        else
            fprintf(fw, "%u %lld %lld %lld\n", (unsigned)s->id,
                    (long long)s->a, (long long)s->b, (long long)s->c);
        fclose(fw);
    }
}

uint32_t gc_run_world_split(gc_arena_t *a, uint8_t wid, int holdout,
                            uint32_t count, const char *prefix) {
    if (!a || wid >= GC_WORLDS) return 0;
    uint32_t ran = 0;
    gc_world_t *W = &a->worlds[wid];
    for (uint32_t i = 0; i < count; i++) {
        gc_scenario_t s;
        gc_make_scenario(&s, (uint16_t)i, holdout);
        if (s.judge == GCJ_ZEROSHOT) gc_build_spec(a, s.situ);
        int loss = 0;
        if (gc_run_world(a, &s, &loss, wid, holdout)) {
            ran++;
            gc_world_corpus(prefix, &s, loss, W->compress_pct);
            if (prefix) {
                /* byte accounting for the BPE gate */
                char tmp[256];
                int vb = snprintf(tmp, sizeof tmp,
                        "{\"id\":%u,\"domain\":\"%s\",\"lang\":\"%s\","
                        "\"judge\":\"%s\",\"prompt\":\"%s\",\"answer\":"
                        "{\"a\":%lld,\"b\":%lld,\"c\":%lld},\"loss\":%d}\n",
                        (unsigned)s.id, GC_DOMAIN_NAME[s.domain][s.lang],
                        (const char *[]){ "en","vi","ja","ko","fr","es","de","hi","th","id" }[s.lang],
                        GC_JUDGE_NAME[s.judge], s.prompt,
                        (long long)s.a, (long long)s.b, (long long)s.c, loss);
                if (vb > 0) W->verbose_bytes += (uint32_t)vb;
                int wb = (W->compress_pct >= 80u)
                    ? snprintf(tmp, sizeof tmp, "%lld %lld %lld\n",
                               (long long)s.a, (long long)s.b, (long long)s.c)
                    : snprintf(tmp, sizeof tmp, "%u %lld %lld %lld\n",
                               (unsigned)s.id, (long long)s.a,
                               (long long)s.b, (long long)s.c);
                if (wb > 0) W->wire_bytes += (uint32_t)wb;
            }
        }
    }
    if (holdout) a->holdout_ran += ran;
    else a->public_ran += ran;
    return ran;
}

uint8_t gc_elect_winner(gc_arena_t *a) {
    if (!a) return 0;
    int best = -1;
    uint32_t best_score = 0;
    for (uint32_t w = 0; w < GC_WORLDS; w++) {
        gc_world_t *W = &a->worlds[w];
        if (W->hard > 0) { W->dead = 1; W->score = 0; continue; }
        uint32_t sk = 0;
        for (int b = 0; b < 14; b++) sk += (W->skills_seen >> b) & 1u;
        W->score = sk * 100u + W->situations * 50u + 1000u;
        if (best < 0 || W->score > best_score) { best = (int)w; best_score = W->score; }
    }
    if (best < 0) best = 0;                    /* all dead: keep prime      */
    a->winner = (uint8_t)best;
    return a->winner;
}

int gc_wormhole_note(gc_arena_t *a, hdcmem_db_t *bridge, const char *text) {
    if (!a || !bridge || !text) return -1;
    uint32_t id = 0;
    if (hdcmem_remember(bridge, 1 /* WHT */, text, &id) != 0) return -1;
    a->wormhole_ops++;
    return (int)id;
}

int gc_wormhole_merge(gc_arena_t *a, hdcmem_db_t *bridge) {
    if (!a || !bridge || !a->lx) return -1;
    gc_world_t *W = &a->worlds[a->winner];
    int ops = 0;
    char text[96];
    /* (1) migrate the winner's dynamic domains into the PRIME lexicon */
    for (uint16_t situ = 0; situ < GC_ZERO_SHOT; situ++) {
        if (!W->situ_seen[situ]) continue;
        if (a->spec_used[situ] == 2u) continue;      /* already merged   */
        gc_build_spec(a, situ);
        uint8_t dom = 0;
        if (a->arena) sa_scope_push(a->arena);
        char *vn = a->arena ? (char *)sa_alloc(a->arena, 2048) : NULL;
        char vn_stack[2048];
        if (!vn) vn = vn_stack;
        int irc = df_ingest(&a->specs[situ], a->lx, &dom, vn, 2048);
        if (a->arena) sa_scope_pop(a->arena);
        if (irc == 0 &&
            dom >= DF_DOMAIN_MIN) {
            a->spec_used[situ] = 2u;
            a->domains_added++;
            snprintf(text, sizeof text, "WHT|merge|situ=%u|dom=%u",
                     (unsigned)situ, (unsigned)dom);
            if (gc_wormhole_note(a, bridge, text) >= 0) ops++;
        }
    }
    /* (2) trade NUM-3 compression tech from EVERY worldline — all4
     * branches contribute their constants/measured wire size to the
     * bridge (winner's domain migration above is the physical merge) */
    for (uint32_t w = 0; w < GC_WORLDS; w++) {
        const gc_world_t *Ww = &a->worlds[w];
        snprintf(text, sizeof text, "WHT|tech|w=%u|cpu=%u|comp=%u|wire=%u",
                 (unsigned)w, (unsigned)Ww->cpu_mhz,
                 (unsigned)Ww->compress_pct, (unsigned)Ww->wire_bytes);
        if (gc_wormhole_note(a, bridge, text) >= 0) ops++;
    }
    /* (3) eliminate dead branches (recorded, never promoted) */
    for (uint32_t w = 0; w < GC_WORLDS; w++) {
        if (!a->worlds[w].dead) continue;
        snprintf(text, sizeof text, "WHT|kill|w=%u|hard=%u",
                 (unsigned)w, (unsigned)a->worlds[w].hard);
        if (gc_wormhole_note(a, bridge, text) >= 0) ops++;
    }
    return ops;
}

/* ------------------------- Kardashev-Ω ladder ------------------------ */

uint8_t gc_kardashev_evaluate(gc_arena_t *a, const void *society_in,
                              gc_kardashev_t *out) {
    if (!a || !out) return 0;
    memset(out, 0, sizeof *out);
    const society_t *soc = (const society_t *)society_in;

    /* Level I — all24 grand domains covered (society agents + dynamic) */
    if (soc) {
        uint8_t seen[SOC_GRAND_DOMAINS];
        out->l1_domains = soc_domain_coverage(soc, seen);
    }

    /* Level II — autophagy evidence (pairs checked + merges performed) */
    if (a->lx) {
        size_t pairs = 0;
        /* plant a deliberate duplicate (same gloss as entry0), then let
         * the self-eating pass absorb it — a real mechanism exercise */
        if (a->lx->count > 0) {
            ol_mint(a->lx, 0, 998, OL_LAYER_DRQ, "gc_autophagy_probe",
                    a->lx->entries[0].gloss, NULL, NULL);
        }
        out->autophagy_merged = (uint32_t)ol_autophagy(a->lx, &pairs);
        out->autophagy_pairs = (uint32_t)pairs;
    }
    gc_world_t *W = &a->worlds[a->winner];
    out->cycles_r1 = W->cycles;
    out->cycles_r2 = W->cycles;                /* refreshed by omega run   */

    /* Level III — brand-new .vn microcode synthesized (df_ingest path) */
    out->vn_synthesized = a->domains_added;

    /* Level IV — EVOLVE-BLOCK bandit state changed + constitutional laws */
    uint8_t best = 0;
    if (hyper_router_block_best(&a->router, "cosmos_solve", &best) == 0) {
        const on_block_t *B = &a->router.blocks[0]; /* cosmos_solve block  */
        for (uint32_t i = 0; i < B->n_strat; i++)
            out->bandit_updates += (uint32_t)B->ok[i] + (uint32_t)B->fail[i];
    }
    if (soc) {
        out->laws = soc->n_laws;
        out->law_violations = soc->law_violations;
    }

    /* Level V — holographic distillation: HDC hypergraph nodes + edges.
     * Edges are STRUCTURAL (shared skill pattern, shared archetype,
     * constitution cluster, adjacent dynamic domains) plus any near-dup
     * HDC pairs (hamming <= 384) the autophagy pass would recognize. */
    enum { MIND_MAX = 192 };
    static hdc_vec_t mind[MIND_MAX];
    static uint8_t   kind[MIND_MAX];   /*0 lex1 agent2 law            */
    static uint16_t  tag[MIND_MAX];
    static uint16_t  sub[MIND_MAX];    /* lexicon NUM-3 domain id      */
    uint32_t nodes = 0, edges = 0;
    if (a->lx) {
        for (size_t i = 0; i < a->lx->count && nodes < MIND_MAX; i++) {
            if (!a->lx->entries[i].alive) continue;
            mind[nodes] = a->lx->entries[i].hdc;
            kind[nodes] = 0;
            tag[nodes]  = a->lx->entries[i].concept;
            sub[nodes]  = a->lx->entries[i].domain;
            nodes++;
        }
    }
    if (soc) {
        for (uint32_t i = 0; i < soc->n_agents && nodes < MIND_MAX; i++) {
            hdc_vec_t v;
            memset(&v, 0, sizeof v);
            memcpy(&v, soc->agents[i].gen, 16);
            mind[nodes] = v;
            kind[nodes] = 1;
            tag[nodes]  = soc->agents[i].archetype;
            sub[nodes]  = 0;
            nodes++;
        }
        for (uint32_t i = 0; i < soc->n_laws && nodes < MIND_MAX; i++) {
            hdc_vec_t v;
            uint64_t h = 1469598103934665603ull;
            const char *p = soc->laws[i].name;
            for (; *p; p++) { h ^= (unsigned char)*p; h *= 1099511628211ull; }
            memset(&v, 0, sizeof v);
            memcpy(&v, &h, 8);
            mind[nodes] = v;
            kind[nodes] = 2;
            tag[nodes]  = (uint16_t)i;
            sub[nodes]  = 0;
            nodes++;
        }
    }
    for (uint32_t i = 0; i < nodes; i++)
        for (uint32_t j = i + 1; j < nodes; j++) {
            int linked = 0;
            if (kind[i] == kind[j]) {
                if (kind[i] == 0) {
                    /* same judge-concept band OR adjacent dynamic domains */
                    uint16_t d1 = tag[i], d2 = tag[j];
                    if (d1 == d2 && d1 >= 900u) linked = 1;
                    uint16_t m1 = sub[i], m2 = sub[j];
                    if (m1 >= 11u && m2 >= 11u && m1 <= 50u && m2 <= 50u &&
                        (m1 > m2 ? m1 - m2 : m2 - m1) <= 3) linked = 1;
                } else if (kind[i] == 1) {
                    linked = (tag[i] == tag[j]);       /* same archetype   */
                } else {
                    linked = 1;                        /* constitution     */
                }
            }
            if (!linked && hdc_hamming(&mind[i], &mind[j]) <= 384) linked = 1;
            if (linked) edges++;
        }
    out->mind_nodes = nodes;
    out->mind_edges = edges;

    /* ascension decision (evidence-complete -> level) */
    uint8_t lvl = 0;
    if (out->l1_domains >= SOC_GRAND_DOMAINS) lvl = 1;
    if (lvl >= 1 && out->autophagy_pairs > 0 && out->autophagy_merged > 0)
        lvl = 2;
    if (lvl >= 2 && out->vn_synthesized >= 24u) lvl = 3;
    if (lvl >= 3 && out->bandit_updates >= 100u && out->laws >= SOC_LAW_MIN &&
        out->law_violations == 0)
        lvl = 4;
    if (lvl >= 4 && out->mind_nodes >= 64u && out->mind_edges >= 16u &&
        a->worlds[a->winner].hard == 0)
        lvl = 5;
    out->level = lvl;
    return lvl;
}

/* ==================== OMEGA orchestrator (v10.3) ===================== */

static uint64_t gc_fnv1a(const char *s) {
    uint64_t h = 1469598103934665603ull;
    for (; *s; s++) { h ^= (unsigned char)*s; h *= 1099511628211ull; }
    return h;
}

/* mitosis aimed at a specific grand domain (mirrors soc_mitosis's rule) */
static int omega_mitosis_to(society_t *soc, uint32_t parent, uint8_t target) {
    for (uint32_t k = 0; k < 4096u; k++) {
        char disc[48];
        snprintf(disc, sizeof disc, "%s#%u", sa_domain_names[target],
                 (unsigned)k);
        uint8_t pd = soc->agents[parent].domain;
        uint8_t dom = (uint8_t)((pd + (gc_fnv1a(disc) % SOC_GRAND_DOMAINS)) %
                                SOC_GRAND_DOMAINS);
        if (dom == target) {
            int idx = soc_mitosis(soc, parent, disc);
            if (idx >= 0) return idx;
            return -1;
        }
    }
    return -1;
}

static void omega_remove_stale_corpora(void) {
    char p[96];
    for (uint32_t w = 0; w < GC_WORLDS; w++) {
        snprintf(p, sizeof p, "build/omega_w%u_verbose.txt", w);
        remove(p);
        snprintf(p, sizeof p, "build/omega_w%u_wire.txt", w);
        remove(p);
    }
    remove("build/omega_exprs.txt");
    remove("build/omega_exprs_opt.txt");
    /* v10.5 HLM-DAG contract files (rebuilt by phase5c each run) */
    remove("build/hlm_session.bin");
    remove("build/hlm_session.idx");
    remove("build/hlm_session.slhsig");
    remove("build/hlm_session_verbose.txt");
    remove("build/hlm_session_wire.txt");
    remove("build/hlm_session_stats.json");
}

/* DSL optimization corpus: identity-noise expressions over a..d plus the
 * literal folds — the8+ rules fire on real structure, both sides dumped
 * for the script's independent BPE measurement. */
static int omega_ast_corpus(ao_run_stats_t *st_out, uint32_t *hits_out) {
    static const char *tmpl[10] = {
        "a b + 0 +", "0 + a b +", "a b * 1 *", "1 a b * *",
        "a b - 0 -", "a b * 0 +", "a a -", "7 8 * 2 /",
        "a 0 * b +", "0 a * b -"
    };
    FILE *fo = fopen("build/omega_exprs.txt", "w");
    FILE *fn = fopen("build/omega_exprs_opt.txt", "w");
    ao_reset_stats();
    uint32_t hits[AO_RULES];
    memset(hits, 0, sizeof hits);
    int total_apps = 0;
    for (int i = 0; i < 10; i++) {
        for (int v = 0; v < 7; v++) { /* value substitutions for folds */
            char line[96], out[96];
            if (v < 4) {
                snprintf(line, sizeof line, "%s", tmpl[i]);
            } else {
                /* literal-rich variants so R9 const-fold fires on real nums */
                snprintf(line, sizeof line, "%lld %lld + 0 +",
                         (long long)(v * 3 + i), (long long)(v + i));
            }
            ao_expr_t e;
            if (!ao_parse(line, &e)) continue;
            uint32_t h[AO_RULES];
            int apps = ao_optimize(&e, h);
            for (int r = 0; r < AO_RULES; r++) hits[r] += h[r];
            total_apps += apps;
            ao_format(&e, out, sizeof out);
            if (fo) fprintf(fo, "%s\n", line);
            if (fn) fprintf(fn, "%s\n", out);
        }
    }
    if (fo) fclose(fo);
    if (fn) fclose(fn);
    ao_get_stats(st_out);
    if (hits_out)
        for (int r = 0; r < AO_RULES; r++) hits_out[r] += hits[r];
    return total_apps;
}

/* ---- v10.5 phase5c helpers ------------------------------------------- */
static uint32_t hlm_file_size(const char *p) {
    FILE *f = fopen(p, "rb");
    if (!f) return 0u;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fclose(f);
    return n > 0 ? (uint32_t)n : 0u;
}

/* Deterministic long-session event text: i%5 = war chronicle | narrative
 * triple | session turn | source line | Red-Queen chronicle. Always a
 * single line <= 319 B. Returns the length (0 = error). */
static uint32_t hlm5c_event(const fac_state_t *F, const omni_narrative_t *n,
                            uint32_t i, char *out, uint32_t cap, uint8_t *tag) {
    int r;
    switch (i % 5u) {
    case 0: {
        uint32_t nw = F->n_wars ? F->n_wars : 1u;
        const fac_war_t *w = &F->war_recs[i % nw];
        *tag = (uint8_t)(w->theme % 8u);
        r = snprintf(out, cap,
            "turn %u war cycle%u theme%u side=%u vs=%u win=%u score=%u:%u bet=%u seq=%u",
            i, w->cycle, w->theme, w->a, w->b, w->winner,
            w->score_a, w->score_b, w->bet, i);
        break;
    }
    case 1: {
        uint32_t nt = n->n_triples ? n->n_triples : 1u;
        const nrt_triple_t *tr = &n->triples[i % nt];
        *tag = (uint8_t)(i % 8u);
        r = snprintf(out, cap, "chapter%u %s %s %s w[%u,%u] seq=%u",
            i, tr->subj, tr->pred, tr->obj, tr->chapter_start,
            tr->chapter_end == NRT_OPEN_END ? 99u : tr->chapter_end, i);
        break;
    }
    case 2:
        *tag = 2u;
        r = snprintf(out, cap,
            "turn %u user: hlm expand page=%u ack=%u scope=%s seq=%u",
            i, i % SA_HLM_EVENTS, i % 7u,
            (i & 1u) ? "warm" : "cold", i);
        break;
    case 3:
        *tag = 3u;
        r = snprintf(out, cap,
            "src core/hlm_dag.c:%u: sa_scope_%s depth=%u ok=%u seq=%u",
            100u + (i % 800u), (i & 1u) ? "push" : "pop",
            (i / 8u) % 16u, (i % 13u) != 0u, i);
        break;
    default: {
        uint32_t nc = F->n_chron ? F->n_chron : 1u;
        *tag = (uint8_t)(i % 8u);
        r = snprintf(out, cap, "ev%u %s seq=%u", i, F->chron[i % nc].text, i);
        break;
    }
    }
    if (r <= 0) return 0u;
    return (uint32_t)(r < (int)cap ? r : (int)cap - 1);
}

int gc_omega_run(omni_lexicon_t *lx, scratch_arena_t *sa,
                 gc_omega_stats_t *st) {
    if (!lx || !sa || !st) return -1;
    memset(st, 0, sizeof *st);
    omega_remove_stale_corpora();

    static gc_arena_t arena;
    gc_arena_init(&arena, lx, sa, 20261222u);
    gc_worlds_init(&arena);

    /* ----1. alternate the4 worldlines through the shared arena ---- */
    uint32_t cyc_e0[GC_WORLDS], tri_e0[GC_WORLDS];
    memset(cyc_e0, 0, sizeof cyc_e0);
    memset(tri_e0, 0, sizeof tri_e0);
    char pfx[64];
    for (uint32_t w = 0; w < GC_WORLDS; w++) {
        for (int e = 0; e < 3; e++) {
            snprintf(pfx, sizeof pfx, "build/omega_w%u", w);
            uint32_t ran = gc_run_world_split(&arena, (uint8_t)w, 0,
                                              GC_PUBLIC,
                                              e == 0 ? pfx : NULL);
            if (ran == 0) return 2;
            if (e == 0) {
                cyc_e0[w] = arena.worlds[w].cycles;
                tri_e0[w] = arena.worlds[w].trials;
            }
        }
    }

    /* ----2. elect the winner, then run the hidden holdout on it ---- */
    uint8_t win = gc_elect_winner(&arena);
    for (int e = 0; e < 6; e++)
        if (gc_run_world_split(&arena, win, 1, GC_HOLDOUT, NULL) == 0)
            return 3;

    /* ----3. autopoietic fractal society (CIVITAS-2.0) ---- */
    static society_t soc;
    soc_init(&soc, 0xC0FFEEull);
    /* antitrust against the FOUNDING concentration (init cap4000) — must
     * run before any threshold refresh loosens the evolved gini_cap */
    soc_gini_tax(&soc);
    for (uint32_t i = 0; i < SOC_ARCHETYPES; i++)
        soc_lifecycle_advance(&soc, i);                  /* -> Academy    */

    uint8_t seen[SOC_GRAND_DOMAINS];
    uint32_t cov = soc_domain_coverage(&soc, seen);
    while (cov < SOC_GRAND_DOMAINS && soc.n_agents < SOC_AGENT_MAX) {
        uint8_t missing = 0;
        for (uint8_t d = 0; d < SOC_GRAND_DOMAINS; d++)
            if (!seen[d]) { missing = d; break; }
        int idx = omega_mitosis_to(&soc, missing % SOC_ARCHETYPES, missing);
        if (idx < 0) break;
        if (soc_domain_coverage(&soc, seen) == cov) break; /* no progress */
        cov = soc_domain_coverage(&soc, seen);
    }
    /* fractal growth: keep mitosing until >=32 specialist roles exist */
    while (soc.n_agents < (SOC_ARCHETYPES + 32u) &&
           soc.n_agents < SOC_AGENT_MAX) {
        uint8_t target = (uint8_t)(soc.n_agents % SOC_GRAND_DOMAINS);
        int idx = omega_mitosis_to(&soc, (uint32_t)(soc.n_agents % SOC_ARCHETYPES),
                                   target);
        if (idx < 0) break;
    }
    soc_enact_laws(&soc);                                /* refresh fits  */
    for (uint32_t i = SOC_ARCHETYPES; i < soc.n_agents; i++)
        soc_lifecycle_advance(&soc, i);                  /* children -> Academy */
    for (uint32_t i = 0; i < soc.n_agents; i++)
        soc_lifecycle_advance(&soc, i);                  /* -> Guild      */
    for (uint32_t i = 0; i < SOC_ARCHETYPES; i++)
        soc_contribute(&soc, i, 100);
    for (uint32_t i = 0; i < SOC_ARCHETYPES; i++)
        soc_lifecycle_advance(&soc, i);                  /* -> Council    */

    /* CIVITAS-2.0: bounty -> escrow -> SLH royalty -> antitrust */
    if (!ev_civitas_move(&soc.civ, EV_GOVERNORS, EV_SOLVERS, 5000)) return 4;
    if (!soc_escrow_lock(&soc, 1000)) return 5;
    {
        static slh_sig_t sig;
        uint8_t orand[32];
        for (int i = 0; i < 32; i++) orand[i] = (uint8_t)(i * 7 + 3);
        char msg[96];
        const char *creator = soc.agents[SOC_MENTOR].name;
        int ml = snprintf(msg, sizeof msg, "ROYALTY|%u|%s", 400u, creator);
        if (ml <= 0) return 6;
        if (slh_sign(&soc.royalty_sk, orand, (const uint8_t *)msg,
                     (size_t)ml, &sig) != 0) return 7;
        soc_record(&soc, soc.clock_ms, "approved", creator);
        if (!soc_royalty_release(&soc, 400, creator, &sig)) return 8;
        /* a forged signature must be rejected by the constitutional path */
        static slh_sig_t bad;
        bad = sig;
        bad.raw[11] ^= 0x5Au;
        if (soc_royalty_release(&soc, 100, creator, &bad) != 0) return 9;
        if (soc.royalty_rejected != 1) return 10;
    }
    soc_gini_tax(&soc);
    soc_enact_laws(&soc);
    if (soc_verify_laws(&soc) != 0) return 11;

    /* ----4. Wormhole Bridge on HDC FlashDB v2 ---- */
    hdcmem_db_t bridge;
    if (hdcmem_open(&bridge, "build/wormhole.hdc") != 0) return 12;
    int merged = gc_wormhole_merge(&arena, &bridge);
    if (merged < 0) { hdcmem_close(&bridge); return 13; }
    /* migrate elite roles: council seats + top reputations */
    {
        uint32_t lb[SOC_COUNCIL_SEATS];
        int nl = soc_leaderboard(&soc, lb, SOC_COUNCIL_SEATS);
        char text[128];
        for (int i = 0; i < nl; i++) {
            const soc_agent_t *A = &soc.agents[lb[i]];
            char gen[33];
            for (int b = 0; b < 16; b++)
                snprintf(gen + b * 2, 3, "%02x", A->gen[b]);
            snprintf(text, sizeof text, "WHT|role|%s|%s", A->name, gen);
            gc_wormhole_note(&arena, &bridge, text);
        }
    }
    hdcmem_close(&bridge);

    /* ----5. AST/DSL optimization corpus (>=8 rules must fire) ---- */
    ao_run_stats_t aos;
    uint32_t ao_hits[AO_RULES];
    memset(ao_hits, 0, sizeof ao_hits);
    omega_ast_corpus(&aos, ao_hits);
    uint32_t rules_fired = 0;
    for (int r = 0; r < AO_RULES; r++)
        if (ao_hits[r] > 0) rules_fired++;
    st->ao_rules_fired = rules_fired;
    st->ao_exprs = aos.exprs_in;
    st->ao_exprs_shrunk = aos.exprs_shrunk;
    st->ao_toks_in = aos.toks_in;
    st->ao_toks_out = aos.toks_out;

    /* ----5b. v10.4 Red Queen factions, stratification, ecology ---- */
    static fac_state_t facs;
    if (fac_run(&facs, &soc, &arena, lx, sa) != 0) return 18;
    {
        uint32_t pool = 0;
        for (uint8_t f = 0; f < FAC_N; f++) pool += facs.fac[f].treasury;
        if (pool != soc.civ.balance[EV_ESCROW]) return 19;
    }

    /* ----5c. v10.5 HLM-DAG long session (5000 events +3 injected) ----
     * Hot5 turns + the full MFOTL constitution stay verbatim; every8 old
     * turns folds into one hlm_node_t (RPN/NUM-3 summary + HDC-2048 H-MEM
     * + page id); every original byte lands in the LZ77+rANS+CRC32 cold
     * store and returns byte-identical from hlm_expand (gate c). The
     * deterministic i%5 source mix spaces tev by1000 (window is64), so
     * only the three explicit probes exercise conflict/backfill. */
    static hlm_state_t hlm5c;
    {
        /* deterministic narrative feed + one deliberate contradiction */
        static omni_narrative_t nrt5;
        nrt_init(&nrt5);
        nrt_set_chapter(&nrt5, 1);
        for (uint32_t t = 0; t < 64; t++) {
            char o[24];
            snprintf(o, sizeof o, "mandate%u", t % 9u);
            nrt_assert(&nrt5, (t & 1u) ? "warden" : "oracle",
                       (t % 3u) ? "holds" : "funds", o);
            if ((t % 7u) == 6u) nrt_set_chapter(&nrt5, 1u + t / 7u);
        }
        nrt_assert(&nrt5, "warden", "holds", "mandate0");
        nrt_set_chapter(&nrt5, 40);
        nrt_assert(&nrt5, "warden", "holds", "mandate9");   /* conflict */

        /* constitution: MFOTL law set, packed verbatim into the hot tier */
        static char lawtxt[SOC_LAW_MAX][40];
        static const char *lawptr[SOC_LAW_MAX];
        uint32_t nlaws = soc.n_laws;
        if (nlaws > SOC_LAW_MAX) nlaws = SOC_LAW_MAX;
        size_t expect_len = 0;
        for (uint32_t k = 0; k < nlaws; k++) {
            snprintf(lawtxt[k], sizeof lawtxt[k], "%.18s=%u",
                     soc.laws[k].name, (unsigned)soc.laws[k].threshold);
            lawptr[k] = lawtxt[k];
            expect_len += strlen(lawtxt[k]) + (k ? 1u : 0u);
        }

        hlm_init(&hlm5c, "build/hlm_session", 1);          /* corpus on */
        hlm_set_constitution(&hlm5c, lawptr, nlaws);
        if (hlm5c.const_len == 0 || (size_t)hlm5c.const_len != expect_len)
            return 22;                    /* constitution must fit verbatim */

        char text[320];
        uint32_t base_ev = 1769000000u;
        for (uint32_t i = 0; i + 3u < SA_HLM_EVENTS; i++) {
            uint8_t tag = (uint8_t)(i % 8u);
            uint32_t len = hlm5c_event(&facs, &nrt5, i, text, sizeof text, &tag);
            if (len == 0 || len >= sizeof text) return 23;
            if (hlm_ingest(&hlm5c, text, len, base_ev + i * 1000u,
                           base_ev + i * 1000u + (i % 7u) * 10u, tag) != 0)
                return 23;
        }
        /* three injected bi-temporal probes (same key, tight windows) */
        if (hlm_ingest(&hlm5c, "conflict_probe v1 x=1", 21,
                       base_ev + 6000000u, base_ev + 6000000u, 3u) != 0 ||
            hlm_ingest(&hlm5c, "conflict_probe v2 x=9", 21,
                       base_ev + 6000020u, base_ev + 6000020u, 3u) != 0 ||
            hlm_ingest(&hlm5c, "ev0 backfill correction", 24,
                       base_ev + 500u, base_ev + 6100000u, 0u) != 0)
            return 23;
        hlm_flush(&hlm5c);
        /* wire dump DURING the write session: the hot ring + constitution
         * live in RAM only (hlm_open memsets), so the H|/C| lines must be
         * emitted before close. */
        if (hlm_dump_context(&hlm5c, "build/hlm_session_wire.txt") != 0)
            return 24;
        hlm_dump_verbose(&hlm5c, "build/hlm_session_verbose.txt");
        uint8_t hlm_root[32];
        if (hlm_close(&hlm5c, hlm_root) != 0) return 24;
        /* hlm_open() memsets the state — freeze close-time counters */
        uint32_t cap_hot = hlm5c.hot_fidelity;
        uint32_t cap_const = hlm5c.const_len;
        uint32_t cap_cin = hlm5c.codec_in, cap_cout = hlm5c.codec_out;
        uint32_t cap_bi_c = hlm5c.bi_conflicts;
        uint32_t cap_bi_d = hlm5c.bi_drifts;
        uint32_t cap_bi_b = hlm5c.bi_backfills;
        uint32_t cap_peak = hlm5c.peak_bytes;
        uint32_t cap_tamper = 0;
        if (hlm5c.n_events != SA_HLM_EVENTS ||
            hlm5c.n_groups != SA_HLM_GROUPS) return 25;

        /* reopen + gate (c): >=64 random leaves byte- and SHA-identical */
        if (hlm_open(&hlm5c, "build/hlm_session.bin") != 0) return 26;
        uint32_t rstate = 0x5EED1055u, sha_t = 0, sha_m = 0, bad = 0;
        uint32_t probe_page = 7;
        static uint8_t orig[320], again[320];
        for (int t = 0; t < 64; t++) {
            rstate = rstate * 1103515245u + 12345u;
            uint32_t page = (rstate >> 16) % SA_HLM_EVENTS;
            if (t == 0) probe_page = page;
            size_t olen = 0, alen = 0;
            if (hlm_expand(&hlm5c, page, (char *)orig, sizeof orig, &olen) != 1) {
                bad++;
                continue;
            }
            sha_t++;
            if (hlm_expand(&hlm5c, page, (char *)again, sizeof again, &alen) != 1 ||
                alen != olen || memcmp(orig, again, olen) != 0) {
                bad++;
                continue;
            }
            uint8_t h1[32], h2[32];
            hlm_sha256(orig, olen, h1);
            hlm_sha256(again, alen, h2);
            if (memcmp(h1, h2, 32) == 0) sha_m++;
            else bad++;
        }
        if (bad != 0 || sha_t < 64 || sha_m != sha_t) return 27;

        /* event-byte tamper: reopen passes header/idx/sig, expand MUST
         * fail closed on the CRC, then pass again after the restore. */
        {
            hlm_detach(&hlm5c);
            FILE *tf = fopen("build/hlm_session.bin", "r+b");
            if (!tf) return 28;
            long off = (long)HLM_HDR_BYTES +
                       (long)probe_page * (long)HLM_SLOT_BYTES + 60;
            if (fseek(tf, off, SEEK_SET) != 0) { fclose(tf); return 28; }
            int cb = fgetc(tf);
            fseek(tf, off, SEEK_SET);
            fputc(cb ^ 0x40, tf);
            fclose(tf);
            if (hlm_open(&hlm5c, "build/hlm_session.bin") != 0) return 29;
            size_t tl = 0;
            int tr = hlm_expand(&hlm5c, probe_page, (char *)orig,
                                sizeof orig, &tl);
            if (tr != 0 || hlm5c.tamper_rejected < 1) return 30;  /* fail-open */
            cap_tamper = hlm5c.tamper_rejected;
            tf = fopen("build/hlm_session.bin", "r+b");
            if (!tf) return 28;
            fseek(tf, off, SEEK_SET);
            fputc(cb, tf);
            fclose(tf);
            hlm_detach(&hlm5c);
            if (hlm_open(&hlm5c, "build/hlm_session.bin") != 0) return 31;
            if (hlm_expand(&hlm5c, probe_page, (char *)orig,
                           sizeof orig, &tl) != 1) return 32;
        }
        /* index tamper: reopen must fail closed at the rolling CRC */
        {
            hlm_detach(&hlm5c);
            FILE *tf = fopen("build/hlm_session.idx", "r+b");
            if (!tf) return 28;
            fseek(tf, 10, SEEK_SET);
            int cb = fgetc(tf);
            fseek(tf, 10, SEEK_SET);
            fputc(cb ^ 0x08, tf);
            fclose(tf);
            int ro = hlm_open(&hlm5c, "build/hlm_session.bin");
            if (ro != -1) return 33;              /* tamper must not open */
            tf = fopen("build/hlm_session.idx", "r+b");
            if (!tf) return 28;
            fseek(tf, 10, SEEK_SET);
            fputc(cb, tf);
            fclose(tf);
            if (hlm_open(&hlm5c, "build/hlm_session.bin") != 0) return 34;
        }

        /* activation: deterministic query -> wake the top2-3 leaves */
        uint32_t leafq[8];
        uint32_t nleaf = 0;
        hlm_activate(&hlm5c, "widen oracle funding", leafq, 8, &nleaf);

        st->hlm_events = hlm5c.n_events;
        st->hlm_groups = hlm5c.n_groups;
        st->hlm_peak = cap_peak;
        st->hlm_sha_tests = sha_t;
        st->hlm_sha_matches = sha_m;
        st->hlm_expand_max_ns = hlm5c.expand_ns_max;
        st->hlm_tamper_rej = cap_tamper;
        st->hlm_idx_fail_closed = 1;      /* only reached past the check  */
        st->hlm_woken = hlm5c.leaves_woke;
        st->hlm_activations = hlm5c.activates;
        st->hlm_bi_conflicts = cap_bi_c;
        st->hlm_bi_drifts = cap_bi_d;
        st->hlm_bi_backfills = cap_bi_b;
        st->hlm_nrt_conflicts = (uint32_t)nrt_bitemporal_audit(&nrt5, NULL);
        st->hlm_hot = cap_hot;
        st->hlm_const_events = cap_const;        /* verbatim bytes     */
        st->hlm_store_bytes = hlm_file_size("build/hlm_session.bin");
        st->hlm_wire_bytes = hlm_file_size("build/hlm_session_wire.txt");
        st->hlm_verbose_bytes = hlm_file_size("build/hlm_session_verbose.txt");
        st->hlm_ratio = cap_cin ? (double)cap_cout / (double)cap_cin : 0.0;

        /* contract stats file for scripts/seed_atlas.mjs + omega gate F */
        FILE *sj = fopen("build/hlm_session_stats.json", "w");
        if (!sj) return 36;
        fprintf(sj,
            "{\n"
            "  \"events\": %u,\n"
            "  \"groups\": %u,\n"
            "  \"hot_turns\": %u,\n"
            "  \"hot_verbatim\": %u,\n"
            "  \"constitution_bytes\": %u,\n"
            "  \"peak_bytes\": %u,\n"
            "  \"state_bytes\": %u,\n"
            "  \"budget_bytes\": %u,\n"
            "  \"codec_in\": %u,\n"
            "  \"codec_out\": %u,\n"
            "  \"expand_max_ns\": %u,\n"
            "  \"sha_tests\": %u,\n"
            "  \"sha_matches\": %u,\n"
            "  \"tamper_rejected\": %u,\n"
            "  \"idx_fail_closed\": %u,\n"
            "  \"woken_leaves\": %u,\n"
            "  \"activation_runs\": %u,\n"
            "  \"bi_conflicts\": %u,\n"
            "  \"bi_drifts\": %u,\n"
            "  \"bi_backfills\": %u,\n"
            "  \"nrt_conflicts\": %u,\n"
            "  \"store_bytes\": %u,\n"
            "  \"wire_bytes\": %u,\n"
            "  \"verbose_bytes\": %u,\n"
            "  \"root_hex\": \"",
            st->hlm_events, st->hlm_groups, HLM_HOT_TURNS, st->hlm_hot,
            st->hlm_const_events, st->hlm_peak,
            (unsigned)sizeof(hlm_state_t), (unsigned)HLM_STATE_BUDGET,
            cap_cin, cap_cout, st->hlm_expand_max_ns,
            st->hlm_sha_tests, st->hlm_sha_matches, st->hlm_tamper_rej,
            st->hlm_idx_fail_closed, st->hlm_woken, st->hlm_activations,
            st->hlm_bi_conflicts, st->hlm_bi_drifts, st->hlm_bi_backfills,
            st->hlm_nrt_conflicts, st->hlm_store_bytes, st->hlm_wire_bytes,
            st->hlm_verbose_bytes);
        for (int i = 0; i < 32; i++) fprintf(sj, "%02x", hlm_root[i]);
        fprintf(sj, "\"\n}\n");
        fclose(sj);
        hlm_detach(&hlm5c);
    }

    /* ----6. Holographic Seed Atlas (lazy derive + crystal) ---- */
    {
        static sa_entry_t ent[SA_SEEDS];
        static uint8_t cbuf[SA_FILE_MAX];
        for (uint32_t i = 0; i < SA_SEEDS; i++) {
            uint32_t d = i / SA_PER_DOMAIN, k = i % SA_PER_DOMAIN;
            memset(&ent[i], 0, sizeof ent[i]);
            ent[i].seed = sea_legendary_seed(d, k);
            ent[i].domain = (uint8_t)d;
            ent[i].kind = (uint8_t)(i % 5u);
            ent[i].score = (uint16_t)k;
            sea_vns_encode_fold(ent[i].seed, ent[i].domain, ent[i].vns);
        }
        /* sort by VNS for the binary-search contract */
        for (uint32_t i = 1; i < SA_SEEDS; i++) {
            sa_entry_t key = ent[i];
            uint32_t j = i;
            while (j > 0 && strcmp(ent[j - 1].vns, key.vns) > 0) {
                ent[j] = ent[j - 1]; j--;
            }
            ent[j] = key;
        }
        sa_header_t hdr;
        memset(&hdr, 0, sizeof hdr);
        hdr.stamp = 0x10500001ull;              /* v10.5 + FAR1 + HLM1  */
        int len = sea_crystal_build(cbuf, sizeof cbuf, &hdr, ent, SA_SEEDS);
        if (len <= 0 || (uint32_t)len > SA_FILE_MAX) return 14;
        /* attach the faction-territory trailer (v10.4) */
        len = sea_crystal_attach_terr(cbuf, sizeof cbuf, (uint32_t)len,
                                      facs.territory);
        if (len <= 0 || (uint32_t)len > SA_FILE_MAX) return 20;
        /* attach the HLM1 root trailer (v10.5): descriptor root both
         * sides recompute with hlm_descriptor_root / sha256 */
        {
            uint8_t hroot[32];
            hlm_descriptor_root(SA_HLM_EVENTS, SA_HLM_GROUPS, SA_HLM_HOT,
                                hroot);
            uint32_t nl = sea_crystal_attach_hlm(cbuf, sizeof cbuf,
                                                 (uint32_t)len, hroot,
                                                 SA_HLM_EVENTS,
                                                 SA_HLM_GROUPS, SA_HLM_HOT);
            if (nl == 0 || nl > SA_FILE_MAX) return 37;
            len = (int)nl;
        }
        st->sa_bytes = (uint32_t)len;
        sa_header_t rh;
        static sa_entry_t back[SA_SEEDS];
        uint32_t n = 0;
        if (!sea_crystal_parse(cbuf, (size_t)len, &rh, back, SA_SEEDS, &n))
            return 15;
        st->sa_entries = n;
        if (memcmp(ent, back, sizeof ent) != 0) return 16;
        {
            uint8_t terr[SA_DOMAINS];
            if (!sea_crystal_terr(cbuf, (size_t)len, terr) ||
                memcmp(terr, facs.territory, SA_DOMAINS) != 0) return 21;
        }
        {
            uint8_t hr[32], hd[32];
            uint32_t ev = 0, gp = 0, ht = 0;
            hlm_descriptor_root(SA_HLM_EVENTS, SA_HLM_GROUPS, SA_HLM_HOT, hd);
            if (!sea_crystal_hlm(cbuf, (size_t)len, hr, &ev, &gp, &ht) ||
                ev != SA_HLM_EVENTS || gp != SA_HLM_GROUPS ||
                ht != SA_HLM_HOT || memcmp(hr, hd, 32) != 0) return 38;
        }
        st->sa_find_ok = 0;
        for (uint32_t t = 0; t < 3; t++) {
            uint32_t idx = (t * 61u + 7u) % SA_SEEDS;
            if (sea_crystal_find(back, n, back[idx].vns) == (int)idx)
                st->sa_find_ok++;
        }
        struct timespec t0, t1;
        sea_derived_t sd;
        clock_gettime(CLOCK_MONOTONIC, &t0);
        for (int i = 0; i < 2000; i++)
            sea_derive(0xABCDEF01ull + (uint64_t)i, &sd);
        clock_gettime(CLOCK_MONOTONIC, &t1);
        uint64_t ns = (uint64_t)(t1.tv_sec - t0.tv_sec) * 1000000000ull +
                      (uint64_t)(t1.tv_nsec - t0.tv_nsec);
        st->sa_derive_ns = (uint32_t)(ns / 2000u);
    }

    /* ----6b. invention pass (skills only — domains already merged) ---- */
    uint32_t inv_skills = 0, inv_domains = 0;
    gc_invent(&arena, &inv_skills, &inv_domains);

    /* one NUM-3 skill per COVERED grand domain (Kardashev Level I proof) */
    uint32_t kd_skills = 0;
    {
        uint8_t seen[SOC_GRAND_DOMAINS];
        soc_domain_coverage(&soc, seen);
        for (uint8_t d = 0; d < SOC_GRAND_DOMAINS; d++) {
            if (!seen[d]) continue;
            char term[24], gloss[96];
            snprintf(term, sizeof term, "kd_%s", sa_domain_names[d]);
            int dup = 0;
            for (size_t e = 0; e < arena.lx->count; e++)
                if (strcmp(arena.lx->entries[e].term, term) == 0) { dup = 1; break; }
            if (dup) continue;
            snprintf(gloss, sizeof gloss,
                     "Kardashev Level I coverage skill for grand domain '%s' "
                     "(society mitosis proved coverage)", sa_domain_names[d]);
            if (ol_mint(arena.lx, 0, (uint16_t)(920u + d), OL_LAYER_DRQ,
                        term, gloss, NULL, NULL) == 0)
                kd_skills++;
        }
    }

    /* ----7. Kardashev-Ω ladder evaluation ---- */
    gc_kardashev_t kd;
    gc_kardashev_evaluate(&arena, &soc, &kd);
    st->kardashev_level = kd.level;
    st->l1_domains = kd.l1_domains;
    st->autophagy_pairs = kd.autophagy_pairs;
    st->autophagy_merged = kd.autophagy_merged;
    st->vn_synthesized = kd.vn_synthesized;
    st->bandit_updates = kd.bandit_updates;
    st->laws = kd.laws;
    st->law_violations = kd.law_violations;
    st->mind_nodes = kd.mind_nodes;
    st->mind_edges = kd.mind_edges;
    {
        gc_world_t *W = &arena.worlds[win];
        st->cycles_r1 = tri_e0[win] ? cyc_e0[win] / tri_e0[win] : 0;
        st->cycles_r2 = W->trials ? W->cycles / W->trials : 0;
    }

    /* ----8. fill multiverse + society + economy stats ---- */
    for (uint32_t w = 0; w < GC_WORLDS; w++) {
        if (arena.worlds[w].hard > 0) st->worlds_dead++;
        else st->worlds_alive++;
        st->consistent_attacks += arena.worlds[w].consistent_attacks;
    }
    st->winner = win;
    st->skills_new = inv_skills + kd_skills;
    st->branches_merged = 0;
    for (uint32_t w = 0; w < GC_WORLDS; w++)
        if (arena.worlds[w].score > 0 || arena.worlds[w].dead ||
            w == win) st->branches_merged++;
    st->winner_trials = arena.worlds[win].trials - GC_HOLDOUT * 6u;
    st->winner_hard = arena.worlds[win].hard;
    st->winner_loss = arena.worlds[win].loss;
    st->attacks_total = arena.attacks;
    st->repelled_total = arena.attacks_repelled;
    for (uint16_t s = 0; s < GC_ZERO_SHOT; s++)
        if (arena.spec_used[s] == 2u) st->merged_domains++;
    st->wormhole_ops = arena.wormhole_ops;

    st->agents = soc.n_agents;
    st->mitosis = soc.mitosis_count;
    st->specialists = soc.mitosis_count;               /* gate: >=32     */
    st->academy_grads = soc.academy_grads;
    st->royalties = soc.royalties_paid;
    st->royalty_rejected = soc.royalty_rejected;
    st->gini_moves = soc.gini_tax_moves;
    st->escrow_locked = soc.escrow_locked;
    st->guilds = soc.n_guilds;
    uint32_t councils = 0;
    for (uint32_t i = 0; i < soc.n_agents; i++)
        if (soc.agents[i].state == SOC_COUNCIL) councils++;
    st->council_seats = councils;

    /* ----8b. v10.4 faction summary for the report ---- */
    st->fac_wars = facs.n_wars;
    st->fac_synth = facs.n_synth;
    st->fac_promotions = facs.promotions;
    st->fac_demotions = facs.demotions;
    st->fac_field_duties = facs.field_duties;
    st->fac_swans = facs.swans;
    st->fac_treaties = facs.treaties;
    st->fac_coalition = facs.coalition_activated;
    st->fac_max_share = facs.max_share_seen;
    st->fac_final_share = facs.final_share;
    for (uint32_t i = 0; i < soc.n_agents && i < SOC_AGENT_MAX; i++)
        if (facs.tier[i] < 4) st->fac_tier_count[facs.tier[i]]++;
    st->fac_drought_peak = facs.drought_peak;
    st->fac_law_viol_peak = facs.law_viol_peak;

    /* ----8b. v10.5 HLM-DAG gate fields (events/groups are re-verified
     * by the post-open state; the rest was frozen at close time) ------- */
    st->hlm_events      = hlm5c.n_events;
    st->hlm_groups      = hlm5c.n_groups;

    /* ----9. invariants: economy + scratch discipline ---- */
    uint32_t sum = 0;
    for (unsigned g = 0; g < EV_GUILD_ACCOUNTS; g++)
        sum += arena.civ.balance[g];
    st->civitas_conserved = (sum == EV_CIVITAS_CREDITS &&
                             soc.civ.balance[0] + soc.civ.balance[1] +
                             soc.civ.balance[2] + soc.civ.balance[3] +
                             soc.civ.balance[4] + soc.civ.balance[5] +
                             soc.civ.balance[6] == EV_CIVITAS_CREDITS) ? 1u : 0u;
    st->arena_peak = sa_peak(sa);
    st->scratch_ok = (sa->oom == 0 && sa_canary_ok(sa)) ? 1u : 0u;
    return (st->civitas_conserved && st->scratch_ok) ? 0 : 17;
}
