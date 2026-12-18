/*
 * ViNext v5.0 — Universal Official-Language Backend Emitter (C11, Rust, TS, WASI 0.3)
 */
#include "vn_transpile.h"
#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- Growable string / byte buffer ---- */
typedef struct {
    char  *data;
    size_t len;
    size_t cap;
} sbuf_t;

static void sb_init(sbuf_t *b) { b->data = NULL; b->len = 0; b->cap = 0; }
static int sb_grow(sbuf_t *b, size_t need) {
    if (b->len + need + 1 <= b->cap) return 1;
    size_t nc = b->cap ? b->cap * 2 : 1024;
    while (nc < b->len + need + 1) nc *= 2;
    char *p = (char *)realloc(b->data, nc);
    if (!p) return 0;
    b->data = p; b->cap = nc;
    return 1;
}
static void sb_put(sbuf_t *b, const char *s, size_t n) {
    if (!sb_grow(b, n)) return;
    if (n > 0) memcpy(b->data + b->len, s, n);
    b->len += n; b->data[b->len] = '\0';
}
static void sb_puts(sbuf_t *b, const char *s) { sb_put(b, s, strlen(s)); }
static void sb_putc(sbuf_t *b, char c) { sb_put(b, &c, 1); }
static void sb_printf(sbuf_t *b, const char *fmt, ...) {
    char tmp[512];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(tmp, sizeof(tmp), fmt, ap);
    va_end(ap);
    if (n > 0) sb_put(b, tmp, (size_t)((size_t)n < sizeof(tmp) ? (size_t)n : sizeof(tmp) - 1));
}
static void sb_indent(sbuf_t *b, int d) {
    for (int i = 0; i < d; i++) sb_puts(b, "    ");
}

/* ---- Growable binary buffer (for Wasm) ---- */
typedef struct { uint8_t *d; size_t len, cap; } bbuf_t;
static void bb_init(bbuf_t *b) { b->d = NULL; b->len = b->cap = 0; }
static void bb_free(bbuf_t *b) { free(b->d); b->d = NULL; b->len = b->cap = 0; }
static void bb_b(bbuf_t *b, uint8_t v) {
    if (b->len >= b->cap) {
        size_t nc = b->cap ? b->cap * 2 : 256;
        uint8_t *p = (uint8_t *)realloc(b->d, nc);
        if (!p) return;
        b->d = p; b->cap = nc;
    }
    b->d[b->len++] = v;
}
static void bb_bytes(bbuf_t *b, const uint8_t *p, size_t n) {
    for (size_t i = 0; i < n; i++) bb_b(b, p[i]);
}
static void bb_uleb(bbuf_t *b, uint32_t v) {
    do { uint8_t c = (uint8_t)(v & 0x7fu); v >>= 7; if (v) c |= 0x80u; bb_b(b, c); } while (v);
}
static void bb_sleb64(bbuf_t *b, int64_t v) {
    int more = 1;
    while (more) {
        uint8_t c = (uint8_t)(v & 0x7f);
        v >>= 7;
        if ((v == 0 && !(c & 0x40)) || (v == -1 && (c & 0x40))) more = 0;
        else c |= 0x80u;
        bb_b(b, c);
    }
}
static void bb_sec(bbuf_t *b, uint8_t id, const bbuf_t *body) {
    bb_b(b, id); bb_uleb(b, (uint32_t)body->len); bb_bytes(b, body->d, body->len);
}

/* ---- Lexer ---- */
typedef enum {
    TK_EOF = 0, TK_INT, TK_STR, TK_ID,
    TK_FN, TK_LET, TK_CONST, TK_STRUCT, TK_IMPORT,
    TK_IF, TK_ELSE, TK_WHILE, TK_FOR, TK_RET, TK_BRK, TK_CNT,
    TK_REQ, TK_TRY, TK_REC, TK_TRUE, TK_FALSE,
    TK_LP, TK_RP, TK_LB, TK_RB, TK_BK_L, TK_BK_R,
    TK_COM, TK_SEMI, TK_COL, TK_DOT, TK_ARROW,
    TK_EQ, TK_PEQ, TK_MEQ,
    TK_EE, TK_NE, TK_LT, TK_LE, TK_GT, TK_GE,
    TK_PLUS, TK_MINUS, TK_STAR, TK_SLASH, TK_MOD,
    TK_AND, TK_OR, TK_XOR, TK_BNOT, TK_SHL, TK_SHR,
    TK_LAND, TK_LOR, TK_NOT
} tk_kind_t;

typedef struct {
    tk_kind_t kind;
    int64_t   ival;
    char      text[128];
    int       line;
} tok_t;

typedef struct {
    const char *src;
    size_t      pos, len;
    int         line;
    tok_t       cur;
    char        err[256];
    int         has_err;
} lex_t;

static void lex_err(lex_t *l, const char *msg) {
    if (!l->has_err) {
        l->has_err = 1;
        snprintf(l->err, sizeof(l->err), "line %d: %s", l->line, msg);
    }
}

static int is_id_start(unsigned char c) { return isalpha(c) || c == '_' || c >= 0x80; }
static int is_id_cont(unsigned char c)  { return is_id_start(c) || isdigit(c); }

static tk_kind_t classify_kw(const char *s) {
    if (!strcmp(s,"fn") || !strcmp(s,"ham") || !strcmp(s,"h\xc3\xa0m") || !strcmp(s,"\xe9\x96\xa2\xe6\x95\xb0") || !strcmp(s,"\xed\x95\xa8\xec\x88\x98")) return TK_FN;
    if (!strcmp(s,"let") || !strcmp(s,"mut") || !strcmp(s,"bien") || !strcmp(s,"bi\xe1\xba\xbfn") || !strcmp(s,"\xe5\xa4\x89\xe6\x95\xb0") || !strcmp(s,"\xeb\xb3\x80\xec\x88\x98")) return TK_LET;
    if (!strcmp(s,"const") || !strcmp(s,"hang") || !strcmp(s,"h\xe1\xba\xb1ng")) return TK_CONST;
    if (!strcmp(s,"struct") || !strcmp(s,"cautruc") || !strcmp(s,"c\xe1\xba\xa5u_tr\xc3\xba""c")) return TK_STRUCT;
    if (!strcmp(s,"import") || !strcmp(s,"nhap") || !strcmp(s,"nh\xe1\xba\xadp")) return TK_IMPORT;
    if (!strcmp(s,"if") || !strcmp(s,"neu") || !strcmp(s,"n\xe1\xba\xbfu") || !strcmp(s,"\xe3\x82\x82\xe3\x81\x97") || !strcmp(s,"\xeb\xa7\x8c\xec\x95\xbd")) return TK_IF;
    if (!strcmp(s,"else") || !strcmp(s,"khongthi") || !strcmp(s,"ng\xc6\xb0\xe1\xbb\xa3""c_l\xe1\xba\xa1i")) return TK_ELSE;
    if (!strcmp(s,"while") || !strcmp(s,"trongkhi") || !strcmp(s,"trong_khi") || !strcmp(s,"\xe9\x96\x93") || !strcmp(s,"\xeb\x8f\x99\xec\x95\x88")) return TK_WHILE;
    if (!strcmp(s,"for") || !strcmp(s,"lap") || !strcmp(s,"l\xe1\xba\xb7p")) return TK_FOR;
    if (!strcmp(s,"return") || !strcmp(s,"trave") || !strcmp(s,"tr\xe1\xba\xa3_v\xe1\xbb\x81") || !strcmp(s,"\xe8\xbf\x94\xe3\x81\x99") || !strcmp(s,"\xeb\xb0\x98\xed\x99\x98")) return TK_RET;
    if (!strcmp(s,"break") || !strcmp(s,"dung") || !strcmp(s,"d\xe1\xbb\xabng")) return TK_BRK;
    if (!strcmp(s,"continue") || !strcmp(s,"tieptuc") || !strcmp(s,"ti\xe1\xba\xbfp_t\xe1\xbb\xa5""c")) return TK_CNT;
    if (!strcmp(s,"require") || !strcmp(s,"dambao") || !strcmp(s,"\xc4\x91\xe1\xba\xa3m_b\xe1\xba\xa3o")) return TK_REQ;
    if (!strcmp(s,"try") || !strcmp(s,"baove") || !strcmp(s,"b\xe1\xba\xa3o_v\xe1\xbb\x87")) return TK_TRY;
    if (!strcmp(s,"recover") || !strcmp(s,"phuchoi") || !strcmp(s,"ph\xe1\xbb\xa5""c_h\xe1\xbb\x93i")) return TK_REC;
    if (!strcmp(s,"true") || !strcmp(s,"dung_gt")) return TK_TRUE;
    if (!strcmp(s,"false") || !strcmp(s,"sai")) return TK_FALSE;
    return TK_ID;
}

static void sanitize_ident(const char *raw, char *out, size_t cap) {
    /* Convert non-ASCII identifiers deterministically to valid ASCII identifiers for C11/Rust/TS/WIT */
    int ascii = 1;
    for (size_t i = 0; raw[i]; i++) if ((unsigned char)raw[i] >= 0x80) { ascii = 0; break; }
    if (ascii) { snprintf(out, cap, "%s", raw); return; }
    uint32_t h = 2166136261u;
    for (size_t i = 0; raw[i]; i++) { h ^= (unsigned char)raw[i]; h *= 16777619u; }
    snprintf(out, cap, "vn_u_%08x", h);
}

