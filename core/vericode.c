#include "vericode.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define VC_MAX_VARS 32

typedef struct {
    char names[VC_MAX_VARS][32];
    int  count;
} vc_symtab_t;

static int vc_var(vc_symtab_t *st, const char *name) {
    for (int i = 0; i < st->count; i++) {
        if (strcmp(st->names[i], name) == 0) return i + 1; /* 1-based for dl_solver_t */
    }
    if (st->count >= VC_MAX_VARS) return -1;
    snprintf(st->names[st->count], 32, "%s", name);
    return ++st->count;
}

static void trim(char *s) {
    size_t n = strlen(s);
    while (n > 0 && isspace((unsigned char)s[n - 1])) s[--n] = '\0';
    size_t i = 0;
    while (s[i] && isspace((unsigned char)s[i])) i++;
    if (i > 0) memmove(s, s + i, n - i + 1);
}

static int parse_int(const char *s, int64_t *v) {
    if (!s || !s[0]) return 0;
    char *end = NULL;
    long long r = strtoll(s, &end, 10);
    if (end == s || *end != '\0') return 0;
    *v = (int64_t)r;
    return 1;
}

static int is_ident(const char *s) {
    if (!s || !s[0] || !(isalpha((unsigned char)s[0]) || s[0] == '_')) return 0;
    for (size_t i = 1; s[i]; i++) {
        if (!(isalnum((unsigned char)s[i]) || s[i] == '_')) return 0;
    }
    return 1;
}

typedef struct {
    char lhs[32], op[4], rhs[32];
} vc_pred_t;

static int parse_pred(const char *expr, vc_pred_t *out) {
    static const char *ops[] = { "<=", ">=", "==", "!=", "<", ">" };
    for (int k = 0; k < 6; k++) {
        const char *p = strstr(expr, ops[k]);
        if (!p) continue;
        size_t ll = (size_t)(p - expr);
        size_t ol = strlen(ops[k]);
        if (ll == 0 || ll >= sizeof(out->lhs)) continue;
        memcpy(out->lhs, expr, ll); out->lhs[ll] = '\0'; trim(out->lhs);
        snprintf(out->op, sizeof(out->op), "%s", ops[k]);
        snprintf(out->rhs, sizeof(out->rhs), "%s", p + ol); trim(out->rhs);
        /* Strip trailing punctuation */
        size_t rl = strlen(out->rhs);
        while (rl > 0 && (out->rhs[rl - 1] == ';' || out->rhs[rl - 1] == ',')) out->rhs[--rl] = '\0';
        trim(out->rhs);
        if (out->lhs[0] && out->rhs[0]) return 1;
    }
    return 0;
}

static void add_pred_to_dl(dl_solver_t *dl, vc_symtab_t *st, const vc_pred_t *p) {
    int64_t c = 0;
    if (is_ident(p->lhs) && parse_int(p->rhs, &c)) {
        int u = vc_var(st, p->lhs);
        if (u < 0) return;
        if (strcmp(p->op, "<=") == 0) dl_add_le(dl, u, c);
        else if (strcmp(p->op, "<") == 0 && c > INT64_MIN) dl_add_le(dl, u, c - 1);
        else if (strcmp(p->op, ">=") == 0) dl_add_ge(dl, u, c);
        else if (strcmp(p->op, ">") == 0 && c < INT64_MAX) dl_add_ge(dl, u, c + 1);
        else if (strcmp(p->op, "==") == 0) { dl_add_le(dl, u, c); dl_add_ge(dl, u, c); }
    } else if (is_ident(p->lhs) && is_ident(p->rhs)) {
        int u = vc_var(st, p->lhs), v = vc_var(st, p->rhs);
        if (u < 0 || v < 0) return;
        if (strcmp(p->op, "<=") == 0) dl_add_diff(dl, u, v, 0);
        else if (strcmp(p->op, "<") == 0) dl_add_diff(dl, u, v, -1);
        else if (strcmp(p->op, ">=") == 0) dl_add_diff(dl, v, u, 0);
        else if (strcmp(p->op, ">") == 0) dl_add_diff(dl, v, u, -1);
        else if (strcmp(p->op, "==") == 0) { dl_add_diff(dl, u, v, 0); dl_add_diff(dl, v, u, 0); }
    }
}

