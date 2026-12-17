#ifndef GENESIS_GRAMMAR_H
#define GENESIS_GRAMMAR_H

#include <stddef.h>
#include <stdint.h>

typedef enum { LANG_EN = 0, LANG_VI, LANG_JA, LANG_KO, LANG_VINEXT } glang_t;

typedef enum {
    AST_NONE = 0,
    AST_FN_BINOP,   /* fn <name>(<a>, <b>) { return <a> <op> <b>; } */
    AST_IF_PRINT,   /* if (<var> <cmp> <val>) { print_str("<msg>"); } */
    AST_UI_WIDGET   /* widget <kind> "<label>" x y w h color */
} gast_kind_t;

typedef struct {
    gast_kind_t kind;
    char name[64];
    char a[32];
    char b[32];
    char op[8];      /* +, -, *, / or >, <, == */
    int64_t val;
    char msg[128];
    int x, y, w, h;
    char color[32];
} gast_t;

/* Parse a natural-language statement in EN/VI/JA/KO (auto-detected) into canonical AST */
int  grammar_parse(const char *utf8_text, gast_t *out_ast, glang_t *detected_lang);
/* Linearize canonical AST into any of EN/VI/JA/KO or executable ViNext (.vn) */
int  grammar_linearize(const gast_t *ast, glang_t lang, char *out, size_t cap);
/* Pillar 3: Spiced Self-Play Anchor — verify round-trip stability across all 4 human languages */
int  grammar_anchor_verify(const gast_t *ast);
int  grammar_ast_equal(const gast_t *x, const gast_t *y);
const char *grammar_lang_name(glang_t lang);

#endif