static void lex_next(lex_t *l) {
    memset(&l->cur, 0, sizeof(l->cur));
    for (;;) {
        while (l->pos < l->len && isspace((unsigned char)l->src[l->pos])) {
            if (l->src[l->pos] == '\n') l->line++;
            l->pos++;
        }
        if (l->pos + 1 < l->len && l->src[l->pos] == '/' && l->src[l->pos + 1] == '/') {
            while (l->pos < l->len && l->src[l->pos] != '\n') l->pos++;
            continue;
        }
        if (l->pos + 1 < l->len && l->src[l->pos] == '/' && l->src[l->pos + 1] == '*') {
            l->pos += 2;
            while (l->pos + 1 < l->len && !(l->src[l->pos] == '*' && l->src[l->pos + 1] == '/')) {
                if (l->src[l->pos] == '\n') l->line++;
                l->pos++;
            }
            if (l->pos + 1 < l->len) l->pos += 2;
            continue;
        }
        break;
    }
    l->cur.line = l->line;
    if (l->pos >= l->len) { l->cur.kind = TK_EOF; return; }
    unsigned char c = (unsigned char)l->src[l->pos];
    if (isdigit(c)) {
        uint64_t v = 0;
        if (c == '0' && l->pos + 1 < l->len && (l->src[l->pos + 1] == 'x' || l->src[l->pos + 1] == 'X')) {
            l->pos += 2;
            while (l->pos < l->len && isxdigit((unsigned char)l->src[l->pos])) {
                char ch = l->src[l->pos++];
                v = (v << 4) | (uint64_t)(isdigit((unsigned char)ch) ? ch - '0' : tolower((unsigned char)ch) - 'a' + 10);
            }
        } else {
            while (l->pos < l->len && isdigit((unsigned char)l->src[l->pos]))
                v = v * 10 + (uint64_t)(l->src[l->pos++] - '0');
        }
        l->cur.kind = TK_INT; l->cur.ival = (int64_t)v; return;
    }
    if (c == '"') {
        l->pos++;
        size_t o = 0;
        while (l->pos < l->len && l->src[l->pos] != '"') {
            char ch = l->src[l->pos++];
            if (ch == '\\' && l->pos < l->len) {
                char e = l->src[l->pos++];
                if (e == 'n') ch = '\n'; else if (e == 't') ch = '\t';
                else if (e == 'r') ch = '\r'; else ch = e;
            }
            if (o + 1 < sizeof(l->cur.text)) l->cur.text[o++] = ch;
        }
        if (l->pos < l->len) l->pos++;
        l->cur.text[o] = '\0'; l->cur.kind = TK_STR; return;
    }
    if (c == '\'') {
        l->pos++;
        char ch = l->pos < l->len ? l->src[l->pos++] : 0;
        if (ch == '\\' && l->pos < l->len) ch = l->src[l->pos++];
        if (l->pos < l->len && l->src[l->pos] == '\'') l->pos++;
        l->cur.kind = TK_INT; l->cur.ival = (unsigned char)ch; return;
    }
    if (is_id_start(c)) {
        char raw[128]; size_t o = 0;
        while (l->pos < l->len && is_id_cont((unsigned char)l->src[l->pos])) {
            if (o + 1 < sizeof(raw)) raw[o++] = l->src[l->pos];
            l->pos++;
        }
        raw[o] = '\0';
        tk_kind_t k = classify_kw(raw);
        l->cur.kind = k;
        if (k == TK_TRUE) { l->cur.kind = TK_INT; l->cur.ival = 1; }
        else if (k == TK_FALSE) { l->cur.kind = TK_INT; l->cur.ival = 0; }
        else if (k == TK_ID) {
            if (!strcmp(raw, "in_so")) snprintf(l->cur.text, sizeof(l->cur.text), "print_int");
            else if (!strcmp(raw, "in_chuoi")) snprintf(l->cur.text, sizeof(l->cur.text), "print_str");
            else sanitize_ident(raw, l->cur.text, sizeof(l->cur.text));
        }
        return;
    }
    char n = (l->pos + 1 < l->len) ? l->src[l->pos + 1] : 0;
    l->pos++;
    if (c=='-'&&n=='>'){l->pos++;l->cur.kind=TK_ARROW;return;}
    if (c=='+'&&n=='='){l->pos++;l->cur.kind=TK_PEQ;return;}
    if (c=='-'&&n=='='){l->pos++;l->cur.kind=TK_MEQ;return;}
    if (c=='='&&n=='='){l->pos++;l->cur.kind=TK_EE;return;}
    if (c=='!'&&n=='='){l->pos++;l->cur.kind=TK_NE;return;}
    if (c=='<'&&n=='='){l->pos++;l->cur.kind=TK_LE;return;}
    if (c=='>'&&n=='='){l->pos++;l->cur.kind=TK_GE;return;}
    if (c=='<'&&n=='<'){l->pos++;l->cur.kind=TK_SHL;return;}
    if (c=='>'&&n=='>'){l->pos++;l->cur.kind=TK_SHR;return;}
    if (c=='&'&&n=='&'){l->pos++;l->cur.kind=TK_LAND;return;}
    if (c=='|'&&n=='|'){l->pos++;l->cur.kind=TK_LOR;return;}
    switch (c) {
    case '(': l->cur.kind=TK_LP; break; case ')': l->cur.kind=TK_RP; break;
    case '{': l->cur.kind=TK_LB; break; case '}': l->cur.kind=TK_RB; break;
    case '[': l->cur.kind=TK_BK_L; break; case ']': l->cur.kind=TK_BK_R; break;
    case ',': l->cur.kind=TK_COM; break; case ';': l->cur.kind=TK_SEMI; break;
    case ':': l->cur.kind=TK_COL; break; case '.': l->cur.kind=TK_DOT; break;
    case '=': l->cur.kind=TK_EQ; break; case '<': l->cur.kind=TK_LT; break;
    case '>': l->cur.kind=TK_GT; break; case '+': l->cur.kind=TK_PLUS; break;
    case '-': l->cur.kind=TK_MINUS; break; case '*': l->cur.kind=TK_STAR; break;
    case '/': l->cur.kind=TK_SLASH; break; case '%': l->cur.kind=TK_MOD; break;
    case '&': l->cur.kind=TK_AND; break; case '|': l->cur.kind=TK_OR; break;
    case '^': l->cur.kind=TK_XOR; break; case '~': l->cur.kind=TK_BNOT; break;
    case '!': l->cur.kind=TK_NOT; break;
    default: lex_err(l, "unexpected character"); l->cur.kind=TK_EOF; break;
    }
}

/* ---- AST ---- */
typedef enum {
    EX_INT, EX_STR, EX_VAR, EX_UNARY, EX_BIN, EX_CALL, EX_FIELD
} ex_kind_t;

typedef struct expr_s expr_t;
struct expr_s {
    ex_kind_t kind;
    tk_kind_t op;
    int64_t   ival;
    char      name[128];
    expr_t   *a;
    expr_t   *b;
    expr_t  **args;
    int       nargs;
};

typedef enum {
    ST_BLOCK, ST_LET, ST_ASSIGN, ST_EXPR, ST_IF, ST_WHILE, ST_FOR,
    ST_RET, ST_BRK, ST_CNT, ST_REQ, ST_TRY
} st_kind_t;

typedef struct stmt_s stmt_t;
struct stmt_s {
    st_kind_t kind;
    tk_kind_t op; /* TK_EQ / TK_PEQ / TK_MEQ */
    char      name[64];
    char      field[64];
    char      type_name[64];
    expr_t   *e;
    stmt_t   *s1; /* then / body / init / try */
    stmt_t   *s2; /* else / step / recover */
    stmt_t   *s3; /* for body */
    stmt_t  **list;
    int       nlist;
};

typedef struct {
    char    name[64];
    char    params[16][64];
    int     nparams;
    int     has_ret_type;
    char    ret_type[64];
    stmt_t *body;
} fn_ast_t;

typedef struct {
    char name[64];
    char fields[16][64];
    int  nfields;
} struct_ast_t;

typedef struct {
    char    name[64];
    int64_t val;
} const_ast_t;

typedef struct {
    const_ast_t  consts[64];  int nconsts;
    struct_ast_t structs[32]; int nstructs;
    fn_ast_t     fns[64];     int nfns;
} prog_ast_t;

static void free_expr(expr_t *e) {
    if (!e) return;
    free_expr(e->a); free_expr(e->b);
    for (int i = 0; i < e->nargs; i++) free_expr(e->args[i]);
    free(e->args); free(e);
}
static void free_stmt(stmt_t *s) {
    if (!s) return;
    free_expr(s->e);
    free_stmt(s->s1); free_stmt(s->s2); free_stmt(s->s3);
    for (int i = 0; i < s->nlist; i++) free_stmt(s->list[i]);
    free(s->list); free(s);
}
static void free_prog(prog_ast_t *p) {
    for (int i = 0; i < p->nfns; i++) free_stmt(p->fns[i].body);
}

static expr_t *mk_ex(ex_kind_t k) { expr_t *e = (expr_t *)calloc(1, sizeof(*e)); if (e) e->kind = k; return e; }
static stmt_t *mk_st(st_kind_t k) { stmt_t *s = (stmt_t *)calloc(1, sizeof(*s)); if (s) s->kind = k; return s; }

static int expect(lex_t *l, tk_kind_t k, const char *msg) {
    if (l->cur.kind != k) { lex_err(l, msg); return 0; }
    lex_next(l); return 1;
}

static expr_t *parse_expr(lex_t *l, int min_prec);

static int bin_prec(tk_kind_t k) {
    switch (k) {
    case TK_LOR: return 1; case TK_LAND: return 2;
    case TK_OR: return 3; case TK_XOR: return 4; case TK_AND: return 5;
    case TK_EE: case TK_NE: return 6;
    case TK_LT: case TK_LE: case TK_GT: case TK_GE: return 7;
    case TK_SHL: case TK_SHR: return 8;
    case TK_PLUS: case TK_MINUS: return 9;
    case TK_STAR: case TK_SLASH: case TK_MOD: return 10;
    default: return 0;
    }
}