static int prove_pred(const dl_solver_t *dl, vc_symtab_t *st, const vc_pred_t *p, dl_solver_t *cex_out) {
    int u = -1, v = -1;
    int64_t c = 0;
    int64_t bound = 0;
    int is_eq = 0;
    if (is_ident(p->lhs) && parse_int(p->rhs, &c)) {
        u = vc_var(st, p->lhs); v = 0;
        if (strcmp(p->op, "<=") == 0) bound = c;
        else if (strcmp(p->op, "<") == 0 && c > INT64_MIN) bound = c - 1;
        else if (strcmp(p->op, ">=") == 0 && c > INT64_MIN) { int t = u; u = 0; v = t; bound = -c; }
        else if (strcmp(p->op, ">") == 0 && c < INT64_MAX && c > INT64_MIN + 1) { int t = u; u = 0; v = t; bound = -(c + 1); }
        else if (strcmp(p->op, "==") == 0) is_eq = 1;
        else if (strcmp(p->op, "!=") == 0 && c > INT64_MIN && c < INT64_MAX) {
            return dl_prove_diff(dl, 0, u, -(c + 1)) || dl_prove_diff(dl, u, 0, c - 1);
        } else return -1;
    } else if (is_ident(p->lhs) && is_ident(p->rhs)) {
        u = vc_var(st, p->lhs); v = vc_var(st, p->rhs);
        if (strcmp(p->op, "<=") == 0) bound = 0;
        else if (strcmp(p->op, "<") == 0) bound = -1;
        else if (strcmp(p->op, ">=") == 0) { int t = u; u = v; v = t; bound = 0; }
        else if (strcmp(p->op, ">") == 0) { int t = u; u = v; v = t; bound = -1; }
        else if (strcmp(p->op, "==") == 0) is_eq = 2;
        else return -1;
    } else {
        return -1;
    }
    if (is_eq == 1) {
        return (dl_prove_diff(dl, u, 0, c) && (c > INT64_MIN && dl_prove_diff(dl, 0, u, -c))) ? 1 : 0;
    }
    if (is_eq == 2) {
        return (dl_prove_diff(dl, u, v, 0) && dl_prove_diff(dl, v, u, 0)) ? 1 : 0;
    }
    if (dl_prove_diff(dl, u, v, bound)) return 1;
    if (cex_out && bound > INT64_MIN && bound < INT64_MAX) {
        *cex_out = *dl;
        dl_add_diff(cex_out, v, u, -(bound + 1));
        if (!dl_check_sat(cex_out)) return 1;
    }
    return 0;
}

static const char *match_tag(const char *line, const char *tag) {
    size_t tl = strlen(tag);
    if (strncmp(line, tag, tl) == 0 && (line[tl] == ':' || isspace((unsigned char)line[tl]))) {
        const char *p = line + tl;
        if (*p == ':') p++;
        while (*p && isspace((unsigned char)*p)) p++;
        return p;
    }
    return NULL;
}

static void append_guard(char *buf, size_t cap, size_t *pos, const char *cond) {
    int w = snprintf(buf + *pos, cap - *pos, "    require(%s);\n", cond);
    if (w > 0 && (size_t)w < cap - *pos) *pos += (size_t)w;
}

