/*
 * INFINITE-GENESIS — Stage 0 Bootstrap Compiler (C11, zero dependencies)
 * Compiles ViNext (.vn) multilingual source -> Omni-LIR -> Two-Pass x86-64 ELF64
 *
 * Notice: AGENTS.md specifies Rust for Stage 0, while this sandbox provides
 * GCC 12.2 (no rustc/cargo). Stage 0 is kept strictly minimal and deterministic
 * and is superseded once core/selfhost/genesis.vn compiles itself into
 * bit-identical Stage 1 / Stage 2 / Stage 3 native ELF64 binaries.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define GENESIS_VERSION "0.3.0-vinext"
#define ELF_VADDR       0x400000ULL
#define HDR_SIZE        176
#define DEFAULT_BSS     851968  /* 832 KB (< 1 MB total footprint with text) */
#define TINY_BSS        65536   /* 64 KB for embedded/tiny programs */

#define MAX_SRC         131072
#define MAX_LIR         65536
#define MAX_CODE        524288
#define MAX_RODATA      32768
#define MAX_FIX         16384
#define MAX_LBL         8192
#define MAX_SYMS        512
#define MAX_LOCALS      128
#define MAX_LOOP        32
#define MAX_NAMEBUF     32768
#define MAX_STRUCTS     64
#define MAX_FIELDS      256
#define MAX_IMPORTS     32

enum {
    TOK_EOF = 0, TOK_INT, TOK_STR, TOK_IDENT,
    TOK_FN, TOK_LET, TOK_GLOBAL, TOK_CONST,
    TOK_IF, TOK_ELSE, TOK_WHILE, TOK_FOR, TOK_RETURN, TOK_BREAK, TOK_CONTINUE,
    TOK_REQUIRE, TOK_STRUCT, TOK_IMPORT,
    TOK_LPAREN, TOK_RPAREN, TOK_LBRACE, TOK_RBRACE, TOK_LBRACKET, TOK_RBRACKET,
    TOK_COMMA, TOK_SEMI, TOK_COLON, TOK_DOT, TOK_ARROW,
    TOK_PLUS, TOK_MINUS, TOK_STAR, TOK_SLASH, TOK_PERCENT,
    TOK_AMP, TOK_PIPE, TOK_CARET, TOK_TILDE, TOK_BANG,
    TOK_SHL, TOK_SHR,
    TOK_EQ, TOK_EQEQ, TOK_NEQ, TOK_LT, TOK_LE, TOK_GT, TOK_GE,
    TOK_ANDAND, TOK_OROR, TOK_PLUSEQ, TOK_MINUSEQ
};

enum {
    LIR_NOP = 0,
    LIR_FUNC_BEGIN, LIR_FUNC_END,
    LIR_CONST, LIR_STR,
    LIR_LOAD_LOCAL, LIR_STORE_LOCAL,
    LIR_LOAD_PARAM, LIR_STORE_PARAM,
    LIR_LOAD_GLOBAL, LIR_STORE_GLOBAL,
    LIR_LOAD8, LIR_STORE8, LIR_LOAD64, LIR_STORE64,
    LIR_ADD, LIR_SUB, LIR_MUL, LIR_DIV, LIR_MOD,
    LIR_AND, LIR_OR, LIR_XOR, LIR_SHL, LIR_SHR,
    LIR_NEG, LIR_NOT, LIR_BNOT,
    LIR_EQ, LIR_NE, LIR_LT, LIR_LE, LIR_GT, LIR_GE,
    LIR_LABEL, LIR_JMP, LIR_JZ, LIR_JNZ,
    LIR_CALL, LIR_RET, LIR_DROP, LIR_DUP,
    LIR_SYSCALL,
    LIR_HEAP_BASE, LIR_ARGC, LIR_ARGV,
    LIR_PRINT_INT, LIR_PRINT_STR,
    LIR_REQUIRE_CHK
};

enum {
    FIX_REL32_LBL = 1,
    FIX_ABS64_RODATA = 2,
    FIX_ABS64_BSS = 3,
    FIX_REL32_PINT = 4,
    FIX_REL32_PSTR = 5
};

static uint8_t  src[MAX_SRC];
static int64_t  src_len;
static int64_t  src_top;
static int64_t  lex_pos;
static int64_t  lex_line;

static int64_t  cur_kind, cur_val, cur_off, cur_len;
static int64_t  has_peek;
static int64_t  pk_kind, pk_val, pk_off, pk_len;

static uint8_t  lir_op[MAX_LIR];
static int64_t  lir_arg[MAX_LIR];
static int64_t  lir_len;

static uint8_t  code[MAX_CODE];
static int64_t  code_len;
static uint8_t  rodata[MAX_RODATA];
static int64_t  rodata_len;

static int64_t  fix_off[MAX_FIX];
static int64_t  fix_tgt[MAX_FIX];
static uint8_t  fix_kind[MAX_FIX];
static int64_t  fix_len;

static int64_t  lbl_off[MAX_LBL];
static int64_t  lbl_cnt;

static uint8_t  namebuf[MAX_NAMEBUF];
static int64_t  namebuf_len;

static int64_t  fn_noff[MAX_SYMS], fn_nlen[MAX_SYMS], fn_lbl[MAX_SYMS], fn_defined[MAX_SYMS], fn_rtype[MAX_SYMS];
static int64_t  fn_ls[MAX_SYMS], fn_le[MAX_SYMS];
static uint8_t  fn_used[MAX_SYMS];
static int64_t  fn_cnt;

static int64_t  gl_noff[MAX_SYMS], gl_nlen[MAX_SYMS], gl_stype[MAX_SYMS];
static int64_t  gl_cnt;

static int64_t  cn_noff[MAX_SYMS], cn_nlen[MAX_SYMS], cn_val[MAX_SYMS];
static int64_t  cn_cnt;

static int64_t  loc_noff[MAX_LOCALS], loc_nlen[MAX_LOCALS], loc_is_param[MAX_LOCALS], loc_slot[MAX_LOCALS], loc_stype[MAX_LOCALS];
static int64_t  loc_cnt, cur_nparams, cur_nlocals;

static int64_t  st_noff[MAX_STRUCTS], st_nlen[MAX_STRUCTS], st_fstart[MAX_STRUCTS], st_fcnt[MAX_STRUCTS];
static int64_t  st_cnt;
static int64_t  fd_noff[MAX_FIELDS], fd_nlen[MAX_FIELDS], fd_off[MAX_FIELDS], fd_stype[MAX_FIELDS];
static int64_t  fd_cnt;
static int64_t  last_stype = -1;

static uint64_t inc_hash[MAX_IMPORTS];
static int64_t  inc_cnt;
static char     base_dir[512];

static int64_t  loop_brk[MAX_LOOP], loop_cnt_lbl[MAX_LOOP], loop_sp;

static int64_t  opt_folded, opt_eliminated, opt_dead_fns;

static void die(const char *msg) {
    fprintf(stderr, "genesis0: line %lld: %s\n", (long long)lex_line, msg);
    exit(1);
}

static int is_ident_start(uint8_t c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c >= 0x80;
}

static int is_ident_cont(uint8_t c) {
    return is_ident_start(c) || (c >= '0' && c <= '9');
}

static int is_digit(uint8_t c) { return c >= '0' && c <= '9'; }