static expr_t *parse_primary(lex_t *l) {
    if (l->has_err) return mk_ex(EX_INT);
    if (l->cur.kind == TK_INT) {
        expr_t *e = mk_ex(EX_INT); e->ival = l->cur.ival; lex_next(l); return e;
    }
    if (l->cur.kind == TK_STR) {
        expr_t *e = mk_ex(EX_STR); snprintf(e->name, sizeof(e->name), "%s", l->cur.text); lex_next(l); return e;
    }
    if (l->cur.kind == TK_MINUS || l->cur.kind == TK_NOT || l->cur.kind == TK_BNOT) {
        expr_t *e = mk_ex(EX_UNARY); e->op = l->cur.kind; lex_next(l);
        e->a = parse_primary(l); return e;
    }
    if (l->cur.kind == TK_LP) {
        lex_next(l); expr_t *e = parse_expr(l, 1); expect(l, TK_RP, "expected ')'"); return e;
    }
    if (l->cur.kind == TK_ID) {
        expr_t *e = mk_ex(EX_VAR); snprintf(e->name, sizeof(e->name), "%s", l->cur.text); lex_next(l);
        if (l->cur.kind == TK_LP) {
            e->kind = EX_CALL; lex_next(l);
            while (l->cur.kind != TK_RP && l->cur.kind != TK_EOF && !l->has_err) {
                e->args = (expr_t **)realloc(e->args, (size_t)(e->nargs + 1) * sizeof(expr_t *));
                e->args[e->nargs++] = parse_expr(l, 1);
                if (l->cur.kind == TK_COM) lex_next(l); else break;
            }
            expect(l, TK_RP, "expected ')'");
        }
        while (l->cur.kind == TK_DOT) {
            lex_next(l);
            expr_t *f = mk_ex(EX_FIELD); f->a = e;
            if (l->cur.kind == TK_ID) { snprintf(f->name, sizeof(f->name), "%s", l->cur.text); lex_next(l); }
            e = f;
        }
        return e;
    }
    lex_err(l, "expected expression");
    lex_next(l);
    return mk_ex(EX_INT);
}

static expr_t *parse_expr(lex_t *l, int min_prec) {
    expr_t *lhs = parse_primary(l);
    for (;;) {
        int p = bin_prec(l->cur.kind);
        if (p < min_prec || l->has_err) break;
        tk_kind_t op = l->cur.kind; lex_next(l);
        expr_t *rhs = parse_expr(l, p + 1);
        expr_t *b = mk_ex(EX_BIN); b->op = op; b->a = lhs; b->b = rhs; lhs = b;
    }
    return lhs;
}

static void skip_type(lex_t *l, char *out, size_t cap) {
    if (out && cap) out[0] = '\0';
    if (l->cur.kind == TK_ID) {
        if (out && cap > 1) {
            size_t n = strlen(l->cur.text);
            if (n >= cap) n = cap - 1;
            memcpy(out, l->cur.text, n);
            out[n] = '\0';
        }
        lex_next(l);
    }
}

static stmt_t *parse_stmt(lex_t *l);

static stmt_t *parse_block(lex_t *l) {
    stmt_t *b = mk_st(ST_BLOCK);
    if (!expect(l, TK_LB, "expected '{'")) return b;
    while (l->cur.kind != TK_RB && l->cur.kind != TK_EOF && !l->has_err) {
        b->list = (stmt_t **)realloc(b->list, (size_t)(b->nlist + 1) * sizeof(stmt_t *));
        b->list[b->nlist++] = parse_stmt(l);
    }
    expect(l, TK_RB, "expected '}'");
    return b;
}

static stmt_t *parse_simple_no_semi(lex_t *l) {
    if (l->cur.kind == TK_LET) {
        lex_next(l);
        stmt_t *s = mk_st(ST_LET);
        if (l->cur.kind == TK_ID) { snprintf(s->name, sizeof(s->name), "%.63s", l->cur.text); lex_next(l); }
        else lex_err(l, "expected var name");
        if (l->cur.kind == TK_COL) { lex_next(l); skip_type(l, s->type_name, sizeof(s->type_name)); }
        expect(l, TK_EQ, "expected '='");
        s->e = parse_expr(l, 1);
        return s;
    }
    expr_t *e = parse_expr(l, 1);
    if ((e->kind == EX_VAR || (e->kind == EX_FIELD && e->a && e->a->kind == EX_VAR)) &&
        (l->cur.kind == TK_EQ || l->cur.kind == TK_PEQ || l->cur.kind == TK_MEQ)) {
        stmt_t *s = mk_st(ST_ASSIGN); s->op = l->cur.kind; lex_next(l);
        if (e->kind == EX_VAR) snprintf(s->name, sizeof(s->name), "%.63s", e->name);
        else { snprintf(s->name, sizeof(s->name), "%.63s", e->a->name); snprintf(s->field, sizeof(s->field), "%.63s", e->name); }
        free_expr(e);
        s->e = parse_expr(l, 1);
        return s;
    }
    stmt_t *s = mk_st(ST_EXPR); s->e = e; return s;
}

static stmt_t *parse_stmt(lex_t *l) {
    if (l->cur.kind == TK_LB) return parse_block(l);
    if (l->cur.kind == TK_IF) {
        lex_next(l); stmt_t *s = mk_st(ST_IF);
        int hp = (l->cur.kind == TK_LP); if (hp) lex_next(l);
        s->e = parse_expr(l, 1); if (hp) expect(l, TK_RP, "expected ')'");
        s->s1 = parse_stmt(l);
        if (l->cur.kind == TK_ELSE) { lex_next(l); s->s2 = parse_stmt(l); }
        return s;
    }
    if (l->cur.kind == TK_WHILE) {
        lex_next(l); stmt_t *s = mk_st(ST_WHILE);
        int hp = (l->cur.kind == TK_LP); if (hp) lex_next(l);
        s->e = parse_expr(l, 1); if (hp) expect(l, TK_RP, "expected ')'");
        s->s1 = parse_stmt(l); return s;
    }
    if (l->cur.kind == TK_FOR) {
        lex_next(l); stmt_t *s = mk_st(ST_FOR);
        expect(l, TK_LP, "expected '('");
        if (l->cur.kind != TK_SEMI) s->s1 = parse_simple_no_semi(l);
        expect(l, TK_SEMI, "expected ';'");
        if (l->cur.kind != TK_SEMI) s->e = parse_expr(l, 1);
        expect(l, TK_SEMI, "expected ';'");
        if (l->cur.kind != TK_RP) s->s2 = parse_simple_no_semi(l);
        expect(l, TK_RP, "expected ')'");
        s->s3 = parse_stmt(l); return s;
    }
    if (l->cur.kind == TK_TRY) {
        lex_next(l); stmt_t *s = mk_st(ST_TRY);
        s->s1 = parse_block(l);
        expect(l, TK_REC, "expected 'recover'");
        s->s2 = parse_block(l); return s;
    }
    if (l->cur.kind == TK_RET) {
        lex_next(l); stmt_t *s = mk_st(ST_RET);
        if (l->cur.kind != TK_SEMI) s->e = parse_expr(l, 1);
        expect(l, TK_SEMI, "expected ';'"); return s;
    }
    if (l->cur.kind == TK_BRK) { lex_next(l); expect(l, TK_SEMI, "expected ';'"); return mk_st(ST_BRK); }
    if (l->cur.kind == TK_CNT) { lex_next(l); expect(l, TK_SEMI, "expected ';'"); return mk_st(ST_CNT); }
    if (l->cur.kind == TK_REQ) {
        lex_next(l); stmt_t *s = mk_st(ST_REQ);
        expect(l, TK_LP, "expected '('"); s->e = parse_expr(l, 1);
        expect(l, TK_RP, "expected ')'"); expect(l, TK_SEMI, "expected ';'"); return s;
    }
    stmt_t *s = parse_simple_no_semi(l);
    expect(l, TK_SEMI, "expected ';'");
    return s;
}

