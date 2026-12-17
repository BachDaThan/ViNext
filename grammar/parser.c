#include "parser.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char *grammar_lang_name(glang_t lang) {
    switch (lang) {
    case LANG_EN: return "en"; case LANG_VI: return "vi";
    case LANG_JA: return "ja"; case LANG_KO: return "ko";
    case LANG_VINEXT: return "vinext";
    default: return "unknown";
    }
}

typedef struct { char tok[128]; int quoted; } gtok_t;

static int tokenize(const char *s, gtok_t *out, int maxt) {
    int n = 0;
    const char *p = s;
    while (*p && n < maxt) {
        while (*p && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n' || *p == ',' || *p == ';')) p++;
        if (!*p) break;
        if (*p == '"') {
            p++;
            size_t k = 0;
            while (*p && *p != '"' && k + 1 < sizeof(out[n].tok)) out[n].tok[k++] = *p++;
            out[n].tok[k] = '\0';
            out[n].quoted = 1;
            if (*p == '"') p++;
            n++;
        } else {
            size_t k = 0;
            while (*p && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n' && *p != ',' && *p != ';' &&
                   k + 1 < sizeof(out[n].tok)) {
                out[n].tok[k++] = *p++;
            }
            out[n].tok[k] = '\0';
            out[n].quoted = 0;
            n++;
        }
    }
    return n;
}

static int teq(const gtok_t *t, const char *s) { return !t->quoted && strcmp(t->tok, s) == 0; }

static const char *match_arith(const char *t) {
    if (strcmp(t, "plus") == 0 || strcmp(t, "+") == 0 ||
        strcmp(t, "c\xe1\xbb\x99ng") == 0 || strcmp(t, "cong") == 0 ||
        strcmp(t, "\xe8\xb6\xb3\xe3\x81\x99") == 0 ||
        strcmp(t, "\xeb\x8d\x94\xed\x95\x98\xea\xb8\xb0") == 0) return "+";
    if (strcmp(t, "minus") == 0 || strcmp(t, "-") == 0 ||
        strcmp(t, "tr\xe1\xbb\xab") == 0 || strcmp(t, "tru") == 0 ||
        strcmp(t, "\xe5\xbc\x95\xe3\x81\x8f") == 0 ||
        strcmp(t, "\xeb\xb9\xbc\xea\xb8\xb0") == 0) return "-";
    if (strcmp(t, "times") == 0 || strcmp(t, "*") == 0 ||
        strcmp(t, "nh\xc3\xa2n") == 0 || strcmp(t, "nhan") == 0 ||
        strcmp(t, "\xe6\x8e\x9b\xe3\x81\x91\xe3\x82\x8b") == 0 ||
        strcmp(t, "\xea\xb3\xb1\xed\x95\x98\xea\xb8\xb0") == 0) return "*";
    if (strcmp(t, "over") == 0 || strcmp(t, "/") == 0 ||
        strcmp(t, "chia") == 0 ||
        strcmp(t, "\xe5\x89\xb2\xe3\x82\x8b") == 0 ||
        strcmp(t, "\xeb\x82\x98\xeb\x88\x84\xea\xb8\xb0") == 0) return "/";
    return NULL;
}

static const char *match_cmp(const char *t) {
    if (strcmp(t, "gt") == 0 || strcmp(t, ">") == 0 ||
        strcmp(t, "l\xe1\xbb\x9bn_h\xc6\xa1n") == 0 || strcmp(t, "lon_hon") == 0 ||
        strcmp(t, "\xe3\x82\x88\xe3\x82\x8a\xe5\xa4\xa7\xe3\x81\x8d\xe3\x81\x84") == 0 ||
        strcmp(t, "\xeb\xb3\xb4\xeb\x8b\xa4\xed\x81\xbc") == 0) return ">";
    if (strcmp(t, "lt") == 0 || strcmp(t, "<") == 0 ||
        strcmp(t, "nh\xe1\xbb\x8f_h\xc6\xa1n") == 0 || strcmp(t, "nho_hon") == 0 ||
        strcmp(t, "\xe3\x82\x88\xe3\x82\x8a\xe5\xb0\x8f\xe3\x81\x95\xe3\x81\x84") == 0 ||
        strcmp(t, "\xeb\xb3\xb4\xeb\x8b\xa4\xec\x9e\x91\xec\x9d\x8c") == 0) return "<";
    if (strcmp(t, "eq") == 0 || strcmp(t, "==") == 0 ||
        strcmp(t, "b\xe1\xba\xb1ng") == 0 || strcmp(t, "bang") == 0 ||
        strcmp(t, "\xe7\xad\x89\xe3\x81\x97\xe3\x81\x84") == 0 ||
        strcmp(t, "\xea\xb0\x99\xec\x9d\x8c") == 0) return "==";
    return NULL;
}

static void copy_s(char *dst, size_t cap, const char *src) {
    if (cap == 0) return;
    size_t n = strlen(src);
    if (n >= cap) n = cap - 1;
    memcpy(dst, src, n);
    dst[n] = '\0';
}

int grammar_parse(const char *utf8_text, gast_t *ast, glang_t *detected_lang) {
    gtok_t t[32];
    int n = tokenize(utf8_text, t, 32);
    if (n < 4) return -1;
    memset(ast, 0, sizeof(*ast));
    glang_t lang = LANG_EN;

    /* 1. Function declaration:
     * EN: function <name> <a> and <b> return <a> <op> <b>
     * VI: hàm <name> <a> và <b> trả_về <a> <op> <b>
     * JA: 関数 <name> <a> と <b> 返す <a> <op> <b>
     * KO: 함수 <name> <a> 와 <b> 반환 <a> <op> <b>
     */
    int off = 0;
    if (teq(&t[0], "create") || teq(&t[0], "t\xe1\xba\xa1o") || teq(&t[0], "tao")) off = 1;
    if (n >= off + 9 && (teq(&t[off], "function") || teq(&t[off], "fn") ||
                         teq(&t[off], "h\xc3\xa0m") || teq(&t[off], "ham") ||
                         teq(&t[off], "\xe9\x96\xa2\xe6\x95\xb0") ||
                         teq(&t[off], "\xed\x95\xa8\xec\x88\x98"))) {
        if (teq(&t[off], "h\xc3\xa0m") || teq(&t[off], "ham")) lang = LANG_VI;
        else if (teq(&t[off], "\xe9\x96\xa2\xe6\x95\xb0")) lang = LANG_JA;
        else if (teq(&t[off], "\xed\x95\xa8\xec\x88\x98")) lang = LANG_KO;
        const char *op = match_arith(t[off + 7].tok);
        if (!op) return -1;
        ast->kind = AST_FN_BINOP;
        copy_s(ast->name, sizeof(ast->name), t[off + 1].tok);
        copy_s(ast->a, sizeof(ast->a), t[off + 2].tok);
        copy_s(ast->b, sizeof(ast->b), t[off + 4].tok);
        copy_s(ast->op, sizeof(ast->op), op);
        if (detected_lang) *detected_lang = lang;
        return 0;
    }

    /* 2. Conditional print:
     * EN: if <x> <cmp> <val> then print "<msg>"
     * VI: nếu <x> <cmp> <val> thì in "<msg>"
     * JA: もし <x> <cmp> <val> なら 出力 "<msg>"
     * KO: 만약 <x> <cmp> <val> 이면 출력 "<msg>"
     */
    if (n >= 7 && (teq(&t[0], "if") || teq(&t[0], "n\xe1\xba\xbfu") || teq(&t[0], "neu") ||
                   teq(&t[0], "\xe3\x82\x82\xe3\x81\x97") ||
                   teq(&t[0], "\xeb\xa7\x8c\xec\x95\xbd"))) {
        if (teq(&t[0], "n\xe1\xba\xbfu") || teq(&t[0], "neu")) lang = LANG_VI;
        else if (teq(&t[0], "\xe3\x82\x82\xe3\x81\x97")) lang = LANG_JA;
        else if (teq(&t[0], "\xeb\xa7\x8c\xec\x95\xbd")) lang = LANG_KO;
        const char *cmp = match_cmp(t[2].tok);
        if (!cmp) return -1;
        ast->kind = AST_IF_PRINT;
        copy_s(ast->a, sizeof(ast->a), t[1].tok);
        copy_s(ast->op, sizeof(ast->op), cmp);
        ast->val = strtoll(t[3].tok, NULL, 10);
        copy_s(ast->msg, sizeof(ast->msg), t[6].tok);
        if (detected_lang) *detected_lang = lang;
        return 0;
    }

    /* 3. UI widget declaration (used by Bidirectional Live UI):
     * EN/VI/JA/KO: button|nút|ボタン|버튼 "<label>" <x> <y> <w> <h> "<color>"
     */
    if (n >= off + 7 && (teq(&t[off], "button") || teq(&t[off], "n\xc3\xbat") ||
                         teq(&t[off], "\xe3\x83\x9c\xe3\x82\xbf\xe3\x83\xb3") ||
                         teq(&t[off], "\xeb\xb2\x84\xed\x8a\xbc"))) {
        if (teq(&t[off], "n\xc3\xbat")) lang = LANG_VI;
        else if (teq(&t[off], "\xe3\x83\x9c\xe3\x82\xbf\xe3\x83\xb3")) lang = LANG_JA;
        else if (teq(&t[off], "\xeb\xb2\x84\xed\x8a\xbc")) lang = LANG_KO;
        ast->kind = AST_UI_WIDGET;
        copy_s(ast->name, sizeof(ast->name), "button");
        copy_s(ast->msg, sizeof(ast->msg), t[off + 1].tok);
        ast->x = atoi(t[off + 2].tok);
        ast->y = atoi(t[off + 3].tok);
        ast->w = atoi(t[off + 4].tok);
        ast->h = atoi(t[off + 5].tok);
        copy_s(ast->color, sizeof(ast->color), t[off + 6].tok);
        if (detected_lang) *detected_lang = lang;
        return 0;
    }
    return -1;
}

static const char *arith_word(const char *op, glang_t l) {
    int i = (op[0] == '+') ? 0 : (op[0] == '-' ? 1 : (op[0] == '*' ? 2 : 3));
    static const char *tbl[4][4] = {
        { "plus", "minus", "times", "over" },
        { "c\xe1\xbb\x99ng", "tr\xe1\xbb\xab", "nh\xc3\xa2n", "chia" },
        { "\xe8\xb6\xb3\xe3\x81\x99", "\xe5\xbc\x95\xe3\x81\x8f", "\xe6\x8e\x9b\xe3\x81\x91\xe3\x82\x8b", "\xe5\x89\xb2\xe3\x82\x8b" },
        { "\xeb\x8d\x94\xed\x95\x98\xea\xb8\xb0", "\xeb\xb9\xbc\xea\xb8\xb0", "\xea\xb3\xb1\xed\x95\x98\xea\xb8\xb0", "\xeb\x82\x98\xeb\x88\x84\xea\xb8\xb0" }
    };
    return tbl[l][i];
}

static const char *cmp_word(const char *op, glang_t l) {
    int i = (op[0] == '>') ? 0 : (op[0] == '<' ? 1 : 2);
    static const char *tbl[4][3] = {
        { "gt", "lt", "eq" },
        { "l\xe1\xbb\x9bn_h\xc6\xa1n", "nh\xe1\xbb\x8f_h\xc6\xa1n", "b\xe1\xba\xb1ng" },
        { "\xe3\x82\x88\xe3\x82\x8a\xe5\xa4\xa7\xe3\x81\x8d\xe3\x81\x84", "\xe3\x82\x88\xe3\x82\x8a\xe5\xb0\x8f\xe3\x81\x95\xe3\x81\x84", "\xe7\xad\x89\xe3\x81\x97\xe3\x81\x84" },
        { "\xeb\xb3\xb4\xeb\x8b\xa4\xed\x81\xbc", "\xeb\xb3\xb4\xeb\x8b\xa4\xec\x9e\x91\xec\x9d\x8c", "\xea\xb0\x99\xec\x9d\x8c" }
    };
    return tbl[l][i];
}

int grammar_linearize(const gast_t *ast, glang_t lang, char *out, size_t cap) {
    if (ast->kind == AST_FN_BINOP) {
        if (lang == LANG_VINEXT) {
            return snprintf(out, cap, "fn %s(%s: i64, %s: i64) -> i64 { return %s %s %s; }",
                            ast->name, ast->a, ast->b, ast->a, ast->op, ast->b) > 0 ? 0 : -1;
        }
        static const char *fnw[4]  = { "function", "h\xc3\xa0m", "\xe9\x96\xa2\xe6\x95\xb0", "\xed\x95\xa8\xec\x88\x98" };
        static const char *andw[4] = { "and", "v\xc3\xa0", "\xe3\x81\xa8", "\xec\x99\x80" };
        static const char *retw[4] = { "return", "tr\xe1\xba\xa3_v\xe1\xbb\x81", "\xe8\xbf\x94\xe3\x81\x99", "\xeb\xb0\x98\xed\x99\x98" };
        snprintf(out, cap, "%s %s %s %s %s %s %s %s %s",
                 fnw[lang], ast->name, ast->a, andw[lang], ast->b, retw[lang],
                 ast->a, arith_word(ast->op, lang), ast->b);
        return 0;
    }
    if (ast->kind == AST_IF_PRINT) {
        if (lang == LANG_VINEXT) {
            snprintf(out, cap, "if (%s %s %lld) { print_str(\"%s\\n\"); }",
                     ast->a, ast->op, (long long)ast->val, ast->msg);
            return 0;
        }
        static const char *ifw[4] = { "if", "n\xe1\xba\xbfu", "\xe3\x82\x82\xe3\x81\x97", "\xeb\xa7\x8c\xec\x95\xbd" };
        static const char *thw[4] = { "then", "th\xc3\xac", "\xe3\x81\xaa\xe3\x82\x89", "\xec\x9d\xb4\xeb\xa9\xb4" };
        static const char *prw[4] = { "print", "in", "\xe5\x87\xba\xe5\x8a\x9b", "\xec\xb6\x9c\xeb\xa0\xa5" };
        snprintf(out, cap, "%s %s %s %lld %s %s \"%s\"",
                 ifw[lang], ast->a, cmp_word(ast->op, lang), (long long)ast->val,
                 thw[lang], prw[lang], ast->msg);
        return 0;
    }
    if (ast->kind == AST_UI_WIDGET) {
        static const char *bw[4] = { "button", "n\xc3\xbat", "\xe3\x83\x9c\xe3\x82\xbf\xe3\x83\xb3", "\xeb\xb2\x84\xed\x8a\xbc" };
        if (lang == LANG_VINEXT) {
            snprintf(out, cap, "ui_button(\"%s\", %d, %d, %d, %d, \"%s\");",
                     ast->msg, ast->x, ast->y, ast->w, ast->h, ast->color);
            return 0;
        }
        snprintf(out, cap, "%s \"%s\" %d %d %d %d \"%s\"",
                 bw[lang], ast->msg, ast->x, ast->y, ast->w, ast->h, ast->color);
        return 0;
    }
    return -1;
}

int grammar_ast_equal(const gast_t *x, const gast_t *y) {
    return x->kind == y->kind &&
           strcmp(x->name, y->name) == 0 &&
           strcmp(x->a, y->a) == 0 && strcmp(x->b, y->b) == 0 &&
           strcmp(x->op, y->op) == 0 && x->val == y->val &&
           strcmp(x->msg, y->msg) == 0 &&
           x->x == y->x && x->y == y->y && x->w == y->w && x->h == y->h &&
           strcmp(x->color, y->color) == 0;
}

int grammar_anchor_verify(const gast_t *ast) {
    glang_t langs[4] = { LANG_EN, LANG_VI, LANG_JA, LANG_KO };
    for (int i = 0; i < 4; i++) {
        char buf[512];
        if (grammar_linearize(ast, langs[i], buf, sizeof(buf)) != 0) return 0;
        gast_t back;
        if (grammar_parse(buf, &back, NULL) != 0) return 0;
        if (!grammar_ast_equal(ast, &back)) return 0;
    }
    return 1;
}