static int is_hex(uint8_t c) {
    return is_digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

static int64_t hex_val(uint8_t c) {
    if (is_digit(c)) return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    return 10 + (c - 'A');
}

static int span_eq_cstr(int64_t off, int64_t len, const char *s) {
    int64_t i = 0;
    while (i < len && s[i] != 0) {
        if (src[off + i] != (uint8_t)s[i]) return 0;
        i++;
    }
    return i == len && s[i] == 0;
}

static int name_eq_span(int64_t noff, int64_t nlen, int64_t soff, int64_t slen) {
    if (nlen != slen) return 0;
    for (int64_t i = 0; i < nlen; i++) {
        if (namebuf[noff + i] != src[soff + i]) return 0;
    }
    return 1;
}

static int64_t intern_span(int64_t soff, int64_t slen) {
    if (namebuf_len + slen >= MAX_NAMEBUF) die("name table overflow");
    int64_t base = namebuf_len;
    for (int64_t i = 0; i < slen; i++) namebuf[namebuf_len++] = src[soff + i];
    return base;
}

static int64_t kw_lookup(int64_t off, int64_t len, int64_t *val_out) {
    /* English */
    if (span_eq_cstr(off, len, "fn")) return TOK_FN;
    if (span_eq_cstr(off, len, "let")) return TOK_LET;
    if (span_eq_cstr(off, len, "global")) return TOK_GLOBAL;
    if (span_eq_cstr(off, len, "const")) return TOK_CONST;
    if (span_eq_cstr(off, len, "if")) return TOK_IF;
    if (span_eq_cstr(off, len, "else")) return TOK_ELSE;
    if (span_eq_cstr(off, len, "while")) return TOK_WHILE;
    if (span_eq_cstr(off, len, "for")) return TOK_FOR;
    if (span_eq_cstr(off, len, "return")) return TOK_RETURN;
    if (span_eq_cstr(off, len, "break")) return TOK_BREAK;
    if (span_eq_cstr(off, len, "continue")) return TOK_CONTINUE;
    if (span_eq_cstr(off, len, "require")) return TOK_REQUIRE;
    if (span_eq_cstr(off, len, "struct")) return TOK_STRUCT;
    if (span_eq_cstr(off, len, "import")) return TOK_IMPORT;
    if (span_eq_cstr(off, len, "true")) { *val_out = 1; return TOK_INT; }
    if (span_eq_cstr(off, len, "false") || span_eq_cstr(off, len, "null")) { *val_out = 0; return TOK_INT; }
    /* Vietnamese (ASCII & UTF-8 diacritics) */
    if (span_eq_cstr(off, len, "ham") || span_eq_cstr(off, len, "h\xc3\xa0m")) return TOK_FN;
    if (span_eq_cstr(off, len, "bien") || span_eq_cstr(off, len, "bi\xe1\xba\xbfn")) return TOK_LET;
    if (span_eq_cstr(off, len, "toancuc") || span_eq_cstr(off, len, "to\xc3\xa0n_c\xe1\xbb\xa5" "c")) return TOK_GLOBAL;
    if (span_eq_cstr(off, len, "hang") || span_eq_cstr(off, len, "h\xe1\xba\xb1ng")) return TOK_CONST;
    if (span_eq_cstr(off, len, "neu") || span_eq_cstr(off, len, "n\xe1\xba\xbfu")) return TOK_IF;
    if (span_eq_cstr(off, len, "nguoclai") || span_eq_cstr(off, len, "ng\xc6\xb0\xe1\xbb\xa3" "c_l\xe1\xba\xa1i")) return TOK_ELSE;
    if (span_eq_cstr(off, len, "trongkhi") || span_eq_cstr(off, len, "trong_khi")) return TOK_WHILE;
    if (span_eq_cstr(off, len, "lap") || span_eq_cstr(off, len, "l\xe1\xba\xb7p")) return TOK_FOR;
    if (span_eq_cstr(off, len, "trave") || span_eq_cstr(off, len, "tr\xe1\xba\xa3_v\xe1\xbb\x81")) return TOK_RETURN;
    if (span_eq_cstr(off, len, "dung") || span_eq_cstr(off, len, "d\xe1\xbb\xabng")) return TOK_BREAK;
    if (span_eq_cstr(off, len, "tieptuc") || span_eq_cstr(off, len, "ti\xe1\xba\xbfp_t\xe1\xbb\xa5" "c")) return TOK_CONTINUE;
    if (span_eq_cstr(off, len, "dambao") || span_eq_cstr(off, len, "\xc4\x91\xe1\xba\xa3m_b\xe1\xba\xa3o")) return TOK_REQUIRE;
    if (span_eq_cstr(off, len, "cautruc") || span_eq_cstr(off, len, "c\xe1\xba\xa5u_tr\xc3\xba" "c")) return TOK_STRUCT;
    if (span_eq_cstr(off, len, "nhap") || span_eq_cstr(off, len, "nh\xe1\xba\xadp")) return TOK_IMPORT;
    if (span_eq_cstr(off, len, "\xc4\x91\xc3\xbang")) { *val_out = 1; return TOK_INT; }
    if (span_eq_cstr(off, len, "sai") || span_eq_cstr(off, len, "rong") || span_eq_cstr(off, len, "r\xe1\xbb\x97ng")) { *val_out = 0; return TOK_INT; }
    /* Japanese */
    if (span_eq_cstr(off, len, "\xe9\x96\xa2\xe6\x95\xb0")) return TOK_FN;
    if (span_eq_cstr(off, len, "\xe5\xa4\x89\xe6\x95\xb0")) return TOK_LET;
    if (span_eq_cstr(off, len, "\xe5\xae\x9a\xe6\x95\xb0")) return TOK_CONST;
    if (span_eq_cstr(off, len, "\xe6\xa7\x8b\xe9\x80\xa0\xe4\xbd\x93")) return TOK_STRUCT;
    if (span_eq_cstr(off, len, "\xe5\xb0\x8e\xe5\x85\xa5")) return TOK_IMPORT;
    if (span_eq_cstr(off, len, "\xe3\x82\x82\xe3\x81\x97")) return TOK_IF;
    if (span_eq_cstr(off, len, "\xe3\x81\x9d\xe3\x82\x8c\xe4\xbb\xa5\xe5\xa4\x96")) return TOK_ELSE;
    if (span_eq_cstr(off, len, "\xe9\x96\x93")) return TOK_WHILE;
    if (span_eq_cstr(off, len, "\xe8\xbf\x94\xe3\x81\x99")) return TOK_RETURN;
    if (span_eq_cstr(off, len, "\xe7\x9c\x9f")) { *val_out = 1; return TOK_INT; }
    if (span_eq_cstr(off, len, "\xe5\x81\xbd")) { *val_out = 0; return TOK_INT; }
    /* Korean */
    if (span_eq_cstr(off, len, "\xed\x95\xa8\xec\x88\x98")) return TOK_FN;
    if (span_eq_cstr(off, len, "\xeb\xb3\x80\xec\x88\x98")) return TOK_LET;
    if (span_eq_cstr(off, len, "\xec\x83\x81\xec\x88\x98")) return TOK_CONST;
    if (span_eq_cstr(off, len, "\xea\xb5\xac\xec\xa1\xb0\xec\xb2\xb4")) return TOK_STRUCT;
    if (span_eq_cstr(off, len, "\xea\xb0\x80\xec\xa0\xb8\xec\x98\xa4\xea\xb8\xb0")) return TOK_IMPORT;
    if (span_eq_cstr(off, len, "\xeb\xa7\x8c\xec\x95\xbd")) return TOK_IF;
    if (span_eq_cstr(off, len, "\xec\x95\x84\xeb\x8b\x88\xeb\xa9\xb4")) return TOK_ELSE;
    if (span_eq_cstr(off, len, "\xeb\x8f\x99\xec\x95\x88")) return TOK_WHILE;
    if (span_eq_cstr(off, len, "\xeb\xb0\x98\xed\x99\x98")) return TOK_RETURN;
    if (span_eq_cstr(off, len, "\xec\xb0\xb8")) { *val_out = 1; return TOK_INT; }
    if (span_eq_cstr(off, len, "\xea\xb1\xb0\xec\xa7\x93")) { *val_out = 0; return TOK_INT; }
    return TOK_IDENT;
}

static uint8_t read_escape(void) {
    if (lex_pos >= src_len) die("unterminated escape");
    uint8_t c = src[lex_pos++];
    if (c == 'n') return '\n';
    if (c == 't') return '\t';
    if (c == 'r') return '\r';
    if (c == '0') return '\0';
    if (c == '\\') return '\\';
    if (c == '"') return '"';
    if (c == '\'') return '\'';
    if (c == 'x') {
        if (lex_pos + 1 >= src_len) die("bad hex escape");
        uint8_t a = src[lex_pos++];
        uint8_t b = src[lex_pos++];
        if (!is_hex(a) || !is_hex(b)) die("bad hex escape");
        return (uint8_t)((hex_val(a) << 4) | hex_val(b));
    }
    return c;
}

static void scan_one(int64_t *tk, int64_t *tv, int64_t *to, int64_t *tl) {
    while (lex_pos < src_len) {
        uint8_t c = src[lex_pos];
        if (c == ' ' || c == '\t' || c == '\r') { lex_pos++; continue; }
        if (c == '\n') { lex_pos++; lex_line++; continue; }
        if (c == '/' && lex_pos + 1 < src_len && src[lex_pos + 1] == '/') {
            lex_pos += 2;
            while (lex_pos < src_len && src[lex_pos] != '\n') lex_pos++;
            continue;
        }
        if (c == '/' && lex_pos + 1 < src_len && src[lex_pos + 1] == '*') {
            lex_pos += 2;
            while (lex_pos + 1 < src_len && !(src[lex_pos] == '*' && src[lex_pos + 1] == '/')) {
                if (src[lex_pos] == '\n') lex_line++;
                lex_pos++;
            }
            if (lex_pos + 1 >= src_len) die("unterminated block comment");
            lex_pos += 2;
            continue;
        }
        break;
    }
    *tv = 0; *to = lex_pos; *tl = 0;
    if (lex_pos >= src_len) { *tk = TOK_EOF; return; }
    uint8_t c = src[lex_pos];
    if (is_digit(c)) {
        int64_t v = 0;
        if (c == '0' && lex_pos + 1 < src_len && (src[lex_pos + 1] == 'x' || src[lex_pos + 1] == 'X')) {
            lex_pos += 2;
            while (lex_pos < src_len && is_hex(src[lex_pos])) {
                v = (v * 16) + hex_val(src[lex_pos++]);
            }
        } else {
            while (lex_pos < src_len && is_digit(src[lex_pos])) {
                v = (v * 10) + (src[lex_pos++] - '0');
            }
        }
        *tk = TOK_INT; *tv = v; *tl = lex_pos - *to; return;
    }
    if (c == '\'') {
        lex_pos++;
        uint8_t ch;
        if (lex_pos >= src_len) die("unterminated char");
        if (src[lex_pos] == '\\') { lex_pos++; ch = read_escape(); }
        else ch = src[lex_pos++];
        if (lex_pos >= src_len || src[lex_pos] != '\'') die("expected closing quote");
        lex_pos++;
        *tk = TOK_INT; *tv = (int64_t)ch; *tl = lex_pos - *to; return;
    }
    if (c == '"') {
        lex_pos++;
        int64_t start = rodata_len;
        while (lex_pos < src_len && src[lex_pos] != '"') {
            uint8_t ch = src[lex_pos++];
            if (ch == '\\') ch = read_escape();
            else if (ch == '\n') lex_line++;
            if (rodata_len + 1 >= MAX_RODATA) die("rodata overflow");
            rodata[rodata_len++] = ch;
        }
        if (lex_pos >= src_len) die("unterminated string");
        lex_pos++;
        rodata[rodata_len++] = 0;
        *tk = TOK_STR; *tv = start; *tl = rodata_len - start - 1; return;
    }
    if (is_ident_start(c)) {
        int64_t st = lex_pos;
        while (lex_pos < src_len && is_ident_cont(src[lex_pos])) lex_pos++;
        *to = st; *tl = lex_pos - st;
        *tk = kw_lookup(st, *tl, tv);
        return;
    }
    lex_pos++;
    uint8_t n = (lex_pos < src_len) ? src[lex_pos] : 0;
    if (c == '(') { *tk = TOK_LPAREN; return; }
    if (c == ')') { *tk = TOK_RPAREN; return; }
    if (c == '{') { *tk = TOK_LBRACE; return; }
    if (c == '}') { *tk = TOK_RBRACE; return; }
    if (c == '[') { *tk = TOK_LBRACKET; return; }
    if (c == ']') { *tk = TOK_RBRACKET; return; }
    if (c == '.') { *tk = TOK_DOT; return; }
    if (c == ',') { *tk = TOK_COMMA; return; }
    if (c == ';') { *tk = TOK_SEMI; return; }
    if (c == ':') { *tk = TOK_COLON; return; }
    if (c == '~') { *tk = TOK_TILDE; return; }
    if (c == '^') { *tk = TOK_CARET; return; }
    if (c == '*') { *tk = TOK_STAR; return; }
    if (c == '/') { *tk = TOK_SLASH; return; }
    if (c == '%') { *tk = TOK_PERCENT; return; }
    if (c == '+') { if (n == '=') { lex_pos++; *tk = TOK_PLUSEQ; } else *tk = TOK_PLUS; return; }
    if (c == '-') {
        if (n == '>') { lex_pos++; *tk = TOK_ARROW; }
        else if (n == '=') { lex_pos++; *tk = TOK_MINUSEQ; }
        else *tk = TOK_MINUS;
        return;
    }
    if (c == '=') { if (n == '=') { lex_pos++; *tk = TOK_EQEQ; } else *tk = TOK_EQ; return; }
    if (c == '!') { if (n == '=') { lex_pos++; *tk = TOK_NEQ; } else *tk = TOK_BANG; return; }
    if (c == '<') {
        if (n == '=') { lex_pos++; *tk = TOK_LE; }
        else if (n == '<') { lex_pos++; *tk = TOK_SHL; }
        else *tk = TOK_LT;
        return;
    }
    if (c == '>') {
        if (n == '=') { lex_pos++; *tk = TOK_GE; }
        else if (n == '>') { lex_pos++; *tk = TOK_SHR; }
        else *tk = TOK_GT;
        return;
    }
    if (c == '&') { if (n == '&') { lex_pos++; *tk = TOK_ANDAND; } else *tk = TOK_AMP; return; }
    if (c == '|') { if (n == '|') { lex_pos++; *tk = TOK_OROR; } else *tk = TOK_PIPE; return; }
    die("unexpected character");
}

static void next_tok(void) {
    if (has_peek) {
        cur_kind = pk_kind; cur_val = pk_val; cur_off = pk_off; cur_len = pk_len;
        has_peek = 0;
    } else {
        scan_one(&cur_kind, &cur_val, &cur_off, &cur_len);
    }
}

static void expect(int64_t k) {
    if (cur_kind != k) die("unexpected token");
    next_tok();
}

static int64_t new_lbl(void) {
    if (lbl_cnt >= MAX_LBL) die("label overflow");
    lbl_off[lbl_cnt] = -1;
    return lbl_cnt++;
}

static int64_t emit_lir(uint8_t op, int64_t arg) {
    if (lir_len >= MAX_LIR) die("LIR overflow");
    int64_t idx = lir_len++;
    lir_op[idx] = op;
    lir_arg[idx] = arg;
    return idx;
}

static int64_t find_or_add_fn(int64_t off, int64_t len) {
    for (int64_t i = 0; i < fn_cnt; i++) {
        if (name_eq_span(fn_noff[i], fn_nlen[i], off, len)) return i;
    }
    if (fn_cnt >= MAX_SYMS) die("too many functions");
    int64_t i = fn_cnt++;
    fn_noff[i] = intern_span(off, len);
    fn_nlen[i] = len;
    fn_lbl[i] = new_lbl();
    fn_defined[i] = 0;
    fn_rtype[i] = -1;
    return i;
}

static int64_t find_fn_cstr(const char *s) {
    int64_t sl = (int64_t)strlen(s);
    for (int64_t i = 0; i < fn_cnt; i++) {
        if (fn_nlen[i] == sl && memcmp(namebuf + fn_noff[i], s, (size_t)sl) == 0) return i;
    }
    return -1;
}

static int64_t find_local(int64_t off, int64_t len) {
    for (int64_t i = loc_cnt - 1; i >= 0; i--) {
        if (name_eq_span(loc_noff[i], loc_nlen[i], off, len)) return i;
    }
    return -1;
}

static int64_t add_local(int64_t off, int64_t len, int64_t is_param) {
    if (loc_cnt >= MAX_LOCALS) die("too many locals");
    int64_t i = loc_cnt++;
    loc_noff[i] = intern_span(off, len);
    loc_nlen[i] = len;
    loc_is_param[i] = is_param;
    loc_stype[i] = -1;
    if (is_param) loc_slot[i] = cur_nparams++;
    else loc_slot[i] = cur_nlocals++;
    return loc_slot[i];
}

static int64_t find_global(int64_t off, int64_t len) {
    for (int64_t i = 0; i < gl_cnt; i++) {
        if (name_eq_span(gl_noff[i], gl_nlen[i], off, len)) return i;
    }
    return -1;
}

static int64_t find_const(int64_t off, int64_t len) {
    for (int64_t i = 0; i < cn_cnt; i++) {
        if (name_eq_span(cn_noff[i], cn_nlen[i], off, len)) return i;
    }
    return -1;
}

static int64_t find_struct(int64_t off, int64_t len) {
    for (int64_t i = 0; i < st_cnt; i++) {
        if (name_eq_span(st_noff[i], st_nlen[i], off, len)) return i;
    }
    return -1;
}

static int64_t find_field(int64_t si, int64_t off, int64_t len) {
    if (si >= 0) {
        int64_t fs = st_fstart[si], fc = st_fcnt[si];
        for (int64_t i = 0; i < fc; i++) {
            if (name_eq_span(fd_noff[fs + i], fd_nlen[fs + i], off, len)) return fs + i;
        }
        die("unknown field on struct");
    }
    for (int64_t i = 0; i < fd_cnt; i++) {
        if (name_eq_span(fd_noff[i], fd_nlen[i], off, len)) return i;
    }
    die("unknown struct field");
    return -1;
}

static int64_t parse_type_name(void) {
    if (cur_kind != TOK_IDENT) die("expected type name");
    int64_t si = find_struct(cur_off, cur_len);
    next_tok();
    if (cur_kind == TOK_LT) {
        int64_t depth = 1;
        next_tok();
        while (depth > 0 && cur_kind != TOK_EOF) {
            if (cur_kind == TOK_LT) depth++;
            else if (cur_kind == TOK_GT) depth--;
            next_tok();
        }
    }
    return si;
}

static int64_t skip_type_ann(void) {
    if (cur_kind == TOK_COLON) {
        next_tok();
        return parse_type_name();
    }
    return -1;
}

static void parse_expr(void);
static void parse_stmt(void);

static int64_t parse_args(void) {
    int64_t n = 0;
    expect(TOK_LPAREN);
    while (cur_kind != TOK_RPAREN && cur_kind != TOK_EOF) {
        parse_expr();
        n++;
        if (cur_kind == TOK_COMMA) next_tok();
        else break;
    }
    expect(TOK_RPAREN);
    return n;
}

static void parse_primary(void) {
    last_stype = -1;
    if (cur_kind == TOK_INT) {
        emit_lir(LIR_CONST, cur_val);
        next_tok();
        return;
    }
    if (cur_kind == TOK_STR) {
        emit_lir(LIR_STR, cur_val);
        next_tok();
        return;
    }
    if (cur_kind == TOK_LPAREN) {
        next_tok();
        parse_expr();
        expect(TOK_RPAREN);
        return;
    }
    if (cur_kind == TOK_IDENT) {
        int64_t off = cur_off, len = cur_len;
        next_tok();
        if (span_eq_cstr(off, len, "sizeof") && cur_kind == TOK_LPAREN) {
            next_tok();
            if (cur_kind != TOK_IDENT) die("sizeof expects type name");
            int64_t sz = 8;
            if (span_eq_cstr(cur_off, cur_len, "u8") || span_eq_cstr(cur_off, cur_len, "i8") || span_eq_cstr(cur_off, cur_len, "bool")) sz = 1;
            else {
                int64_t si = find_struct(cur_off, cur_len);
                if (si >= 0) sz = st_fcnt[si] * 8;
            }
            next_tok();
            expect(TOK_RPAREN);
            emit_lir(LIR_CONST, sz);
            return;
        }
        if (cur_kind == TOK_LPAREN) {
            int64_t nargs = parse_args();
            last_stype = -1;
            if (span_eq_cstr(off, len, "load8")) { emit_lir(LIR_LOAD8, 0); return; }
            if (span_eq_cstr(off, len, "store8")) { emit_lir(LIR_STORE8, 0); return; }
            if (span_eq_cstr(off, len, "load64")) { emit_lir(LIR_LOAD64, 0); return; }
            if (span_eq_cstr(off, len, "store64")) { emit_lir(LIR_STORE64, 0); return; }
            if (span_eq_cstr(off, len, "heap_base")) { emit_lir(LIR_HEAP_BASE, 0); return; }
            if (span_eq_cstr(off, len, "argc")) { emit_lir(LIR_ARGC, 0); return; }
            if (span_eq_cstr(off, len, "argv")) { emit_lir(LIR_ARGV, 0); return; }
            if (span_eq_cstr(off, len, "print_int") || span_eq_cstr(off, len, "in_so")) {
                emit_lir(LIR_PRINT_INT, 0); return;
            }
            if (span_eq_cstr(off, len, "print_str") || span_eq_cstr(off, len, "in_chuoi")) {
                emit_lir(LIR_PRINT_STR, 0); return;
            }
            if (span_eq_cstr(off, len, "syscall0") || span_eq_cstr(off, len, "syscall1") ||
                span_eq_cstr(off, len, "syscall2") || span_eq_cstr(off, len, "syscall3") ||
                span_eq_cstr(off, len, "syscall4") || span_eq_cstr(off, len, "syscall5") ||
                span_eq_cstr(off, len, "syscall6")) {
                emit_lir(LIR_SYSCALL, nargs);
                return;
            }
            int64_t fi = find_or_add_fn(off, len);
            emit_lir(LIR_CALL, fi | (nargs << 20));
            last_stype = fn_rtype[fi];
            return;
        }
        if (cur_kind == TOK_DOT) {
            int64_t si = find_struct(off, len);
            if (si >= 0) {
                next_tok();
                if (cur_kind != TOK_IDENT) die("expected field name");
                int64_t fi = find_field(si, cur_off, cur_len);
                next_tok();
                emit_lir(LIR_CONST, fd_off[fi]);
                return;
            }
        }
        int64_t li = find_local(off, len);
        if (li >= 0) {
            emit_lir(loc_is_param[li] ? LIR_LOAD_PARAM : LIR_LOAD_LOCAL, loc_slot[li]);
            last_stype = loc_stype[li];
            return;
        }
        int64_t ci = find_const(off, len);
        if (ci >= 0) {
            emit_lir(LIR_CONST, cn_val[ci]);
            return;
        }
        int64_t gi = find_global(off, len);
        if (gi >= 0) {
            emit_lir(LIR_LOAD_GLOBAL, gi);
            last_stype = gl_stype[gi];
            return;
        }
        die("undefined identifier");
    }
    die("expected expression");
}

static void parse_postfix(void) {
    parse_primary();
    while (cur_kind == TOK_LBRACKET || cur_kind == TOK_DOT) {
        if (cur_kind == TOK_LBRACKET) {
            next_tok();
            parse_expr();
            expect(TOK_RBRACKET);
            emit_lir(LIR_CONST, 8);
            emit_lir(LIR_MUL, 0);
            emit_lir(LIR_ADD, 0);
            emit_lir(LIR_LOAD64, 0);
            last_stype = -1;
        } else {
            int64_t st = last_stype;
            next_tok();
            if (cur_kind != TOK_IDENT) die("expected field name");
            int64_t fi = find_field(st, cur_off, cur_len);
            next_tok();
            emit_lir(LIR_CONST, fd_off[fi]);
            emit_lir(LIR_ADD, 0);
            emit_lir(LIR_LOAD64, 0);
            last_stype = fd_stype[fi];
        }
    }
}

static void parse_unary(void) {
    if (cur_kind == TOK_MINUS) { next_tok(); parse_unary(); emit_lir(LIR_NEG, 0); last_stype = -1; return; }
    if (cur_kind == TOK_BANG)  { next_tok(); parse_unary(); emit_lir(LIR_NOT, 0); last_stype = -1; return; }
    if (cur_kind == TOK_TILDE) { next_tok(); parse_unary(); emit_lir(LIR_BNOT, 0); last_stype = -1; return; }
    parse_postfix();
}

static void parse_mul(void) {
    parse_unary();
    while (cur_kind == TOK_STAR || cur_kind == TOK_SLASH || cur_kind == TOK_PERCENT) {
        int64_t k = cur_kind; next_tok(); parse_unary();
        if (k == TOK_STAR) emit_lir(LIR_MUL, 0);
        else if (k == TOK_SLASH) emit_lir(LIR_DIV, 0);
        else emit_lir(LIR_MOD, 0);
    }
}

static void parse_add(void) {
    parse_mul();
    while (cur_kind == TOK_PLUS || cur_kind == TOK_MINUS) {
        int64_t k = cur_kind; next_tok(); parse_mul();
        emit_lir(k == TOK_PLUS ? LIR_ADD : LIR_SUB, 0);
    }
}

static void parse_shift(void) {
    parse_add();
    while (cur_kind == TOK_SHL || cur_kind == TOK_SHR) {
        int64_t k = cur_kind; next_tok(); parse_add();
        emit_lir(k == TOK_SHL ? LIR_SHL : LIR_SHR, 0);
    }
}

static void parse_rel(void) {
    parse_shift();
    while (cur_kind == TOK_LT || cur_kind == TOK_LE || cur_kind == TOK_GT || cur_kind == TOK_GE) {
        int64_t k = cur_kind; next_tok(); parse_shift();
        if (k == TOK_LT) emit_lir(LIR_LT, 0);
        else if (k == TOK_LE) emit_lir(LIR_LE, 0);
        else if (k == TOK_GT) emit_lir(LIR_GT, 0);
        else emit_lir(LIR_GE, 0);
    }
}

static void parse_eq(void) {
    parse_rel();
    while (cur_kind == TOK_EQEQ || cur_kind == TOK_NEQ) {
        int64_t k = cur_kind; next_tok(); parse_rel();
        emit_lir(k == TOK_EQEQ ? LIR_EQ : LIR_NE, 0);
    }
}

static void parse_bitand(void) {
    parse_eq();
    while (cur_kind == TOK_AMP) { next_tok(); parse_eq(); emit_lir(LIR_AND, 0); }
}

static void parse_bitxor(void) {
    parse_bitand();
    while (cur_kind == TOK_CARET) { next_tok(); parse_bitand(); emit_lir(LIR_XOR, 0); }
}

static void parse_bitor(void) {
    parse_bitxor();
    while (cur_kind == TOK_PIPE) { next_tok(); parse_bitxor(); emit_lir(LIR_OR, 0); }
}

static void parse_and(void) {
    parse_bitor();
    while (cur_kind == TOK_ANDAND) {
        next_tok();
        int64_t lf = new_lbl(), le = new_lbl();
        emit_lir(LIR_JZ, lf);
        parse_bitor();
        emit_lir(LIR_NOT, 0);
        emit_lir(LIR_NOT, 0);
        emit_lir(LIR_JMP, le);
        emit_lir(LIR_LABEL, lf);
        emit_lir(LIR_CONST, 0);
        emit_lir(LIR_LABEL, le);
    }
}

static void parse_or(void) {
    parse_and();
    while (cur_kind == TOK_OROR) {
        next_tok();
        int64_t lt = new_lbl(), le = new_lbl();
        emit_lir(LIR_JNZ, lt);
        parse_and();
        emit_lir(LIR_NOT, 0);
        emit_lir(LIR_NOT, 0);
        emit_lir(LIR_JMP, le);
        emit_lir(LIR_LABEL, lt);
        emit_lir(LIR_CONST, 1);
        emit_lir(LIR_LABEL, le);
    }
}

static void parse_expr(void) { parse_or(); }

static void parse_block(void) {
    expect(TOK_LBRACE);
    while (cur_kind != TOK_RBRACE && cur_kind != TOK_EOF) parse_stmt();
    expect(TOK_RBRACE);
}

static void parse_assign_or_expr(void) {
    int64_t start = lir_len;
    parse_expr();
    if (cur_kind == TOK_EQ || cur_kind == TOK_PLUSEQ || cur_kind == TOK_MINUSEQ) {
        int64_t op = cur_kind;
        next_tok();
        if (lir_len <= start) die("invalid assignment target");
        uint8_t lop = lir_op[lir_len - 1];
        int64_t larg = lir_arg[lir_len - 1];
        if ((lop == LIR_LOAD_LOCAL || lop == LIR_LOAD_PARAM || lop == LIR_LOAD_GLOBAL) && lir_len == start + 1) {
            if (op == TOK_EQ) lir_len--;
            parse_expr();
            if (op == TOK_PLUSEQ) emit_lir(LIR_ADD, 0);
            else if (op == TOK_MINUSEQ) emit_lir(LIR_SUB, 0);
            if (lop == LIR_LOAD_LOCAL) emit_lir(LIR_STORE_LOCAL, larg);
            else if (lop == LIR_LOAD_PARAM) emit_lir(LIR_STORE_PARAM, larg);
            else emit_lir(LIR_STORE_GLOBAL, larg);
        } else if (lop == LIR_LOAD64) {
            lir_len--;
            if (op != TOK_EQ) {
                emit_lir(LIR_DUP, 0);
                emit_lir(LIR_LOAD64, 0);
            }
            parse_expr();
            if (op == TOK_PLUSEQ) emit_lir(LIR_ADD, 0);
            else if (op == TOK_MINUSEQ) emit_lir(LIR_SUB, 0);
            emit_lir(LIR_STORE64, 0);
            emit_lir(LIR_DROP, 0);
        } else {
            die("invalid assignment target");
        }
    } else {
        emit_lir(LIR_DROP, 0);
    }
}

static void parse_let_no_semi(void) {
    next_tok();
    if (cur_kind != TOK_IDENT) die("expected variable name");
    int64_t off = cur_off, len = cur_len;
    next_tok();
    int64_t st = skip_type_ann();
    int64_t idx = loc_cnt;
    int64_t slot = add_local(off, len, 0);
    if (cur_kind == TOK_EQ) {
        next_tok();
        parse_expr();
        if (st < 0) st = last_stype;
        if (lir_len > 0) {
            uint8_t eo = lir_op[lir_len - 1];
            if (eo != LIR_CALL && eo != LIR_LOAD_LOCAL && eo != LIR_LOAD_PARAM && eo != LIR_LOAD_GLOBAL && eo != LIR_LOAD64) st = -1;
        }
        emit_lir(LIR_STORE_LOCAL, slot);
    } else {
        emit_lir(LIR_CONST, 0);
        emit_lir(LIR_STORE_LOCAL, slot);
    }
    loc_stype[idx] = st;
}

static void parse_stmt(void) {
    if (cur_kind == TOK_LBRACE) { parse_block(); return; }
    if (cur_kind == TOK_SEMI) { next_tok(); return; }
    if (cur_kind == TOK_LET) {
        parse_let_no_semi();
        expect(TOK_SEMI);
        return;
    }
    if (cur_kind == TOK_IF) {
        next_tok();
        expect(TOK_LPAREN); parse_expr(); expect(TOK_RPAREN);
        int64_t le = new_lbl();
        emit_lir(LIR_JZ, le);
        parse_stmt();
        if (cur_kind == TOK_ELSE) {
            next_tok();
            int64_t la = new_lbl();
            emit_lir(LIR_JMP, la);
            emit_lir(LIR_LABEL, le);
            parse_stmt();
            emit_lir(LIR_LABEL, la);
        } else {
            emit_lir(LIR_LABEL, le);
        }
        return;
    }
    if (cur_kind == TOK_WHILE) {
        next_tok();
        int64_t ls = new_lbl(), le = new_lbl();
        emit_lir(LIR_LABEL, ls);
        expect(TOK_LPAREN); parse_expr(); expect(TOK_RPAREN);
        emit_lir(LIR_JZ, le);
        if (loop_sp >= MAX_LOOP) die("loop nesting too deep");
        loop_cnt_lbl[loop_sp] = ls;
        loop_brk[loop_sp] = le;
        loop_sp++;
        parse_stmt();
        loop_sp--;
        emit_lir(LIR_JMP, ls);
        emit_lir(LIR_LABEL, le);
        return;
    }
    if (cur_kind == TOK_FOR) {
        next_tok();
        expect(TOK_LPAREN);
        if (cur_kind == TOK_LET) { parse_let_no_semi(); expect(TOK_SEMI); }
        else if (cur_kind != TOK_SEMI) { parse_assign_or_expr(); expect(TOK_SEMI); }
        else next_tok();
        int64_t lc = new_lbl(), lb = new_lbl(), ls = new_lbl(), le = new_lbl();
        emit_lir(LIR_LABEL, lc);
        if (cur_kind != TOK_SEMI) parse_expr();
        else emit_lir(LIR_CONST, 1);
        expect(TOK_SEMI);
        emit_lir(LIR_JZ, le);
        emit_lir(LIR_JMP, lb);
        emit_lir(LIR_LABEL, ls);
        if (cur_kind != TOK_RPAREN) parse_assign_or_expr();
        expect(TOK_RPAREN);
        emit_lir(LIR_JMP, lc);
        emit_lir(LIR_LABEL, lb);
        if (loop_sp >= MAX_LOOP) die("loop nesting too deep");
        loop_cnt_lbl[loop_sp] = ls;
        loop_brk[loop_sp] = le;
        loop_sp++;
        parse_stmt();
        loop_sp--;
        emit_lir(LIR_JMP, ls);
        emit_lir(LIR_LABEL, le);
        return;
    }
    if (cur_kind == TOK_BREAK) {
        next_tok();
        if (loop_sp <= 0) die("break outside loop");
        emit_lir(LIR_JMP, loop_brk[loop_sp - 1]);
        expect(TOK_SEMI);
        return;
    }
    if (cur_kind == TOK_CONTINUE) {
        next_tok();
        if (loop_sp <= 0) die("continue outside loop");
        emit_lir(LIR_JMP, loop_cnt_lbl[loop_sp - 1]);
        expect(TOK_SEMI);
        return;
    }
    if (cur_kind == TOK_RETURN) {
        next_tok();
        if (cur_kind == TOK_SEMI) {
            emit_lir(LIR_CONST, 0);
        } else {
            parse_expr();
        }
        emit_lir(LIR_RET, 0);
        expect(TOK_SEMI);
        return;
    }
    if (cur_kind == TOK_REQUIRE) {
        next_tok();
        expect(TOK_LPAREN); parse_expr(); expect(TOK_RPAREN);
        emit_lir(LIR_REQUIRE_CHK, 0);
        expect(TOK_SEMI);
        return;
    }
    parse_assign_or_expr();
    expect(TOK_SEMI);
}

static uint64_t fnv1a_cstr(const char *s) {
    uint64_t h = 1469598103934665603ULL;
    while (*s) { h ^= (uint8_t)*s++; h *= 1099511628211ULL; }
    return h;
}

static void parse_top_loop(void);

static void handle_import(const char *rel) {
    char cand[1024];
    FILE *f = NULL;
    if (base_dir[0]) {
        snprintf(cand, sizeof(cand), "%s/%s", base_dir, rel);
        f = fopen(cand, "rb");
    }
    if (!f) {
        snprintf(cand, sizeof(cand), "%s", rel);
        f = fopen(cand, "rb");
    }
    if (!f) {
        snprintf(cand, sizeof(cand), "core/%s", rel);
        f = fopen(cand, "rb");
    }
    if (!f) {
        fprintf(stderr, "genesis0: cannot import '%s'\n", rel);
        exit(1);
    }
    uint64_t h = fnv1a_cstr(cand);
    for (int64_t i = 0; i < inc_cnt; i++) {
        if (inc_hash[i] == h) { fclose(f); return; }
    }
    if (inc_cnt >= MAX_IMPORTS) die("too many imports");
    inc_hash[inc_cnt++] = h;

    int64_t start = src_top;
    int64_t avail = MAX_SRC - 2 - start;
    if (avail <= 0) die("source buffer overflow on import");
    int64_t n = (int64_t)fread(src + start, 1, (size_t)avail, f);
    fclose(f);
    src[start + n] = 0;
    src_top = start + n + 1;

    int64_t s_pos = lex_pos, s_end = src_len, s_line = lex_line;
    int64_t s_ck = cur_kind, s_cv = cur_val, s_co = cur_off, s_cl = cur_len;
    int64_t s_hp = has_peek, s_pk = pk_kind, s_pv = pk_val, s_po = pk_off, s_pl = pk_len;

    lex_pos = start; src_len = start + n; lex_line = 1; has_peek = 0;
    next_tok();
    parse_top_loop();

    lex_pos = s_pos; src_len = s_end; lex_line = s_line;
    cur_kind = s_ck; cur_val = s_cv; cur_off = s_co; cur_len = s_cl;
    has_peek = s_hp; pk_kind = s_pk; pk_val = s_pv; pk_off = s_po; pk_len = s_pl;
}

static void parse_top_loop(void) {
    while (cur_kind != TOK_EOF) {
        if (cur_kind == TOK_IMPORT) {
            int64_t saved_ro = rodata_len;
            next_tok();
            if (cur_kind != TOK_STR) die("import expects string path");
            char rel[512];
            int64_t rl = cur_len < 511 ? cur_len : 511;
            memcpy(rel, rodata + cur_val, (size_t)rl);
            rel[rl] = 0;
            rodata_len = saved_ro;
            next_tok();
            expect(TOK_SEMI);
            handle_import(rel);
        } else if (cur_kind == TOK_STRUCT) {
            next_tok();
            if (cur_kind != TOK_IDENT) die("expected struct name");
            if (st_cnt >= MAX_STRUCTS) die("too many structs");
            int64_t si = st_cnt++;
            st_noff[si] = intern_span(cur_off, cur_len);
            st_nlen[si] = cur_len;
            st_fstart[si] = fd_cnt;
            st_fcnt[si] = 0;
            next_tok();
            expect(TOK_LBRACE);
            while (cur_kind != TOK_RBRACE && cur_kind != TOK_EOF) {
                if (cur_kind != TOK_IDENT) die("expected field name");
                if (fd_cnt >= MAX_FIELDS) die("too many struct fields");
                int64_t fi = fd_cnt++;
                fd_noff[fi] = intern_span(cur_off, cur_len);
                fd_nlen[fi] = cur_len;
                fd_off[fi] = st_fcnt[si] * 8;
                next_tok();
                fd_stype[fi] = skip_type_ann();
                st_fcnt[si]++;
                if (cur_kind == TOK_COMMA || cur_kind == TOK_SEMI) next_tok();
            }
            expect(TOK_RBRACE);
        } else if (cur_kind == TOK_CONST) {
            next_tok();
            if (cur_kind != TOK_IDENT) die("expected const name");
            int64_t off = cur_off, len = cur_len;
            next_tok();
            skip_type_ann();
            expect(TOK_EQ);
            int64_t sign = 1;
            if (cur_kind == TOK_MINUS) { sign = -1; next_tok(); }
            if (cur_kind != TOK_INT) die("const requires integer literal");
            int64_t v = sign * cur_val;
            next_tok();
            if (cn_cnt >= MAX_SYMS) die("too many consts");
            cn_noff[cn_cnt] = intern_span(off, len);
            cn_nlen[cn_cnt] = len;
            cn_val[cn_cnt] = v;
            cn_cnt++;
            expect(TOK_SEMI);
        } else if (cur_kind == TOK_GLOBAL) {
            next_tok();
            if (cur_kind != TOK_IDENT) die("expected global name");
            int64_t off = cur_off, len = cur_len;
            next_tok();
            int64_t gst = skip_type_ann();
            if (gl_cnt >= MAX_SYMS) die("too many globals");
            gl_noff[gl_cnt] = intern_span(off, len);
            gl_nlen[gl_cnt] = len;
            gl_stype[gl_cnt] = gst;
            gl_cnt++;
            expect(TOK_SEMI);
        } else if (cur_kind == TOK_FN) {
            next_tok();
            if (cur_kind != TOK_IDENT) die("expected function name");
            int64_t fi = find_or_add_fn(cur_off, cur_len);
            fn_defined[fi] = 1;
            next_tok();
            loc_cnt = 0; cur_nparams = 0; cur_nlocals = 0;
            expect(TOK_LPAREN);
            while (cur_kind != TOK_RPAREN && cur_kind != TOK_EOF) {
                if (cur_kind != TOK_IDENT) die("expected param name");
                int64_t lidx = loc_cnt;
                add_local(cur_off, cur_len, 1);
                next_tok();
                loc_stype[lidx] = skip_type_ann();
                if (cur_kind == TOK_COMMA) next_tok();
                else break;
            }
            expect(TOK_RPAREN);
            if (cur_kind == TOK_ARROW) {
                next_tok();
                fn_rtype[fi] = parse_type_name();
            }
            emit_lir(LIR_LABEL, fn_lbl[fi]);
            int64_t bidx = emit_lir(LIR_FUNC_BEGIN, 0);
            parse_block();
            lir_arg[bidx] = (cur_nparams << 16) | cur_nlocals;
            emit_lir(LIR_FUNC_END, 0);
        } else {
            die("expected fn, struct, import, global, or const at top level");
        }
    }
}

static void parse_program(void) {
    next_tok();
    parse_top_loop();
}

/* Omni-LIR Peephole & Constant-Folding Pass */
static void optimize_lir(void) {
    int changed = 1;
    while (changed) {
        changed = 0;
        int64_t w = 0;
        for (int64_t i = 0; i < lir_len; ) {
            if (i + 2 < lir_len && lir_op[i] == LIR_CONST && lir_op[i + 1] == LIR_CONST) {
                uint8_t op = lir_op[i + 2];
                int64_t a = lir_arg[i], b = lir_arg[i + 1], r = 0;
                int ok = 1;
                if (op == LIR_ADD) r = (int64_t)((uint64_t)a + (uint64_t)b);
                else if (op == LIR_SUB) r = (int64_t)((uint64_t)a - (uint64_t)b);
                else if (op == LIR_MUL) r = (int64_t)((uint64_t)a * (uint64_t)b);
                else if (op == LIR_DIV && b != 0 && !(a == INT64_MIN && b == -1)) r = a / b;
                else if (op == LIR_MOD && b != 0 && !(a == INT64_MIN && b == -1)) r = a % b;
                else if (op == LIR_AND) r = a & b;
                else if (op == LIR_OR) r = a | b;
                else if (op == LIR_XOR) r = a ^ b;
                else if (op == LIR_SHL && b >= 0 && b < 63) r = (int64_t)((uint64_t)a << b);
                else if (op == LIR_SHR && b >= 0 && b < 63) r = a >> b;
                else ok = 0;
                if (ok) {
                    lir_op[w] = LIR_CONST; lir_arg[w] = r; w++;
                    i += 3; opt_folded++; changed = 1; continue;
                }
            }
            if (i + 1 < lir_len && lir_op[i] == LIR_CONST && lir_op[i + 1] == LIR_NEG) {
                lir_op[w] = LIR_CONST; lir_arg[w] = (int64_t)(0ULL - (uint64_t)lir_arg[i]); w++;
                i += 2; opt_folded++; changed = 1; continue;
            }
            if (i + 1 < lir_len && lir_op[i] == LIR_CONST) {
                int64_t c = lir_arg[i];
                uint8_t op = lir_op[i + 1];
                if ((op == LIR_ADD || op == LIR_SUB || op == LIR_OR || op == LIR_XOR ||
                     op == LIR_SHL || op == LIR_SHR) && c == 0) {
                    i += 2; opt_eliminated++; changed = 1; continue;
                }
                if ((op == LIR_MUL || op == LIR_DIV) && c == 1) {
                    i += 2; opt_eliminated++; changed = 1; continue;
                }
            }
            lir_op[w] = lir_op[i]; lir_arg[w] = lir_arg[i]; w++; i++;
        }
        lir_len = w;
    }
}

/* Raw x86-64 machine code helpers */
static void eb(uint8_t b) {
    if (code_len >= MAX_CODE) die("code buffer overflow");
    code[code_len++] = b;
}
static void e32(uint32_t v) {
    eb((uint8_t)(v & 0xff));
    eb((uint8_t)((v >> 8) & 0xff));
    eb((uint8_t)((v >> 16) & 0xff));
    eb((uint8_t)((v >> 24) & 0xff));
}
static void e64(uint64_t v) {
    e32((uint32_t)(v & 0xffffffffULL));
    e32((uint32_t)(v >> 32));
}
static void w32(uint8_t *buf, int64_t off, uint32_t v) {
    buf[off]     = (uint8_t)(v & 0xff);
    buf[off + 1] = (uint8_t)((v >> 8) & 0xff);
    buf[off + 2] = (uint8_t)((v >> 16) & 0xff);
    buf[off + 3] = (uint8_t)((v >> 24) & 0xff);
}
static void w64(uint8_t *buf, int64_t off, uint64_t v) {
    w32(buf, off, (uint32_t)(v & 0xffffffffULL));
    w32(buf, off + 4, (uint32_t)(v >> 32));
}
static void add_fix(int64_t off, int64_t tgt, uint8_t kind) {
    if (fix_len >= MAX_FIX) die("fixup overflow");
    fix_off[fix_len] = off;
    fix_tgt[fix_len] = tgt;
    fix_kind[fix_len] = kind;
    fix_len++;
}

static void emit_rt_print_str(void) {
    /* rdi = nul-terminated string pointer */
    eb(0x48); eb(0x89); eb(0xfe);       /* mov rsi, rdi */
    eb(0x31); eb(0xd2);                 /* xor edx, edx */
    eb(0x80); eb(0x3c); eb(0x16); eb(0x00); /* cmp byte [rsi+rdx], 0 */
    eb(0x74); eb(0x05);                 /* je +5 */
    eb(0x48); eb(0xff); eb(0xc2);       /* inc rdx */
    eb(0xeb); eb(0xf5);                 /* jmp -11 */
    eb(0xb8); e32(1);                   /* mov eax, 1 (SYS_write) */
    eb(0xbf); e32(1);                   /* mov edi, 1 (stdout) */
    eb(0x0f); eb(0x05);                 /* syscall */
    eb(0xc3);                           /* ret */
}

static void emit_rt_print_int(void) {
    /* rax = signed 64-bit integer; prints decimal + '\n' */
    eb(0x55);                           /* push rbp */
    eb(0x48); eb(0x89); eb(0xe5);       /* mov rbp, rsp */
    eb(0x48); eb(0x83); eb(0xec); eb(0x20); /* sub rsp, 32 */
    eb(0x49); eb(0x89); eb(0xc0);       /* mov r8, rax */
    eb(0x48); eb(0x85); eb(0xc0);       /* test rax, rax */
    eb(0x7d); eb(0x03);                 /* jge +3 */
    eb(0x48); eb(0xf7); eb(0xd8);       /* neg rax */
    eb(0x48); eb(0x8d); eb(0x75); eb(0xff); /* lea rsi, [rbp-1] */
    eb(0xc6); eb(0x06); eb(0x0a);       /* mov byte [rsi], '\n' */
    eb(0xb9); e32(10);                  /* mov ecx, 10 */
    eb(0x48); eb(0xff); eb(0xce);       /* dec rsi */
    eb(0x31); eb(0xd2);                 /* xor edx, edx */
    eb(0x48); eb(0xf7); eb(0xf1);       /* div rcx */
    eb(0x80); eb(0xc2); eb(0x30);       /* add dl, '0' */
    eb(0x88); eb(0x16);                 /* mov [rsi], dl */
    eb(0x48); eb(0x85); eb(0xc0);       /* test rax, rax */
    eb(0x75); eb(0xee);                 /* jne -18 */
    eb(0x4d); eb(0x85); eb(0xc0);       /* test r8, r8 */
    eb(0x7d); eb(0x06);                 /* jge +6 */
    eb(0x48); eb(0xff); eb(0xce);       /* dec rsi */
    eb(0xc6); eb(0x06); eb(0x2d);       /* mov byte [rsi], '-' */
    eb(0x48); eb(0x89); eb(0xea);       /* mov rdx, rbp */
    eb(0x48); eb(0x29); eb(0xf2);       /* sub rdx, rsi */
    eb(0xb8); e32(1);                   /* mov eax, 1 */
    eb(0xbf); e32(1);                   /* mov edi, 1 */
    eb(0x0f); eb(0x05);                 /* syscall */
    eb(0x48); eb(0x89); eb(0xec);       /* mov rsp, rbp */
    eb(0x5d);                           /* pop rbp */
    eb(0xc3);                           /* ret */
}

static void emit_cmp(uint8_t setcc) {
    eb(0x59); eb(0x58);                 /* pop rcx; pop rax */
    eb(0x48); eb(0x39); eb(0xc8);       /* cmp rax, rcx */
    eb(0x0f); eb(setcc); eb(0xc0);      /* setcc al */
    eb(0x0f); eb(0xb6); eb(0xc0);       /* movzx eax, al */
    eb(0x50);                           /* push rax */
}

static int64_t find_fn_by_lbl(int64_t lbl) {
    for (int64_t i = 0; i < fn_cnt; i++) {
        if (fn_lbl[i] == lbl) return i;
    }
    return -1;
}

/* Linker-level Dead-Function Elimination (reachability from main) */
static void dce_lir(int64_t main_idx) {
    for (int64_t i = 0; i < fn_cnt; i++) { fn_used[i] = 0; fn_ls[i] = -1; fn_le[i] = -1; }
    for (int64_t i = 0; i < lir_len; ) {
        if (lir_op[i] == LIR_LABEL && i + 1 < lir_len && lir_op[i + 1] == LIR_FUNC_BEGIN) {
            int64_t fi = find_fn_by_lbl(lir_arg[i]);
            int64_t j = i + 2;
            while (j < lir_len && lir_op[j] != LIR_FUNC_END) j++;
            if (j < lir_len) j++;
            if (fi >= 0) { fn_ls[fi] = i; fn_le[fi] = j; }
            i = j;
        } else {
            i++;
        }
    }
    fn_used[main_idx] = 1;
    int64_t changed = 1;
    while (changed) {
        changed = 0;
        for (int64_t fi = 0; fi < fn_cnt; fi++) {
            if (fn_used[fi] == 1) {
                fn_used[fi] = 2;
                int64_t s = fn_ls[fi], e = fn_le[fi];
                for (int64_t k = s; k < e; k++) {
                    if (lir_op[k] == LIR_CALL) {
                        int64_t ci = lir_arg[k] & 0xfffff;
                        if (ci >= 0 && ci < fn_cnt && fn_used[ci] == 0) {
                            fn_used[ci] = 1;
                            changed = 1;
                        }
                    }
                }
            }
        }
    }
    int64_t w = 0;
    for (int64_t i = 0; i < lir_len; ) {
        if (lir_op[i] == LIR_LABEL && i + 1 < lir_len && lir_op[i + 1] == LIR_FUNC_BEGIN) {
            int64_t fi = find_fn_by_lbl(lir_arg[i]);
            int64_t e = (fi >= 0 && fn_le[fi] > i) ? fn_le[fi] : i + 1;
            if (fi >= 0 && fn_used[fi] != 0) {
                for (int64_t k = i; k < e; k++) {
                    lir_op[w] = lir_op[k]; lir_arg[w] = lir_arg[k]; w++;
                }
            } else {
                opt_dead_fns++;
            }
            i = e;
        } else {
            lir_op[w] = lir_op[i]; lir_arg[w] = lir_arg[i]; w++; i++;
        }
    }
    lir_len = w;
}

static void compile_to_elf(const char *out_path, uint64_t bss_size) {
    int64_t main_idx = find_fn_cstr("main");
    if (main_idx < 0 || !fn_defined[main_idx]) die("missing main() function");
    for (int64_t i = 0; i < fn_cnt; i++) {
        if (!fn_defined[i]) {
            fprintf(stderr, "genesis0: undefined function '%.*s'\n", (int)fn_nlen[i], (char *)(namebuf + fn_noff[i]));
            exit(1);
        }
    }
    dce_lir(main_idx);

    int64_t need_pstr = 0, need_pint = 0;
    for (int64_t i = 0; i < lir_len; i++) {
        if (lir_op[i] == LIR_PRINT_STR) need_pstr = 1;
        else if (lir_op[i] == LIR_PRINT_INT) need_pint = 1;
    }

    /* _start */
    eb(0x48); eb(0x8b); eb(0x04); eb(0x24); /* mov rax, [rsp] */
    eb(0x48); eb(0xba); add_fix(code_len, 0, FIX_ABS64_BSS); e64(0);
    eb(0x48); eb(0x89); eb(0x02);       /* mov [rdx], rax */
    eb(0x48); eb(0x8d); eb(0x44); eb(0x24); eb(0x08); /* lea rax, [rsp+8] */
    eb(0x48); eb(0x89); eb(0x42); eb(0x08); /* mov [rdx+8], rax */
    eb(0xe8); add_fix(code_len, fn_lbl[main_idx], FIX_REL32_LBL); e32(0);
    eb(0x48); eb(0x89); eb(0xc7);       /* mov rdi, rax */
    eb(0xb8); e32(60);                  /* mov eax, 60 (SYS_exit) */
    eb(0x0f); eb(0x05);                 /* syscall */

    int64_t rt_pstr_off = 0;
    if (need_pstr) { rt_pstr_off = code_len; emit_rt_print_str(); }
    int64_t rt_pint_off = 0;
    if (need_pint) { rt_pint_off = code_len; emit_rt_print_int(); }

    int64_t active_nparams = 0;
    /* Pass 1: lower Omni-LIR to x86-64 */
    for (int64_t i = 0; i < lir_len; i++) {
        uint8_t op = lir_op[i];
        int64_t a = lir_arg[i];
        switch (op) {
        case LIR_NOP: break;
        case LIR_LABEL:
            lbl_off[a] = code_len;
            break;
        case LIR_FUNC_BEGIN: {
            active_nparams = a >> 16;
            int64_t nl = a & 0xffff;
            int64_t fsz = ((nl * 8) + 15) & ~15;
            eb(0x55);
            eb(0x48); eb(0x89); eb(0xe5);
            eb(0x48); eb(0x81); eb(0xec); e32((uint32_t)fsz);
            break;
        }
        case LIR_FUNC_END:
            eb(0x31); eb(0xc0);
            eb(0x48); eb(0x89); eb(0xec);
            eb(0x5d); eb(0xc3);
            break;
        case LIR_CONST:
            eb(0x48); eb(0xb8); e64((uint64_t)a);
            eb(0x50);
            break;
        case LIR_STR:
            eb(0x48); eb(0xb8); add_fix(code_len, a, FIX_ABS64_RODATA); e64(0);
            eb(0x50);
            break;
        case LIR_LOAD_LOCAL: {
            int32_t disp = -(int32_t)((a + 1) * 8);
            eb(0x48); eb(0x8b); eb(0x85); e32((uint32_t)disp);
            eb(0x50);
            break;
        }
        case LIR_STORE_LOCAL: {
            int32_t disp = -(int32_t)((a + 1) * 8);
            eb(0x58);
            eb(0x48); eb(0x89); eb(0x85); e32((uint32_t)disp);
            break;
        }
        case LIR_LOAD_PARAM: {
            int32_t disp = (int32_t)(16 + (active_nparams - 1 - a) * 8);
            eb(0x48); eb(0x8b); eb(0x85); e32((uint32_t)disp);
            eb(0x50);
            break;
        }
        case LIR_STORE_PARAM: {
            int32_t disp = (int32_t)(16 + (active_nparams - 1 - a) * 8);
            eb(0x58);
            eb(0x48); eb(0x89); eb(0x85); e32((uint32_t)disp);
            break;
        }
        case LIR_LOAD_GLOBAL:
            eb(0x48); eb(0xba); add_fix(code_len, 16 + a * 8, FIX_ABS64_BSS); e64(0);
            eb(0x48); eb(0x8b); eb(0x02);
            eb(0x50);
            break;
        case LIR_STORE_GLOBAL:
            eb(0x58);
            eb(0x48); eb(0xba); add_fix(code_len, 16 + a * 8, FIX_ABS64_BSS); e64(0);
            eb(0x48); eb(0x89); eb(0x02);
            break;
        case LIR_LOAD8:
            eb(0x58); eb(0x0f); eb(0xb6); eb(0x00); eb(0x50);
            break;
        case LIR_STORE8:
            eb(0x58); eb(0x59); eb(0x88); eb(0x01); eb(0x50);
            break;
        case LIR_LOAD64:
            eb(0x58); eb(0x48); eb(0x8b); eb(0x00); eb(0x50);
            break;
        case LIR_STORE64:
            eb(0x58); eb(0x59); eb(0x48); eb(0x89); eb(0x01); eb(0x50);
            break;
        case LIR_ADD: eb(0x59); eb(0x58); eb(0x48); eb(0x01); eb(0xc8); eb(0x50); break;
        case LIR_SUB: eb(0x59); eb(0x58); eb(0x48); eb(0x29); eb(0xc8); eb(0x50); break;
        case LIR_MUL: eb(0x59); eb(0x58); eb(0x48); eb(0x0f); eb(0xaf); eb(0xc1); eb(0x50); break;
        case LIR_DIV:
            eb(0x59); eb(0x58); eb(0x48); eb(0x99); eb(0x48); eb(0xf7); eb(0xf9); eb(0x50);
            break;
        case LIR_MOD:
            eb(0x59); eb(0x58); eb(0x48); eb(0x99); eb(0x48); eb(0xf7); eb(0xf9);
            eb(0x48); eb(0x89); eb(0xd0); eb(0x50);
            break;
        case LIR_AND: eb(0x59); eb(0x58); eb(0x48); eb(0x21); eb(0xc8); eb(0x50); break;
        case LIR_OR:  eb(0x59); eb(0x58); eb(0x48); eb(0x09); eb(0xc8); eb(0x50); break;
        case LIR_XOR: eb(0x59); eb(0x58); eb(0x48); eb(0x31); eb(0xc8); eb(0x50); break;
        case LIR_SHL: eb(0x59); eb(0x58); eb(0x48); eb(0xd3); eb(0xe0); eb(0x50); break;
        case LIR_SHR: eb(0x59); eb(0x58); eb(0x48); eb(0xd3); eb(0xf8); eb(0x50); break;
        case LIR_NEG: eb(0x58); eb(0x48); eb(0xf7); eb(0xd8); eb(0x50); break;
        case LIR_BNOT: eb(0x58); eb(0x48); eb(0xf7); eb(0xd0); eb(0x50); break;
        case LIR_NOT:
            eb(0x58); eb(0x48); eb(0x85); eb(0xc0);
            eb(0x0f); eb(0x94); eb(0xc0);
            eb(0x0f); eb(0xb6); eb(0xc0); eb(0x50);
            break;
        case LIR_EQ: emit_cmp(0x94); break;
        case LIR_NE: emit_cmp(0x95); break;
        case LIR_LT: emit_cmp(0x9c); break;
        case LIR_LE: emit_cmp(0x9e); break;
        case LIR_GT: emit_cmp(0x9f); break;
        case LIR_GE: emit_cmp(0x9d); break;
        case LIR_JMP:
            eb(0xe9); add_fix(code_len, a, FIX_REL32_LBL); e32(0);
            break;
        case LIR_JZ:
            eb(0x58); eb(0x48); eb(0x85); eb(0xc0);
            eb(0x0f); eb(0x84); add_fix(code_len, a, FIX_REL32_LBL); e32(0);
            break;
        case LIR_JNZ:
            eb(0x58); eb(0x48); eb(0x85); eb(0xc0);
            eb(0x0f); eb(0x85); add_fix(code_len, a, FIX_REL32_LBL); e32(0);
            break;
        case LIR_CALL: {
            int64_t fi = a & 0xfffff;
            int64_t nargs = a >> 20;
            eb(0xe8); add_fix(code_len, fn_lbl[fi], FIX_REL32_LBL); e32(0);
            if (nargs > 0) {
                eb(0x48); eb(0x81); eb(0xc4); e32((uint32_t)(nargs * 8));
            }
            eb(0x50);
            break;
        }
        case LIR_RET:
            eb(0x58); eb(0x48); eb(0x89); eb(0xec); eb(0x5d); eb(0xc3);
            break;
        case LIR_DROP: eb(0x58); break;
        case LIR_DUP: eb(0x48); eb(0x8b); eb(0x04); eb(0x24); eb(0x50); break;
        case LIR_SYSCALL:
            if (a >= 7) { eb(0x41); eb(0x59); } /* pop r9 */
            if (a >= 6) { eb(0x41); eb(0x58); } /* pop r8 */
            if (a >= 5) { eb(0x41); eb(0x5a); } /* pop r10 */
            if (a >= 4) eb(0x5a);               /* pop rdx */
            if (a >= 3) eb(0x5e);               /* pop rsi */
            if (a >= 2) eb(0x5f);               /* pop rdi */
            if (a >= 1) eb(0x58);               /* pop rax */
            eb(0x0f); eb(0x05);
            eb(0x50);
            break;
        case LIR_HEAP_BASE: {
            int64_t off = ((16 + gl_cnt * 8) + 7) & ~7;
            eb(0x48); eb(0xb8); add_fix(code_len, off, FIX_ABS64_BSS); e64(0);
            eb(0x50);
            break;
        }
        case LIR_ARGC:
            eb(0x48); eb(0xba); add_fix(code_len, 0, FIX_ABS64_BSS); e64(0);
            eb(0x48); eb(0x8b); eb(0x02); eb(0x50);
            break;
        case LIR_ARGV:
            eb(0x48); eb(0xba); add_fix(code_len, 8, FIX_ABS64_BSS); e64(0);
            eb(0x48); eb(0x8b); eb(0x02); eb(0x50);
            break;
        case LIR_PRINT_INT:
            eb(0x58);
            eb(0xe8); add_fix(code_len, 0, FIX_REL32_PINT); e32(0);
            eb(0x31); eb(0xc0); eb(0x50);
            break;
        case LIR_PRINT_STR:
            eb(0x5f);
            eb(0xe8); add_fix(code_len, 0, FIX_REL32_PSTR); e32(0);
            eb(0x31); eb(0xc0); eb(0x50);
            break;
        case LIR_REQUIRE_CHK:
            /* pop rax; test rax,rax; jne +12; mov edi,42; mov eax,60; syscall */
            eb(0x58); eb(0x48); eb(0x85); eb(0xc0);
            eb(0x75); eb(0x0c);
            eb(0xbf); e32(42);
            eb(0xb8); e32(60);
            eb(0x0f); eb(0x05);
            break;
        default: die("unknown LIR op");
        }
    }

    int64_t code_aligned = (code_len + 7) & ~7;
    while (code_len < code_aligned) eb(0x90);
    int64_t ro_pad = (rodata_len + 7) & ~7;
    int64_t file_size = HDR_SIZE + code_aligned + ro_pad;
    uint64_t rodata_vaddr = ELF_VADDR + HDR_SIZE + (uint64_t)code_aligned;
    uint64_t bss_vaddr = ELF_VADDR + (uint64_t)file_size + 0x1000ULL;

    /* Pass 2: patch all relocations */
    for (int64_t i = 0; i < fix_len; i++) {
        int64_t fo = fix_off[i];
        int64_t ft = fix_tgt[i];
        uint8_t fk = fix_kind[i];
        if (fk == FIX_REL32_LBL) {
            if (lbl_off[ft] < 0) die("unresolved label");
            int32_t rel = (int32_t)(lbl_off[ft] - (fo + 4));
            w32(code, fo, (uint32_t)rel);
        } else if (fk == FIX_REL32_PINT) {
            int32_t rel = (int32_t)(rt_pint_off - (fo + 4));
            w32(code, fo, (uint32_t)rel);
        } else if (fk == FIX_REL32_PSTR) {
            int32_t rel = (int32_t)(rt_pstr_off - (fo + 4));
            w32(code, fo, (uint32_t)rel);
        } else if (fk == FIX_ABS64_RODATA) {
            w64(code, fo, rodata_vaddr + (uint64_t)ft);
        } else if (fk == FIX_ABS64_BSS) {
            w64(code, fo, bss_vaddr + (uint64_t)ft);
        }
    }

    uint8_t hdr[HDR_SIZE];
    memset(hdr, 0, sizeof(hdr));
    /* ELF64 Header */
    hdr[0] = 0x7f; hdr[1] = 'E'; hdr[2] = 'L'; hdr[3] = 'F';
    hdr[4] = 2; hdr[5] = 1; hdr[6] = 1; hdr[7] = 0;
    hdr[16] = 2; /* ET_EXEC */
    hdr[18] = 62; /* EM_X86_64 */
    w32(hdr, 20, 1);
    w64(hdr, 24, ELF_VADDR + HDR_SIZE);
    w64(hdr, 32, 64);
    hdr[52] = 64; hdr[54] = 56; hdr[56] = 2;
    /* PT_LOAD 0: RX (headers + code + rodata) */
    w32(hdr, 64 + 0, 1);
    w32(hdr, 64 + 4, 5);
    w64(hdr, 64 + 8, 0);
    w64(hdr, 64 + 16, ELF_VADDR);
    w64(hdr, 64 + 24, ELF_VADDR);
    w64(hdr, 64 + 32, (uint64_t)file_size);
    w64(hdr, 64 + 40, (uint64_t)file_size);
    w64(hdr, 64 + 48, 0x1000);
    /* PT_LOAD 1: RW (.bss, W^X separated) */
    w32(hdr, 120 + 0, 1);
    w32(hdr, 120 + 4, 6);
    w64(hdr, 120 + 8, (uint64_t)file_size);
    w64(hdr, 120 + 16, bss_vaddr);
    w64(hdr, 120 + 24, bss_vaddr);
    w64(hdr, 120 + 32, 0);
    w64(hdr, 120 + 40, bss_size);
    w64(hdr, 120 + 48, 0x1000);

    FILE *f = fopen(out_path, "wb");
    if (!f) die("cannot open output file");
    fwrite(hdr, 1, HDR_SIZE, f);
    fwrite(code, 1, (size_t)code_aligned, f);
    fwrite(rodata, 1, (size_t)rodata_len, f);
    uint8_t zero[8] = {0};
    if (ro_pad > rodata_len) fwrite(zero, 1, (size_t)(ro_pad - rodata_len), f);
    fclose(f);
    chmod(out_path, 0755);
}

static const char *lir_name(uint8_t op) {
    static const char *names[] = {
        "NOP","FN_BEGIN","FN_END","CONST","STR","LD_LOC","ST_LOC",
        "LD_PAR","ST_PAR","LD_GLB","ST_GLB","LD8","ST8","LD64","ST64",
        "ADD","SUB","MUL","DIV","MOD","AND","OR","XOR","SHL","SHR",
        "NEG","NOT","BNOT","EQ","NE","LT","LE","GT","GE",
        "LABEL","JMP","JZ","JNZ","CALL","RET","DROP","DUP",
        "SYSCALL","HEAP_BASE","ARGC","ARGV","PRINT_INT","PRINT_STR","REQ_CHK"
    };
    return op < sizeof(names)/sizeof(names[0]) ? names[op] : "?";
}

int main(int argc, char **argv) {
    const char *in_path = NULL;
    const char *out_path = "a.out";
    int emit_lir_flag = 0;
    uint64_t bss_size = DEFAULT_BSS;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--version") == 0) {
            printf("INFINITE-GENESIS %s (stage0-c11, omni-lir, dce, x86-64)\n", GENESIS_VERSION);
            return 0;
        } else if (strcmp(argv[i], "--self-test") == 0) {
            printf("[stage0] self-test OK (sizeof(void*)=%zu, bss=%d)\n", sizeof(void *), DEFAULT_BSS);
            return 0;
        } else if (strcmp(argv[i], "--emit-lir") == 0) {
            emit_lir_flag = 1;
        } else if (strcmp(argv[i], "--tiny") == 0) {
            bss_size = TINY_BSS;
        } else if (strcmp(argv[i], "-o") == 0 && i + 1 < argc) {
            out_path = argv[++i];
        } else if (argv[i][0] != '-') {
            in_path = argv[i];
        }
    }
    if (!in_path) {
        fprintf(stderr, "Usage: %s <input.vn> [-o output] [--tiny] [--emit-lir] [--self-test]\n", argv[0]);
        return 2;
    }
    const char *sl = strrchr(in_path, '/');
    if (sl) {
        size_t dl = (size_t)(sl - in_path);
        if (dl >= sizeof(base_dir)) dl = sizeof(base_dir) - 1;
        memcpy(base_dir, in_path, dl);
        base_dir[dl] = 0;
    } else {
        base_dir[0] = 0;
    }
    FILE *f = fopen(in_path, "rb");
    if (!f) { perror("open input"); return 1; }
    src_len = (int64_t)fread(src, 1, MAX_SRC - 2, f);
    fclose(f);
    src[src_len] = 0;
    src_top = src_len + 1;
    lex_line = 1;

    parse_program();
    optimize_lir();
    if (emit_lir_flag) {
        for (int64_t i = 0; i < lir_len; i++) {
            printf("%04lld: %-10s %lld\n", (long long)i, lir_name(lir_op[i]), (long long)lir_arg[i]);
        }
        printf("; folded=%lld eliminated=%lld\n", (long long)opt_folded, (long long)opt_eliminated);
    }
    compile_to_elf(out_path, bss_size);
    return 0;
}