static void parse_program(lex_t *l, prog_ast_t *p) {
    memset(p, 0, sizeof(*p));
    lex_next(l);
    while (l->cur.kind != TK_EOF && !l->has_err) {
        if (l->cur.kind == TK_IMPORT) {
            lex_next(l);
            if (l->cur.kind == TK_STR) lex_next(l);
            if (l->cur.kind == TK_SEMI) lex_next(l);
        } else if (l->cur.kind == TK_CONST) {
            lex_next(l);
            if (p->nconsts >= 64) { lex_err(l, "too many consts"); break; }
            const_ast_t *c = &p->consts[p->nconsts++];
            snprintf(c->name, sizeof(c->name), "%.63s", l->cur.text); lex_next(l);
            expect(l, TK_EQ, "expected '='");
            int neg = (l->cur.kind == TK_MINUS); if (neg) lex_next(l);
            c->val = neg ? -l->cur.ival : l->cur.ival; lex_next(l);
            expect(l, TK_SEMI, "expected ';'");
        } else if (l->cur.kind == TK_STRUCT) {
            lex_next(l);
            if (p->nstructs >= 32) { lex_err(l, "too many structs"); break; }
            struct_ast_t *st = &p->structs[p->nstructs++];
            snprintf(st->name, sizeof(st->name), "%.63s", l->cur.text); lex_next(l);
            expect(l, TK_LB, "expected '{'");
            while (l->cur.kind != TK_RB && l->cur.kind != TK_EOF && !l->has_err) {
                if (st->nfields < 16) snprintf(st->fields[st->nfields++], 64, "%.63s", l->cur.text);
                lex_next(l);
                if (l->cur.kind == TK_COL) { lex_next(l); skip_type(l, NULL, 0); }
                if (l->cur.kind == TK_COM || l->cur.kind == TK_SEMI) lex_next(l);
            }
            expect(l, TK_RB, "expected '}'");
        } else if (l->cur.kind == TK_FN) {
            lex_next(l);
            if (p->nfns >= 64) { lex_err(l, "too many functions"); break; }
            fn_ast_t *f = &p->fns[p->nfns++];
            snprintf(f->name, sizeof(f->name), "%.63s", l->cur.text); lex_next(l);
            expect(l, TK_LP, "expected '('");
            while (l->cur.kind != TK_RP && l->cur.kind != TK_EOF && !l->has_err) {
                if (f->nparams < 16) snprintf(f->params[f->nparams++], 64, "%.63s", l->cur.text);
                lex_next(l);
                if (l->cur.kind == TK_COL) { lex_next(l); skip_type(l, NULL, 0); }
                if (l->cur.kind == TK_COM) lex_next(l); else break;
            }
            expect(l, TK_RP, "expected ')'");
            if (l->cur.kind == TK_ARROW) { lex_next(l); f->has_ret_type = 1; skip_type(l, f->ret_type, sizeof(f->ret_type)); }
            f->body = parse_block(l);
        } else {
            lex_err(l, "expected top-level fn/struct/const/import");
            break;
        }
    }
}

static const char *op_str(tk_kind_t op) {
    switch (op) {
    case TK_PLUS: return "+"; case TK_MINUS: return "-"; case TK_STAR: return "*";
    case TK_SLASH: return "/"; case TK_MOD: return "%";
    case TK_AND: return "&"; case TK_OR: return "|"; case TK_XOR: return "^";
    case TK_SHL: return "<<"; case TK_SHR: return ">>";
    case TK_EE: return "=="; case TK_NE: return "!=";
    case TK_LT: return "<"; case TK_LE: return "<="; case TK_GT: return ">"; case TK_GE: return ">=";
    case TK_LAND: return "&&"; case TK_LOR: return "||";
    default: return "?";
    }
}

static void emit_escaped_str(sbuf_t *o, const char *s) {
    sb_putc(o, '"');
    for (; *s; s++) {
        if (*s == '\n') sb_puts(o, "\\n");
        else if (*s == '\t') sb_puts(o, "\\t");
        else if (*s == '\r') sb_puts(o, "\\r");
        else if (*s == '"' || *s == '\\') { sb_putc(o, '\\'); sb_putc(o, *s); }
        else sb_putc(o, *s);
    }
    sb_putc(o, '"');
}

/* ---- C11 Emitter ---- */
static void c_expr(sbuf_t *o, const expr_t *e) {
    if (!e) { sb_puts(o, "0"); return; }
    switch (e->kind) {
    case EX_INT: sb_printf(o, "INT64_C(%lld)", (long long)e->ival); break;
    case EX_STR: emit_escaped_str(o, e->name); break;
    case EX_VAR: sb_puts(o, e->name); break;
    case EX_FIELD: c_expr(o, e->a); sb_putc(o, '.'); sb_puts(o, e->name); break;
    case EX_UNARY:
        if (e->op == TK_MINUS) { sb_puts(o, "(int64_t)(0ULL-(uint64_t)("); c_expr(o, e->a); sb_puts(o, "))"); }
        else if (e->op == TK_NOT) { sb_puts(o, "(!("); c_expr(o, e->a); sb_puts(o, "))"); }
        else { sb_puts(o, "(~("); c_expr(o, e->a); sb_puts(o, "))"); }
        break;
    case EX_BIN:
        if (e->op == TK_SLASH) { sb_puts(o, "vn_div("); c_expr(o, e->a); sb_puts(o, ", "); c_expr(o, e->b); sb_putc(o, ')'); }
        else if (e->op == TK_MOD) { sb_puts(o, "vn_mod("); c_expr(o, e->a); sb_puts(o, ", "); c_expr(o, e->b); sb_putc(o, ')'); }
        else { sb_putc(o, '('); c_expr(o, e->a); sb_printf(o, " %s ", op_str(e->op)); c_expr(o, e->b); sb_putc(o, ')'); }
        break;
    case EX_CALL:
        if (!strcmp(e->name, "print_int") && e->nargs == 1) {
            sb_puts(o, "vn_print_int("); c_expr(o, e->args[0]); sb_putc(o, ')');
        } else if (!strcmp(e->name, "print_str") && e->nargs == 1) {
            sb_puts(o, "vn_print_str("); c_expr(o, e->args[0]); sb_putc(o, ')');
        } else if (!strcmp(e->name, "fault_code")) {
            sb_puts(o, "vn_last_fault");
        } else {
            sb_printf(o, "vn_fn_%s(", e->name);
            for (int i = 0; i < e->nargs; i++) { if (i) sb_puts(o, ", "); c_expr(o, e->args[i]); }
            sb_putc(o, ')');
        }
        break;
    }
}

static int stmt_has_try(const stmt_t *s) {
    if (!s) return 0;
    if (s->kind == ST_TRY) return 1;
    if (stmt_has_try(s->s1) || stmt_has_try(s->s2) || stmt_has_try(s->s3)) return 1;
    for (int i = 0; i < s->nlist; i++) if (stmt_has_try(s->list[i])) return 1;
    return 0;
}

static void c_stmt(sbuf_t *o, const stmt_t *s, int d, int semi, int try_d, int loop_try_d, int vol) {
    if (!s) return;
    switch (s->kind) {
    case ST_BLOCK:
        sb_puts(o, "{\n");
        for (int i = 0; i < s->nlist; i++) { sb_indent(o, d + 1); c_stmt(o, s->list[i], d + 1, 1, try_d, loop_try_d, vol); sb_putc(o, '\n'); }
        sb_indent(o, d); sb_putc(o, '}');
        break;
    case ST_LET:
        sb_printf(o, "%sint64_t %s = ", vol ? "volatile " : "", s->name); c_expr(o, s->e);
        if (semi) sb_printf(o, "; (void)%s;", s->name);
        break;
    case ST_ASSIGN:
        sb_puts(o, s->name);
        if (s->field[0]) sb_printf(o, ".%s", s->field);
        sb_puts(o, s->op == TK_PEQ ? " += " : (s->op == TK_MEQ ? " -= " : " = "));
        c_expr(o, s->e); if (semi) sb_putc(o, ';');
        break;
    case ST_EXPR: c_expr(o, s->e); if (semi) sb_putc(o, ';'); break;
    case ST_IF:
        sb_puts(o, "if ("); c_expr(o, s->e); sb_puts(o, ") ");
        c_stmt(o, s->s1, d, 1, try_d, loop_try_d, vol);
        if (s->s2) { sb_puts(o, " else "); c_stmt(o, s->s2, d, 1, try_d, loop_try_d, vol); }
        break;
    case ST_WHILE:
        sb_puts(o, "while ("); c_expr(o, s->e); sb_puts(o, ") ");
        c_stmt(o, s->s1, d, 1, try_d, try_d, vol);
        break;
    case ST_FOR:
        sb_puts(o, "for (");
        if (s->s1) c_stmt(o, s->s1, d, 0, try_d, loop_try_d, vol);
        sb_puts(o, "; ");
        if (s->e) c_expr(o, s->e);
        sb_puts(o, "; ");
        if (s->s2) c_stmt(o, s->s2, d, 0, try_d, loop_try_d, vol);
        sb_puts(o, ") ");
        c_stmt(o, s->s3, d, 1, try_d, try_d, vol);
        break;
    case ST_RET:
        if (try_d > 0) sb_printf(o, "{ vn_try_sp -= %d; return ", try_d);
        else sb_puts(o, "return ");
        if (s->e) c_expr(o, s->e); else sb_puts(o, "0");
        sb_puts(o, try_d > 0 ? "; }" : ";");
        break;
    case ST_BRK:
        if (try_d > loop_try_d) sb_printf(o, "{ vn_try_sp -= %d; break; }", try_d - loop_try_d);
        else sb_puts(o, "break;");
        break;
    case ST_CNT:
        if (try_d > loop_try_d) sb_printf(o, "{ vn_try_sp -= %d; continue; }", try_d - loop_try_d);
        else sb_puts(o, "continue;");
        break;
    case ST_REQ: sb_puts(o, "if (!("); c_expr(o, s->e); sb_puts(o, ")) vn_raise(42);"); break;
    case ST_TRY:
        sb_puts(o, "if (setjmp(vn_try_stk[vn_try_sp]) == 0) { vn_try_sp++; ");
        c_stmt(o, s->s1, d, 1, try_d + 1, loop_try_d, vol);
        sb_puts(o, " vn_try_sp--; } else ");
        c_stmt(o, s->s2, d, 1, try_d, loop_try_d, vol);
        break;
    }
}

