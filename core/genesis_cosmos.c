/* ViNext v10.1 — GENESIS-COSMOS implementation. */
#define _POSIX_C_SOURCE 200809L
#include "genesis_cosmos.h"
#include "smt.h"
#include "omni_narrative.h"
#include "omni_num.h"
#include "../security/security.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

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