vericode_status_t vericode_verify_source(const char *src, vericode_report_t *rep_out) {
    vericode_report_t rep;
    memset(&rep, 0, sizeof(rep));
    if (!src) {
        rep.status = VC_GUARDED;
        if (rep_out) *rep_out = rep;
        return rep.status;
    }

    vc_symtab_t st; memset(&st, 0, sizeof(st));
    dl_solver_t dl; dl_init(&dl, VC_MAX_VARS);
    vc_pred_t ensures[32];
    char ensure_raw[32][128];
    int nens = 0;

    size_t spos = 0;
    int hw = snprintf(rep.synth_code, sizeof(rep.synth_code), "// Track B synthesized ViNext guards\n");
    if (hw > 0) spos = (size_t)hw;

    const char *p = src;
    while (*p) {
        const char *nl = strchr(p, '\n');
        size_t ll = nl ? (size_t)(nl - p) : strlen(p);
        char line[256];
        if (ll >= sizeof(line)) ll = sizeof(line) - 1;
        memcpy(line, p, ll); line[ll] = '\0';
        trim(line);
        p = nl ? nl + 1 : p + ll;

        if (strncmp(line, "//", 2) == 0) {
            char *c = line + 2;
            while (*c && isspace((unsigned char)*c)) c++;
            const char *val = NULL;
            if ((val = match_tag(c, "@intent")) || (val = match_tag(c, "@y_dinh"))) {
                snprintf(rep.intent, sizeof(rep.intent), "%s", val);
            } else if ((val = match_tag(c, "@require")) || (val = match_tag(c, "@yeu_cau"))) {
                vc_pred_t pr;
                if (parse_pred(val, &pr)) {
                    add_pred_to_dl(&dl, &st, &pr);
                    rep.requires_count++;
                    append_guard(rep.synth_code, sizeof(rep.synth_code), &spos, val);
                }
            } else if ((val = match_tag(c, "@ensure")) || (val = match_tag(c, "@dam_bao"))) {
                vc_pred_t pr;
                if (nens < 32 && parse_pred(val, &pr)) {
                    ensures[nens] = pr;
                    snprintf(ensure_raw[nens], sizeof(ensure_raw[nens]), "%s", val);
                    nens++;
                }
            } else if ((val = match_tag(c, "@assign"))) {
                char lhs[32], rhs[32]; int64_t k = 0; char sign = '+';
                if (sscanf(val, " %31[A-Za-z0-9_] = %31[A-Za-z0-9_] %c %lld",
                           lhs, rhs, &sign, (long long *)&k) == 4 && is_ident(lhs) && is_ident(rhs)) {
                    int u = vc_var(&st, lhs), v = vc_var(&st, rhs);
                    if (sign == '-') k = -k;
                    if (u > 0 && v > 0) { dl_add_diff(&dl, u, v, k); dl_add_diff(&dl, v, u, -k); }
                }
            }
        } else {
            /* Lightweight body extraction: `let/return y = x + c;` */
            char lhs[32], rhs[32]; long long k = 0; char sign = '+';
            if (strncmp(line, "let ", 4) == 0 || strncmp(line, "mut ", 4) == 0) {
                const char *b = line + 4;
                if (sscanf(b, " %31[A-Za-z0-9_] = %31[A-Za-z0-9_] %c %lld", lhs, rhs, &sign, &k) == 4) {
                    if (is_ident(lhs) && is_ident(rhs)) {
                        int u = vc_var(&st, lhs), v = vc_var(&st, rhs);
                        int64_t off = (sign == '-') ? -(int64_t)k : (int64_t)k;
                        if (u > 0 && v > 0) { dl_add_diff(&dl, u, v, off); dl_add_diff(&dl, v, u, -off); }
                    }
                } else if (sscanf(b, " %31[A-Za-z0-9_] = %lld", lhs, &k) == 2 && is_ident(lhs)) {
                    int u = vc_var(&st, lhs);
                    if (u > 0) { dl_add_le(&dl, u, (int64_t)k); dl_add_ge(&dl, u, (int64_t)k); }
                }
            } else if (strncmp(line, "return ", 7) == 0 || strncmp(line, "ret ", 4) == 0) {
                const char *b = (line[3] == ' ') ? line + 4 : line + 7;
                if (sscanf(b, " %31[A-Za-z0-9_] %c %lld", rhs, &sign, &k) == 3 && is_ident(rhs)) {
                    int u = vc_var(&st, "ret"), v = vc_var(&st, rhs);
                    int64_t off = (sign == '-') ? -(int64_t)k : (int64_t)k;
                    if (u > 0 && v > 0) { dl_add_diff(&dl, u, v, off); dl_add_diff(&dl, v, u, -off); }
                } else if (sscanf(b, " %31[A-Za-z0-9_]", rhs) == 1 && is_ident(rhs)) {
                    int u = vc_var(&st, "ret"), v = vc_var(&st, rhs);
                    if (u > 0 && v > 0) { dl_add_diff(&dl, u, v, 0); dl_add_diff(&dl, v, u, 0); }
                }
            }
        }
    }

    /* Infer safety invariant from VI/EN natural-language intent when no explicit @ensure given */
    if (nens == 0 && rep.intent[0] &&
        (strstr(rep.intent, "non-negative") || strstr(rep.intent, "khong am") ||
         strstr(rep.intent, "không âm"))) {
        vc_pred_t pr;
        if (parse_pred("ret >= 0", &pr)) {
            ensures[nens] = pr;
            snprintf(ensure_raw[nens], sizeof(ensure_raw[nens]), "ret >= 0");
            nens++;
        }
    }

    rep.vars_count = st.count;
    rep.ensures_count = nens;
    int refuted = 0, unproved = 0;
    for (int i = 0; i < nens; i++) {
        dl_solver_t cex;
        memset(&cex, 0, sizeof(cex));
        int ok = prove_pred(&dl, &st, &ensures[i], &cex);
        if (ok == 1) {
            rep.ensures_proved++;
        } else if (ok == 0) {
            refuted = 1;
            append_guard(rep.synth_code, sizeof(rep.synth_code), &spos, ensure_raw[i]);
            rep.guards_emitted++;
            if (!rep.counterexample[0]) {
                size_t cp = 0;
                int w = snprintf(rep.counterexample, sizeof(rep.counterexample), "violates '%.96s' with ", ensure_raw[i]);
                if (w > 0) cp = (size_t)w < sizeof(rep.counterexample) ? (size_t)w : sizeof(rep.counterexample) - 1;
                for (int vi = 0; vi < st.count && vi < 6; vi++) {
                    char piece[64];
                    int pw = snprintf(piece, sizeof(piece), "%s%.24s=%lld",
                                      vi ? ", " : "", st.names[vi], (long long)cex.model[vi + 1]);
                    if (pw > 0 && (size_t)pw < sizeof(piece) && cp + (size_t)pw < sizeof(rep.counterexample)) {
                        memcpy(rep.counterexample + cp, piece, (size_t)pw + 1u);
                        cp += (size_t)pw;
                    }
                }
            }
        } else {
            unproved = 1;
            append_guard(rep.synth_code, sizeof(rep.synth_code), &spos, ensure_raw[i]);
            rep.guards_emitted++;
        }
    }
    if (nens > 0 && !refuted && !unproved) rep.status = VC_PROVED;
    else if (refuted) rep.status = VC_REFUTED;
    else rep.status = VC_GUARDED;
    if (rep_out) *rep_out = rep;
    return rep.status;
}