static void emit_c(sbuf_t *o, const prog_ast_t *p, const char *pkg) {
    sb_printf(o, "/* Generated by ViNext v5.0 Universal Emitter (--emit c) from %s */\n", pkg);
    sb_puts(o, "#include <inttypes.h>\n#include <setjmp.h>\n#include <stdint.h>\n#include <stdio.h>\n#include <stdlib.h>\n\n");
    sb_puts(o, "static jmp_buf vn_try_stk[64];\nstatic int vn_try_sp = 0;\nstatic int64_t vn_last_fault = 0;\n");
    sb_puts(o, "static inline void vn_raise(int64_t c) { vn_last_fault = c; if (vn_try_sp > 0) { vn_try_sp--; longjmp(vn_try_stk[vn_try_sp], 1); } exit((int)c); }\n");
    sb_puts(o, "static inline int64_t vn_div(int64_t a, int64_t b) { if (b == 0) vn_raise(1); return a / b; }\n");
    sb_puts(o, "static inline int64_t vn_mod(int64_t a, int64_t b) { if (b == 0) vn_raise(1); return a % b; }\n");
    sb_puts(o, "static inline int64_t vn_print_int(int64_t v) { printf(\"%\" PRId64 \"\\n\", v); return 0; }\n");
    sb_puts(o, "static inline int64_t vn_print_str(const char *s) { fputs(s, stdout); return 0; }\n\n");
    for (int i = 0; i < p->nconsts; i++)
        sb_printf(o, "static const int64_t %s = INT64_C(%lld);\n", p->consts[i].name, (long long)p->consts[i].val);
    for (int i = 0; i < p->nstructs; i++) {
        sb_puts(o, "typedef struct { ");
        for (int j = 0; j < p->structs[i].nfields; j++) sb_printf(o, "int64_t %s; ", p->structs[i].fields[j]);
        sb_printf(o, "} %s;\n", p->structs[i].name);
    }
    int has_main = 0;
    for (int i = 0; i < p->nfns; i++) {
        const fn_ast_t *f = &p->fns[i];
        if (!strcmp(f->name, "main")) has_main = 1;
        sb_printf(o, "int64_t vn_fn_%s(", f->name);
        if (f->nparams == 0) sb_puts(o, "void");
        for (int j = 0; j < f->nparams; j++) sb_printf(o, "%sint64_t %s", j ? ", " : "", f->params[j]);
        sb_puts(o, ");\n");
    }
    sb_putc(o, '\n');
    for (int i = 0; i < p->nfns; i++) {
        const fn_ast_t *f = &p->fns[i];
        sb_printf(o, "int64_t vn_fn_%s(", f->name);
        if (f->nparams == 0) sb_puts(o, "void");
        for (int j = 0; j < f->nparams; j++) sb_printf(o, "%sint64_t %s", j ? ", " : "", f->params[j]);
        sb_puts(o, ") {\n");
        int vol = stmt_has_try(f->body);
        if (f->body) {
            for (int k = 0; k < f->body->nlist; k++) { sb_indent(o, 1); c_stmt(o, f->body->list[k], 1, 1, 0, 0, vol); sb_putc(o, '\n'); }
        }
        sb_puts(o, "    return 0;\n}\n");
    }
    if (has_main) sb_puts(o, "\nint main(void) { return (int)vn_fn_main(); }\n");
}

/* ---- Safe Rust Emitter ---- */
static void rs_expr(sbuf_t *o, const expr_t *e) {
    if (!e) { sb_puts(o, "0i64"); return; }
    switch (e->kind) {
    case EX_INT: sb_printf(o, "%lldi64", (long long)e->ival); break;
    case EX_STR: emit_escaped_str(o, e->name); break;
    case EX_VAR: sb_puts(o, e->name); break;
    case EX_FIELD: rs_expr(o, e->a); sb_putc(o, '.'); sb_puts(o, e->name); break;
    case EX_UNARY:
        if (e->op == TK_MINUS) { sb_putc(o, '('); rs_expr(o, e->a); sb_puts(o, ").wrapping_neg()"); }
        else if (e->op == TK_NOT) { sb_puts(o, "if ("); rs_expr(o, e->a); sb_puts(o, ") == 0 { 1i64 } else { 0i64 }"); }
        else { sb_puts(o, "(!("); rs_expr(o, e->a); sb_puts(o, "))"); }
        break;
    case EX_BIN:
        if (e->op == TK_EE || e->op == TK_NE || e->op == TK_LT || e->op == TK_LE || e->op == TK_GT || e->op == TK_GE) {
            sb_puts(o, "if ("); rs_expr(o, e->a); sb_printf(o, ") %s (", op_str(e->op)); rs_expr(o, e->b); sb_puts(o, ") { 1i64 } else { 0i64 }");
        } else if (e->op == TK_LAND) {
            sb_puts(o, "if ("); rs_expr(o, e->a); sb_puts(o, ") != 0 && ("); rs_expr(o, e->b); sb_puts(o, ") != 0 { 1i64 } else { 0i64 }");
        } else if (e->op == TK_LOR) {
            sb_puts(o, "if ("); rs_expr(o, e->a); sb_puts(o, ") != 0 || ("); rs_expr(o, e->b); sb_puts(o, ") != 0 { 1i64 } else { 0i64 }");
        } else if (e->op == TK_PLUS || e->op == TK_MINUS || e->op == TK_STAR) {
            const char *m = e->op == TK_PLUS ? "wrapping_add" : (e->op == TK_MINUS ? "wrapping_sub" : "wrapping_mul");
            sb_putc(o, '('); rs_expr(o, e->a); sb_printf(o, ").%s(", m); rs_expr(o, e->b); sb_putc(o, ')');
        } else if (e->op == TK_SHL || e->op == TK_SHR) {
            sb_putc(o, '('); rs_expr(o, e->a); sb_printf(o, ").%s((", e->op == TK_SHL ? "wrapping_shl" : "wrapping_shr"); rs_expr(o, e->b); sb_puts(o, ") as u32)");
        } else {
            sb_putc(o, '('); rs_expr(o, e->a); sb_printf(o, " %s ", op_str(e->op)); rs_expr(o, e->b); sb_putc(o, ')');
        }
        break;
    case EX_CALL:
        if (!strcmp(e->name, "print_int") && e->nargs == 1) {
            sb_puts(o, "{ println!(\"{}\", "); rs_expr(o, e->args[0]); sb_puts(o, "); 0i64 }");
        } else if (!strcmp(e->name, "print_str") && e->nargs == 1) {
            sb_puts(o, "{ print!(\"{}\", "); rs_expr(o, e->args[0]); sb_puts(o, "); 0i64 }");
        } else if (!strcmp(e->name, "fault_code")) {
            sb_puts(o, "vn_last_fault");
        } else {
            sb_printf(o, "%s(", e->name);
            for (int i = 0; i < e->nargs; i++) { if (i) sb_puts(o, ", "); rs_expr(o, e->args[i]); }
            sb_putc(o, ')');
        }
        break;
    }
}

static void rs_stmt(sbuf_t *o, const stmt_t *s, int d) {
    if (!s) return;
    switch (s->kind) {
    case ST_BLOCK:
        sb_puts(o, "{\n");
        for (int i = 0; i < s->nlist; i++) { sb_indent(o, d + 1); rs_stmt(o, s->list[i], d + 1); sb_putc(o, '\n'); }
        sb_indent(o, d); sb_putc(o, '}');
        break;
    case ST_LET: sb_printf(o, "let mut %s: i64 = ", s->name); rs_expr(o, s->e); sb_putc(o, ';'); break;
    case ST_ASSIGN: {
        char lhs[132];
        if (s->field[0]) snprintf(lhs, sizeof(lhs), "%.63s.%.63s", s->name, s->field);
        else snprintf(lhs, sizeof(lhs), "%.63s", s->name);
        sb_puts(o, lhs);
        if (s->op == TK_PEQ) { sb_printf(o, " = %s.wrapping_add(", lhs); rs_expr(o, s->e); sb_puts(o, ");"); }
        else if (s->op == TK_MEQ) { sb_printf(o, " = %s.wrapping_sub(", lhs); rs_expr(o, s->e); sb_puts(o, ");"); }
        else { sb_puts(o, " = "); rs_expr(o, s->e); sb_putc(o, ';'); }
        break;
    }
    case ST_EXPR: sb_puts(o, "let _ = "); rs_expr(o, s->e); sb_putc(o, ';'); break;
    case ST_IF:
        sb_puts(o, "if ("); rs_expr(o, s->e); sb_puts(o, ") != 0 ");
        rs_stmt(o, s->s1, d);
        if (s->s2) { sb_puts(o, " else "); rs_stmt(o, s->s2, d); }
        break;
    case ST_WHILE: sb_puts(o, "while ("); rs_expr(o, s->e); sb_puts(o, ") != 0 "); rs_stmt(o, s->s1, d); break;
    case ST_FOR:
        sb_puts(o, "{\n");
        if (s->s1) { sb_indent(o, d + 1); rs_stmt(o, s->s1, d + 1); sb_putc(o, '\n'); }
        if (s->s2) {
            sb_indent(o, d + 1); sb_printf(o, "let mut __vn_f%d = true;\n", d);
            sb_indent(o, d + 1); sb_printf(o, "while { if !__vn_f%d { ", d);
            rs_stmt(o, s->s2, d + 1);
            sb_printf(o, " } __vn_f%d = false; ", d);
            if (s->e) { sb_putc(o, '('); rs_expr(o, s->e); sb_puts(o, ") != 0"); } else sb_puts(o, "true");
            sb_puts(o, " } {\n");
        } else {
            sb_indent(o, d + 1); sb_puts(o, "while ");
            if (s->e) { sb_putc(o, '('); rs_expr(o, s->e); sb_puts(o, ") != 0"); } else sb_puts(o, "true");
            sb_puts(o, " {\n");
        }
        sb_indent(o, d + 2); rs_stmt(o, s->s3, d + 2); sb_putc(o, '\n');
        sb_indent(o, d + 1); sb_puts(o, "}\n"); sb_indent(o, d); sb_putc(o, '}');
        break;
    case ST_RET: sb_puts(o, "return "); if (s->e) rs_expr(o, s->e); else sb_puts(o, "0i64"); sb_putc(o, ';'); break;
    case ST_BRK: sb_puts(o, "break;"); break;
    case ST_CNT: sb_puts(o, "continue;"); break;
    case ST_REQ: sb_puts(o, "if ("); rs_expr(o, s->e); sb_puts(o, ") == 0 { std::panic::panic_any(42i64); }"); break;
    case ST_TRY:
        sb_puts(o, "if let Err(e) = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| ");
        rs_stmt(o, s->s1, d);
        sb_puts(o, ")) { let vn_last_fault = *e.downcast_ref::<i64>().unwrap_or(&1); ");
        rs_stmt(o, s->s2, d); sb_puts(o, " }");
        break;
    }
}

static void emit_rust(sbuf_t *o, const prog_ast_t *p, const char *pkg) {
    sb_printf(o, "// Generated by ViNext v5.0 Universal Emitter (--emit rust) from %s\n", pkg);
    sb_puts(o, "#![forbid(unsafe_code)]\n#![allow(unused, non_snake_case, non_upper_case_globals)]\n\n");
    for (int i = 0; i < p->nconsts; i++)
        sb_printf(o, "pub const %s: i64 = %lldi64;\n", p->consts[i].name, (long long)p->consts[i].val);
    for (int i = 0; i < p->nstructs; i++) {
        sb_printf(o, "#[derive(Debug, Clone, Copy, Default)]\npub struct %s {\n", p->structs[i].name);
        for (int j = 0; j < p->structs[i].nfields; j++) sb_printf(o, "    pub %s: i64,\n", p->structs[i].fields[j]);
        sb_puts(o, "}\n");
    }
    int has_main = 0;
    for (int i = 0; i < p->nfns; i++) {
        const fn_ast_t *f = &p->fns[i];
        int is_m = !strcmp(f->name, "main"); if (is_m) has_main = 1;
        sb_printf(o, "pub fn %s(", is_m ? "vn_main" : f->name);
        for (int j = 0; j < f->nparams; j++) sb_printf(o, "%smut %s: i64", j ? ", " : "", f->params[j]);
        sb_puts(o, ") -> i64 {\n    let vn_last_fault: i64 = 0;\n");
        if (f->body) for (int k = 0; k < f->body->nlist; k++) { sb_indent(o, 1); rs_stmt(o, f->body->list[k], 1); sb_putc(o, '\n'); }
        sb_puts(o, "    0i64\n}\n");
    }
    if (has_main) sb_puts(o, "\nfn main() { let rc = vn_main(); if rc != 0 { std::process::exit(rc as i32); } }\n");
}

/* ---- Strict TypeScript Emitter (BigInt 64-bit two's-complement parity) ---- */
static void ts_expr(sbuf_t *o, const expr_t *e) {
    if (!e) { sb_puts(o, "0n"); return; }
    switch (e->kind) {
    case EX_INT: sb_printf(o, "%lldn", (long long)e->ival); break;
    case EX_STR: emit_escaped_str(o, e->name); break;
    case EX_VAR: sb_puts(o, e->name); break;
    case EX_FIELD: ts_expr(o, e->a); sb_putc(o, '.'); sb_puts(o, e->name); break;
    case EX_UNARY:
        if (e->op == TK_MINUS) { sb_puts(o, "i64(-("); ts_expr(o, e->a); sb_puts(o, "))"); }
        else if (e->op == TK_NOT) { sb_puts(o, "(("); ts_expr(o, e->a); sb_puts(o, ") === 0n ? 1n : 0n)"); }
        else { sb_puts(o, "i64(~("); ts_expr(o, e->a); sb_puts(o, "))"); }
        break;
    case EX_BIN:
        if (e->op == TK_EE || e->op == TK_NE || e->op == TK_LT || e->op == TK_LE || e->op == TK_GT || e->op == TK_GE) {
            const char *op = e->op == TK_EE ? "===" : (e->op == TK_NE ? "!==" : op_str(e->op));
            sb_puts(o, "(("); ts_expr(o, e->a); sb_printf(o, ") %s (", op); ts_expr(o, e->b); sb_puts(o, ") ? 1n : 0n)");
        } else if (e->op == TK_LAND) {
            sb_puts(o, "((("); ts_expr(o, e->a); sb_puts(o, ") !== 0n && ("); ts_expr(o, e->b); sb_puts(o, ") !== 0n) ? 1n : 0n)");
        } else if (e->op == TK_LOR) {
            sb_puts(o, "((("); ts_expr(o, e->a); sb_puts(o, ") !== 0n || ("); ts_expr(o, e->b); sb_puts(o, ") !== 0n) ? 1n : 0n)");
        } else if (e->op == TK_SLASH) { sb_puts(o, "vnDiv("); ts_expr(o, e->a); sb_puts(o, ", "); ts_expr(o, e->b); sb_putc(o, ')'); }
        else if (e->op == TK_MOD) { sb_puts(o, "vnMod("); ts_expr(o, e->a); sb_puts(o, ", "); ts_expr(o, e->b); sb_putc(o, ')'); }
        else {
            sb_puts(o, "i64(("); ts_expr(o, e->a); sb_printf(o, ") %s (", op_str(e->op)); ts_expr(o, e->b); sb_puts(o, "))");
        }
        break;
    case EX_CALL:
        if (!strcmp(e->name, "print_int") && e->nargs == 1) {
            sb_puts(o, "vnPrintInt("); ts_expr(o, e->args[0]); sb_putc(o, ')');
        } else if (!strcmp(e->name, "print_str") && e->nargs == 1) {
            sb_puts(o, "vnPrintStr("); ts_expr(o, e->args[0]); sb_putc(o, ')');
        } else if (!strcmp(e->name, "fault_code")) {
            sb_puts(o, "vnLastFault");
        } else {
            sb_printf(o, "%s(", e->name);
            for (int i = 0; i < e->nargs; i++) { if (i) sb_puts(o, ", "); ts_expr(o, e->args[i]); }
            sb_putc(o, ')');
        }
        break;
    }
}

static void ts_stmt(sbuf_t *o, const stmt_t *s, int d, int semi) {
    if (!s) return;
    switch (s->kind) {
    case ST_BLOCK:
        sb_puts(o, "{\n");
        for (int i = 0; i < s->nlist; i++) { sb_indent(o, d + 1); ts_stmt(o, s->list[i], d + 1, 1); sb_putc(o, '\n'); }
        sb_indent(o, d); sb_putc(o, '}');
        break;
    case ST_LET: sb_printf(o, "let %s: bigint = ", s->name); ts_expr(o, s->e); if (semi) sb_putc(o, ';'); break;
    case ST_ASSIGN: {
        char lhs[132];
        if (s->field[0]) snprintf(lhs, sizeof(lhs), "%.63s.%.63s", s->name, s->field);
        else snprintf(lhs, sizeof(lhs), "%.63s", s->name);
        sb_puts(o, lhs);
        if (s->op == TK_PEQ) { sb_printf(o, " = i64(%s + (", lhs); ts_expr(o, s->e); sb_puts(o, "))"); }
        else if (s->op == TK_MEQ) { sb_printf(o, " = i64(%s - (", lhs); ts_expr(o, s->e); sb_puts(o, "))"); }
        else { sb_puts(o, " = "); ts_expr(o, s->e); }
        if (semi) sb_putc(o, ';');
        break;
    }
    case ST_EXPR: ts_expr(o, s->e); if (semi) sb_putc(o, ';'); break;
    case ST_IF:
        sb_puts(o, "if (("); ts_expr(o, s->e); sb_puts(o, ") !== 0n) ");
        ts_stmt(o, s->s1, d, 1);
        if (s->s2) { sb_puts(o, " else "); ts_stmt(o, s->s2, d, 1); }
        break;
    case ST_WHILE: sb_puts(o, "while (("); ts_expr(o, s->e); sb_puts(o, ") !== 0n) "); ts_stmt(o, s->s1, d, 1); break;
    case ST_FOR:
        sb_puts(o, "for ("); if (s->s1) ts_stmt(o, s->s1, d, 0); sb_puts(o, "; ");
        if (s->e) { sb_putc(o, '('); ts_expr(o, s->e); sb_puts(o, ") !== 0n"); }
        sb_puts(o, "; "); if (s->s2) ts_stmt(o, s->s2, d, 0); sb_puts(o, ") ");
        ts_stmt(o, s->s3, d, 1);
        break;
    case ST_RET: sb_puts(o, "return "); if (s->e) ts_expr(o, s->e); else sb_puts(o, "0n"); sb_putc(o, ';'); break;
    case ST_BRK: sb_puts(o, "break;"); break;
    case ST_CNT: sb_puts(o, "continue;"); break;
    case ST_REQ: sb_puts(o, "if (("); ts_expr(o, s->e); sb_puts(o, ") === 0n) throw 42n;"); break;
    case ST_TRY:
        sb_puts(o, "try "); ts_stmt(o, s->s1, d, 1);
        sb_puts(o, " catch (_e) { vnLastFault = typeof _e === 'bigint' ? _e : 1n; ");
        ts_stmt(o, s->s2, d, 1); sb_puts(o, " }");
        break;
    }
}

static void emit_ts(sbuf_t *o, const prog_ast_t *p, const char *pkg) {
    sb_printf(o, "// Generated by ViNext v5.0 Universal Emitter (--emit ts) from %s\n", pkg);
    sb_puts(o, "const i64 = (v: bigint): bigint => BigInt.asIntN(64, v);\n");
    sb_puts(o, "let vnLastFault: bigint = 0n;\n");
    sb_puts(o, "const vnDiv = (a: bigint, b: bigint): bigint => { if (b === 0n) throw 1n; return i64(a / b); };\n");
    sb_puts(o, "const vnMod = (a: bigint, b: bigint): bigint => { if (b === 0n) throw 1n; return i64(a % b); };\n");
    sb_puts(o, "const vnPrintInt = (v: bigint): bigint => { console.log(v.toString()); return 0n; };\n");
    sb_puts(o, "const vnPrintStr = (s: string): bigint => { if (typeof process !== 'undefined') process.stdout.write(s); return 0n; };\n\n");
    for (int i = 0; i < p->nconsts; i++)
        sb_printf(o, "export const %s: bigint = %lldn;\n", p->consts[i].name, (long long)p->consts[i].val);
    for (int i = 0; i < p->nstructs; i++) {
        sb_printf(o, "export interface %s { ", p->structs[i].name);
        for (int j = 0; j < p->structs[i].nfields; j++) sb_printf(o, "%s: bigint; ", p->structs[i].fields[j]);
        sb_puts(o, "}\n");
    }
    int has_main = 0;
    for (int i = 0; i < p->nfns; i++) {
        const fn_ast_t *f = &p->fns[i];
        if (!strcmp(f->name, "main")) has_main = 1;
        sb_printf(o, "export function %s(", f->name);
        for (int j = 0; j < f->nparams; j++) sb_printf(o, "%s%s: bigint", j ? ", " : "", f->params[j]);
        sb_puts(o, "): bigint {\n");
        if (f->body) for (int k = 0; k < f->body->nlist; k++) { sb_indent(o, 1); ts_stmt(o, f->body->list[k], 1, 1); sb_putc(o, '\n'); }
        sb_puts(o, "    return 0n;\n}\n");
    }
    if (has_main) sb_puts(o, "\nmain();\n");
}

/* ---- WASI 0.3 WIT + Executable WebAssembly 1.0 Core Module + Component Envelope ---- */
typedef struct {
    const prog_ast_t *prog;
    char locals[64][64];
    int  nlocals;
    int  nparams;
    int  brk_depth[16];
    int  cnt_depth[16];
    int  ldepth;
    int  blk_depth;
    int  ok;
} wctx_t;

static int w_find_local(wctx_t *w, const char *name) {
    for (int i = 0; i < w->nlocals; i++) if (!strcmp(w->locals[i], name)) return i;
    return -1;
}
static void w_collect_locals(wctx_t *w, const stmt_t *s) {
    if (!s) return;
    if (s->kind == ST_LET && w_find_local(w, s->name) < 0 && w->nlocals < 64)
        snprintf(w->locals[w->nlocals++], 64, "%.63s", s->name);
    w_collect_locals(w, s->s1); w_collect_locals(w, s->s2); w_collect_locals(w, s->s3);
    for (int i = 0; i < s->nlist; i++) w_collect_locals(w, s->list[i]);
}
static int w_find_fn(const prog_ast_t *p, const char *name) {
    for (int i = 0; i < p->nfns; i++) if (!strcmp(p->fns[i].name, name)) return i;
    return -1;
}
static int w_find_const(const prog_ast_t *p, const char *name, int64_t *val) {
    for (int i = 0; i < p->nconsts; i++) if (!strcmp(p->consts[i].name, name)) { *val = p->consts[i].val; return 1; }
    return 0;
}

static void w_expr(wctx_t *w, bbuf_t *c, const expr_t *e) {
    if (!e || !w->ok) { bb_b(c, 0x42); bb_sleb64(c, 0); return; }
    switch (e->kind) {
    case EX_INT: bb_b(c, 0x42); bb_sleb64(c, e->ival); break;
    case EX_VAR: {
        int li = w_find_local(w, e->name);
        int64_t cv = 0;
        if (li >= 0) { bb_b(c, 0x20); bb_uleb(c, (uint32_t)li); }
        else if (w_find_const(w->prog, e->name, &cv)) { bb_b(c, 0x42); bb_sleb64(c, cv); }
        else { w->ok = 0; bb_b(c, 0x42); bb_sleb64(c, 0); }
        break;
    }
    case EX_UNARY:
        if (e->op == TK_MINUS) { bb_b(c, 0x42); bb_sleb64(c, 0); w_expr(w, c, e->a); bb_b(c, 0x7d); }
        else if (e->op == TK_NOT) { w_expr(w, c, e->a); bb_b(c, 0x50); bb_b(c, 0xad); } /* i64.eqz; extend_i32_u */
        else { w_expr(w, c, e->a); bb_b(c, 0x42); bb_sleb64(c, -1); bb_b(c, 0x85); }
        break;
    case EX_BIN:
        w_expr(w, c, e->a); w_expr(w, c, e->b);
        switch (e->op) {
        case TK_PLUS: bb_b(c, 0x7c); break; case TK_MINUS: bb_b(c, 0x7d); break;
        case TK_STAR: bb_b(c, 0x7e); break; case TK_SLASH: bb_b(c, 0x7f); break;
        case TK_MOD:  bb_b(c, 0x81); break; case TK_AND:   bb_b(c, 0x83); break;
        case TK_OR:   bb_b(c, 0x84); break; case TK_XOR:   bb_b(c, 0x85); break;
        case TK_SHL:  bb_b(c, 0x86); break; case TK_SHR:   bb_b(c, 0x87); break;
        case TK_EE:   bb_b(c, 0x51); bb_b(c, 0xad); break;
        case TK_NE:   bb_b(c, 0x52); bb_b(c, 0xad); break;
        case TK_LT:   bb_b(c, 0x53); bb_b(c, 0xad); break;
        case TK_GT:   bb_b(c, 0x55); bb_b(c, 0xad); break;
        case TK_LE:   bb_b(c, 0x57); bb_b(c, 0xad); break;
        case TK_GE:   bb_b(c, 0x59); bb_b(c, 0xad); break;
        default: w->ok = 0; break;
        }
        break;
    case EX_CALL: {
        int fi = w_find_fn(w->prog, e->name);
        if (fi >= 0) {
            for (int i = 0; i < e->nargs; i++) w_expr(w, c, e->args[i]);
            bb_b(c, 0x10); bb_uleb(c, (uint32_t)fi);
        } else {
            w->ok = 0; bb_b(c, 0x42); bb_sleb64(c, 0);
        }
        break;
    }
    default: w->ok = 0; bb_b(c, 0x42); bb_sleb64(c, 0); break;
    }
}

static void w_stmt(wctx_t *w, bbuf_t *c, const stmt_t *s) {
    if (!s || !w->ok) return;
    switch (s->kind) {
    case ST_BLOCK:
        for (int i = 0; i < s->nlist; i++) w_stmt(w, c, s->list[i]);
        break;
    case ST_LET: {
        int li = w_find_local(w, s->name);
        w_expr(w, c, s->e);
        if (li >= 0) { bb_b(c, 0x21); bb_uleb(c, (uint32_t)li); } else bb_b(c, 0x1a);
        break;
    }
    case ST_ASSIGN: {
        int li = w_find_local(w, s->name);
        if (li < 0 || s->field[0]) { w->ok = 0; return; }
        if (s->op == TK_PEQ || s->op == TK_MEQ) {
            bb_b(c, 0x20); bb_uleb(c, (uint32_t)li);
            w_expr(w, c, s->e);
            bb_b(c, s->op == TK_PEQ ? 0x7c : 0x7d);
        } else {
            w_expr(w, c, s->e);
        }
        bb_b(c, 0x21); bb_uleb(c, (uint32_t)li);
        break;
    }
    case ST_EXPR: w_expr(w, c, s->e); bb_b(c, 0x1a); break;
    case ST_IF:
        w_expr(w, c, s->e); bb_b(c, 0x42); bb_sleb64(c, 0); bb_b(c, 0x52); /* != 0 */
        bb_b(c, 0x04); bb_b(c, 0x40); w->blk_depth++;
        w_stmt(w, c, s->s1);
        if (s->s2) { bb_b(c, 0x05); w_stmt(w, c, s->s2); }
        bb_b(c, 0x0b); w->blk_depth--;
        break;
    case ST_WHILE:
        bb_b(c, 0x02); bb_b(c, 0x40); /* block $brk */
        bb_b(c, 0x03); bb_b(c, 0x40); /* loop $cnt */
        w->blk_depth += 2;
        if (w->ldepth < 16) {
            w->brk_depth[w->ldepth] = w->blk_depth - 2;
            w->cnt_depth[w->ldepth] = w->blk_depth - 1;
            w->ldepth++;
        }
        w_expr(w, c, s->e); bb_b(c, 0x50); /* i64.eqz */
        bb_b(c, 0x0d); bb_uleb(c, 1); /* br_if $brk */
        w_stmt(w, c, s->s1);
        bb_b(c, 0x0c); bb_uleb(c, 0); /* br $cnt */
        bb_b(c, 0x0b); bb_b(c, 0x0b);
        w->ldepth--; w->blk_depth -= 2;
        break;
    case ST_FOR:
        if (s->s1) w_stmt(w, c, s->s1);
        bb_b(c, 0x02); bb_b(c, 0x40); /* block $brk */
        bb_b(c, 0x03); bb_b(c, 0x40); /* loop $hdr */
        if (s->e) { w_expr(w, c, s->e); bb_b(c, 0x50); bb_b(c, 0x0d); bb_uleb(c, 1); }
        bb_b(c, 0x02); bb_b(c, 0x40); /* block $step (continue target) */
        w->blk_depth += 3;
        if (w->ldepth < 16) {
            w->brk_depth[w->ldepth] = w->blk_depth - 3;
            w->cnt_depth[w->ldepth] = w->blk_depth - 1;
            w->ldepth++;
        }
        w_stmt(w, c, s->s3);
        bb_b(c, 0x0b); /* end $step */
        w->ldepth--; w->blk_depth -= 1;
        if (s->s2) w_stmt(w, c, s->s2);
        bb_b(c, 0x0c); bb_uleb(c, 0); /* br $hdr */
        bb_b(c, 0x0b); bb_b(c, 0x0b); /* end $hdr, end $brk */
        w->blk_depth -= 2;
        break;
    case ST_RET:
        if (s->e) w_expr(w, c, s->e); else { bb_b(c, 0x42); bb_sleb64(c, 0); }
        bb_b(c, 0x0f); break;
    case ST_BRK:
        if (w->ldepth > 0) { bb_b(c, 0x0c); bb_uleb(c, (uint32_t)(w->blk_depth - 1 - w->brk_depth[w->ldepth - 1])); }
        break;
    case ST_CNT:
        if (w->ldepth > 0) { bb_b(c, 0x0c); bb_uleb(c, (uint32_t)(w->blk_depth - 1 - w->cnt_depth[w->ldepth - 1])); }
        break;
    case ST_REQ:
        w_expr(w, c, s->e); bb_b(c, 0x50);
        bb_b(c, 0x04); bb_b(c, 0x40); bb_b(c, 0x00); bb_b(c, 0x0b); /* unreachable trap */
        break;
    default: w->ok = 0; break;
    }
}

static void kebab_name(const char *s, char *out, size_t cap) {
    size_t o = 0;
    for (; *s && o + 1 < cap; s++) {
        char c = *s;
        if (c == '_') c = '-';
        else if (isupper((unsigned char)c)) c = (char)tolower((unsigned char)c);
        else if (!isalnum((unsigned char)c) && c != '-') continue;
        if (o == 0 && !isalpha((unsigned char)c)) continue;
        out[o++] = c;
    }
    if (o == 0 && cap >= 2) { out[0] = 'x'; o = 1; }
    out[o] = '\0';
}

static void emit_wasi(sbuf_t *wit, const prog_ast_t *p, const char *pkg,
                      const char *wasm_path, const char *comp_path, vn_emit_result_t *res) {
    char kpkg[64]; kebab_name(pkg, kpkg, sizeof(kpkg));
    sb_printf(wit, "// Generated by ViNext v5.0 Universal Emitter (--emit wasi, WASI 0.3 / Component Model)\n");
    sb_printf(wit, "package vinext:%s@0.5.0;\n\ninterface api {\n", kpkg);
    for (int i = 0; i < p->nfns; i++) {
        const fn_ast_t *f = &p->fns[i];
        char kf[64]; kebab_name(f->name, kf, sizeof(kf));
        sb_printf(wit, "    %s: func(", kf);
        for (int j = 0; j < f->nparams; j++) {
            char kp[64]; kebab_name(f->params[j], kp, sizeof(kp));
            sb_printf(wit, "%s%s: s64", j ? ", " : "", kp);
        }
        sb_puts(wit, ") -> s64;\n");
    }
    sb_printf(wit, "}\n\nworld %s-world {\n    export api;\n}\n", kpkg);

    /* Emit real WebAssembly 1.0 core module for all pure-i64 functions */
    bbuf_t types, funcs, exps, codes, mod;
    bb_init(&types); bb_init(&funcs); bb_init(&exps); bb_init(&codes); bb_init(&mod);
    /* Compile each function; keep only valid pure-i64 ones */
    bbuf_t bodies[64]; int valid[64] = {0}; int nvalid = 0;
    for (int i = 0; i < p->nfns; i++) {
        bb_init(&bodies[i]);
        const fn_ast_t *f = &p->fns[i];
        wctx_t w; memset(&w, 0, sizeof(w));
        w.prog = p; w.ok = 1; w.nparams = f->nparams;
        for (int j = 0; j < f->nparams; j++) snprintf(w.locals[w.nlocals++], 64, "%.63s", f->params[j]);
        w_collect_locals(&w, f->body);
        bbuf_t bc; bb_init(&bc);
        w_stmt(&w, &bc, f->body);
        bb_b(&bc, 0x42); bb_sleb64(&bc, 0); bb_b(&bc, 0x0b);
        if (w.ok) {
            int extra = w.nlocals - w.nparams;
            if (extra > 0) { bb_b(&bodies[i], 1); bb_uleb(&bodies[i], (uint32_t)extra); bb_b(&bodies[i], 0x7e); }
            else bb_b(&bodies[i], 0);
            bb_bytes(&bodies[i], bc.d, bc.len);
            valid[i] = 1; nvalid++;
        }
        bb_free(&bc);
    }
    /* To preserve exact call indices across recursive/cross calls, emit a 0-returning stub for
     * skipped host-I/O functions (e.g. main calling print_int) only if at least one function compiled. */
    if (nvalid > 0 && p->nfns > 0) {
        int nf = p->nfns;
        bb_uleb(&types, (uint32_t)nf);
        bb_uleb(&funcs, (uint32_t)nf);
        bb_uleb(&exps, (uint32_t)nvalid);
        bb_uleb(&codes, (uint32_t)nf);
        for (int i = 0; i < nf; i++) {
            const fn_ast_t *f = &p->fns[i];
            bb_b(&types, 0x60); bb_uleb(&types, (uint32_t)f->nparams);
            for (int j = 0; j < f->nparams; j++) bb_b(&types, 0x7e);
            bb_b(&types, 1); bb_b(&types, 0x7e);
            bb_uleb(&funcs, (uint32_t)i);
            if (valid[i]) {
                size_t nl = strlen(f->name);
                bb_uleb(&exps, (uint32_t)nl); bb_bytes(&exps, (const uint8_t *)f->name, nl);
                bb_b(&exps, 0x00); bb_uleb(&exps, (uint32_t)i);
                bb_uleb(&codes, (uint32_t)bodies[i].len);
                bb_bytes(&codes, bodies[i].d, bodies[i].len);
            } else {
                uint8_t trap[] = { 0, 0x42, 0x00, 0x0b };
                bb_uleb(&codes, sizeof(trap)); bb_bytes(&codes, trap, sizeof(trap));
            }
        }
        static const uint8_t hdr[8] = { 0x00,'a','s','m', 0x01,0x00,0x00,0x00 };
        bb_bytes(&mod, hdr, 8);
        bb_sec(&mod, 1, &types); bb_sec(&mod, 3, &funcs);
        bb_sec(&mod, 7, &exps);  bb_sec(&mod, 10, &codes);
        res->wasm_fn_count = nvalid;
        res->wasm_bytes = mod.len;
        if (wasm_path) {
            FILE *wf = fopen(wasm_path, "wb");
            if (wf) {
                if (fwrite(mod.d, 1, mod.len, wf) != mod.len) res->wasm_bytes = 0;
                fclose(wf);
            }
        }
        /* Wrap in WebAssembly Component Model binary envelope (magic + version 0x0d 0x00, layer 0x01 0x00)
         * containing section id=1 (core:module) + custom section "vinext.wit" */
        bbuf_t comp; bb_init(&comp);
        static const uint8_t chdr[8] = { 0x00,'a','s','m', 0x0d,0x00,0x01,0x00 };
        bb_bytes(&comp, chdr, 8);
        bb_b(&comp, 0x01); bb_uleb(&comp, (uint32_t)mod.len); bb_bytes(&comp, mod.d, mod.len);
        bbuf_t csec; bb_init(&csec);
        const char *sname = "vinext.wit";
        bb_uleb(&csec, (uint32_t)strlen(sname)); bb_bytes(&csec, (const uint8_t *)sname, strlen(sname));
        bb_bytes(&csec, (const uint8_t *)wit->data, wit->len);
        bb_sec(&comp, 0x00, &csec);
        res->component_bytes = comp.len;
        if (comp_path) {
            FILE *cf = fopen(comp_path, "wb");
            if (cf) {
                if (fwrite(comp.d, 1, comp.len, cf) != comp.len) res->component_bytes = 0;
                fclose(cf);
            }
        }
        bb_free(&csec); bb_free(&comp);
    }
    for (int i = 0; i < p->nfns; i++) bb_free(&bodies[i]);
    bb_free(&types); bb_free(&funcs); bb_free(&exps); bb_free(&codes); bb_free(&mod);
}

char *vn_transpile_source(const char *src, const char *pkg_name,
                          vn_emit_target_t target,
                          const char *wasm_out_path,
                          const char *comp_out_path,
                          vn_emit_result_t *res) {
    vn_emit_result_t local;
    memset(&local, 0, sizeof(local));
    if (!src) { snprintf(local.error, sizeof(local.error), "null source"); if (res) *res = local; return NULL; }
    if (!pkg_name || !pkg_name[0]) pkg_name = "module";

    lex_t l; memset(&l, 0, sizeof(l));
    l.src = src; l.len = strlen(src); l.line = 1;
    prog_ast_t prog;
    parse_program(&l, &prog);
    if (l.has_err) {
        snprintf(local.error, sizeof(local.error), "%s", l.err);
        free_prog(&prog);
        if (res) *res = local;
        return NULL;
    }
    local.ok = 1;
    local.fn_count = prog.nfns;
    local.struct_count = prog.nstructs;
    local.const_count = prog.nconsts;

    sbuf_t out; sb_init(&out);
    if (target == VN_EMIT_C) emit_c(&out, &prog, pkg_name);
    else if (target == VN_EMIT_RUST) emit_rust(&out, &prog, pkg_name);
    else if (target == VN_EMIT_TS) emit_ts(&out, &prog, pkg_name);
    else emit_wasi(&out, &prog, pkg_name, wasm_out_path, comp_out_path, &local);

    free_prog(&prog);
    if (res) *res = local;
    return out.data;
}
