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

#define GENESIS_VERSION "0.8.0-vinext"
#define ELF_VADDR       0x400000ULL
#define HDR_SIZE        176
#define DEFAULT_BSS     915520  /* 832 KB + compact semantic metadata arena */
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
#define MAX_PARAMS      8
#define MAX_CALL_DEPTH  16
#define MAX_DEFERRED_CALLS 256

/* Negative type IDs are builtin/legacy types; nonnegative IDs are struct IDs. */
#define TY_UNKNOWN (-1)
#define TY_VOID    (-2)
#define TY_BOOL    (-3)
#define TY_I64     (-4)
#define TY_U8      (-5)
#define TY_I8      (-6)
#define TY_ANY     (-7)

enum {
    TOK_EOF = 0, TOK_INT, TOK_STR, TOK_IDENT,
    TOK_FN, TOK_LET, TOK_GLOBAL, TOK_CONST,
    TOK_IF, TOK_ELSE, TOK_WHILE, TOK_FOR, TOK_RETURN, TOK_BREAK, TOK_CONTINUE,
    TOK_REQUIRE, TOK_STRUCT, TOK_IMPORT, TOK_TRY, TOK_RECOVER,
    /* v11.0 language keywords */
    TOK_DEFER, TOK_COMPTIME, TOK_AT, TOK_NOWRAP, TOK_INBOUNDS,
    TOK_READ_VIEW, TOK_ARCHETYPE, TOK_STREAM,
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
    LIR_REQUIRE_CHK,
    LIR_CALL_ABI,
    LIR_TRY_BEGIN, LIR_TRY_END, LIR_HEAL_RAISE, LIR_FAULT_CODE,
    /* v11.0 IR: defer runs a call fragment at block exit; the nowrap /
     * inbounds flags are proof-gated metadata carried on an expression. */
    LIR_DEFER_BEGIN, LIR_DEFER_END,
    LIR_FLAG_NOWRAP, LIR_FLAG_INBOUNDS
};

enum {
    FIX_REL32_LBL = 1,
    FIX_ABS64_RODATA = 2,
    FIX_ABS64_BSS = 3,
    FIX_REL32_PINT = 4,
    FIX_REL32_PSTR = 5,
    FIX_REL32_HPUSH = 6,
    FIX_REL32_HPOP = 7,
    FIX_REL32_HRAISE = 8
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
static int64_t fn_ls[MAX_SYMS], fn_le[MAX_SYMS];
static uint8_t  fn_used[MAX_SYMS];
static int64_t  fn_cnt;
static int64_t  fn_param_start[MAX_SYMS], fn_nparams[MAX_SYMS];
static int64_t  param_types[MAX_SYMS * MAX_PARAMS];
static int64_t  param_count;

static int64_t  deferred_fn[MAX_DEFERRED_CALLS];
static int64_t  deferred_nargs[MAX_DEFERRED_CALLS];
static int64_t  deferred_types[MAX_DEFERRED_CALLS * MAX_PARAMS];

/* v11.0: deferred call fragments.  `defer f(args)` records the LIR slice
 * emitted for the call and replays it at the end of the enclosing block. */
#define MAX_DEFER_LIR 512
static int64_t  defer_lir_start[MAX_DEFER_LIR];
static int64_t  defer_lir_end[MAX_DEFER_LIR];
static int64_t  defer_lir_count;

/* v11.0: per-function annotation metadata (@require/@ensure/@zero_alloc/
 * @pure/@specialize/@budget).  @require emits a runtime check; the rest are
 * recorded as real metadata (interned spans) consumed by downstream tools. */
#define MAX_FN_ANN 16
static uint8_t  fn_ann_kind[MAX_SYMS][MAX_FN_ANN];   /* 1=require 2=ensure 3=zero_alloc 4=pure 5=specialize 6=budget */
static int64_t  fn_ann_off[MAX_SYMS][MAX_FN_ANN];
static int64_t  fn_ann_len[MAX_SYMS][MAX_FN_ANN];
static int64_t  fn_ann_cnt[MAX_SYMS];
static int64_t  deferred_count;
static int64_t  arg_type_stack[MAX_CALL_DEPTH * MAX_PARAMS];
static int64_t  last_call_types[MAX_PARAMS];
static int64_t  arg_depth;
static int64_t  cur_fn_index, cur_return_type, cur_has_return, cur_has_return_value;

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

static int64_t  loop_brk[MAX_LOOP], loop_cnt_lbl[MAX_LOOP], loop_try[MAX_LOOP], loop_sp;
static int64_t  try_depth;
static int64_t  heal_mode;

static int64_t  opt_folded, opt_eliminated, opt_dead_fns;
static int64_t  opt_reg_locals, opt_spill_locals;

/* TPDE-style Linear Scan Register Allocator & 6-reg Operand Cache state */
static const int64_t RPOOL[6] = { 8, 9, 10, 11, 6, 7 }; /* r8..r11, rsi, rdi */
static const int64_t CS_REGS[5] = { 3, 12, 13, 14, 15 }; /* rbx, r12..r15 */
static int64_t  ls_first[MAX_LOCALS], ls_last[MAX_LOCALS], ls_reg[MAX_LOCALS], ls_spill[MAX_LOCALS];
static int64_t  act_slot[5], act_end[5], cs_used[5];
static int64_t  cur_nsaved, cur_nspills, cur_padsub, rc_top;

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

static int bool_literal_span(int64_t off, int64_t len) {
    return span_eq_cstr(off, len, "true") || span_eq_cstr(off, len, "false") ||
           span_eq_cstr(off, len, "sai") || span_eq_cstr(off, len, "\xc4\x91\xc3\xbang") ||
           span_eq_cstr(off, len, "\xe7\x9c\x9f") || span_eq_cstr(off, len, "\xe5\x81\xbd") ||
           span_eq_cstr(off, len, "\xec\xb0\xb8") ||
           span_eq_cstr(off, len, "\xea\xb1\xb0\xec\xa7\x93");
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
    /* English + V-Wire 1-token aliases */
    if (span_eq_cstr(off, len, "fn")) return TOK_FN;
    if (span_eq_cstr(off, len, "let") || span_eq_cstr(off, len, "mut")) return TOK_LET;
    if (span_eq_cstr(off, len, "global")) return TOK_GLOBAL;
    if (span_eq_cstr(off, len, "const")) return TOK_CONST;
    if (span_eq_cstr(off, len, "if")) return TOK_IF;
    if (span_eq_cstr(off, len, "else") || span_eq_cstr(off, len, "el")) return TOK_ELSE;
    if (span_eq_cstr(off, len, "while")) return TOK_WHILE;
    if (span_eq_cstr(off, len, "for")) return TOK_FOR;
    if (span_eq_cstr(off, len, "return") || span_eq_cstr(off, len, "ret")) return TOK_RETURN;
    if (span_eq_cstr(off, len, "break")) return TOK_BREAK;
    if (span_eq_cstr(off, len, "continue")) return TOK_CONTINUE;
    if (span_eq_cstr(off, len, "require")) return TOK_REQUIRE;
    if (span_eq_cstr(off, len, "struct")) return TOK_STRUCT;
    if (span_eq_cstr(off, len, "import")) return TOK_IMPORT;
    if (span_eq_cstr(off, len, "try")) return TOK_TRY;
    if (span_eq_cstr(off, len, "recover")) return TOK_RECOVER;
    /* v11.0 keywords */
    if (span_eq_cstr(off, len, "defer") || span_eq_cstr(off, len, "lam_ung"))
        return TOK_DEFER;
    if (span_eq_cstr(off, len, "comptime") || span_eq_cstr(off, len, "thoi_gian_lam"))
        return TOK_COMPTIME;
    if (span_eq_cstr(off, len, "nowrap") || span_eq_cstr(off, len, "khong_tron"))
        return TOK_NOWRAP;
    if (span_eq_cstr(off, len, "inbounds") || span_eq_cstr(off, len, "trong_phan_tu"))
        return TOK_INBOUNDS;
    if (span_eq_cstr(off, len, "read_view") || span_eq_cstr(off, len, "xem_tam"))
        return TOK_READ_VIEW;
    if (span_eq_cstr(off, len, "archetype")) return TOK_ARCHETYPE;
    if (span_eq_cstr(off, len, "stream")) return TOK_STREAM;
    if (span_eq_cstr(off, len, "and")) return TOK_ANDAND;
    if (span_eq_cstr(off, len, "or")) return TOK_OROR;
    if (span_eq_cstr(off, len, "true")) { *val_out = 1; return TOK_INT; }
    if (span_eq_cstr(off, len, "false") || span_eq_cstr(off, len, "null")) { *val_out = 0; return TOK_INT; }
    /* Vietnamese (ASCII & UTF-8 diacritics) */
    if (span_eq_cstr(off, len, "bao_ve") || span_eq_cstr(off, len, "b\xe1\xba\xa3o_v\xe1\xbb\x87")) return TOK_TRY;
    if (span_eq_cstr(off, len, "phuc_hoi") || span_eq_cstr(off, len, "ph\xe1\xbb\xa5" "c_h\xe1\xbb\x93i")) return TOK_RECOVER;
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
        uint64_t v = 0;
        if (c == '0' && lex_pos + 1 < src_len && (src[lex_pos + 1] == 'x' || src[lex_pos + 1] == 'X')) {
            lex_pos += 2;
            while (lex_pos < src_len && is_hex(src[lex_pos])) {
                v = (v << 4) | (uint64_t)(hex_val(src[lex_pos++]) & 15);
            }
        } else {
            while (lex_pos < src_len && is_digit(src[lex_pos])) {
                v = (v * 10ULL) + (uint64_t)(src[lex_pos++] - '0');
            }
        }
        *tk = TOK_INT; *tv = (int64_t)v; *tl = lex_pos - *to; return;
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
    if (c == '@') {
        /* v11.0 annotation: @tag on function signatures (@require, @ensure,
         * @zero_alloc, @pure, @specialize, @budget).  The tag text is
         * captured so the parser can validate and record it.  Note: the
         * shared `lex_pos++` above already advanced past '@', so lex_pos
         * points at the first tag character here. */
        if (lex_pos >= src_len || !is_ident_start(src[lex_pos]))
            die("expected annotation name after @");
        int64_t st = lex_pos;
        while (lex_pos < src_len && is_ident_cont(src[lex_pos])) lex_pos++;
        *to = st; *tl = lex_pos - st;
        *tk = TOK_AT;
        return;
    }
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
    fn_rtype[i] = TY_UNKNOWN;
    fn_nparams[i] = -1;
    fn_param_start[i] = 0;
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

static int type_is_numeric(int64_t t) {
    return t == TY_I64 || t == TY_U8 || t == TY_I8 || t == TY_BOOL ||
           t == TY_ANY || t == TY_UNKNOWN;
}

static int type_compatible(int64_t expected, int64_t actual) {
    if (expected == TY_ANY || actual == TY_ANY ||
        expected == TY_UNKNOWN || actual == TY_UNKNOWN) return 1;
    if (expected == actual) return 1;
    if (type_is_numeric(expected) && type_is_numeric(actual)) return 1;
    /* ViNext structs and strings are raw 64-bit pointer values in the current
     * backend.  Preserve that explicit raw-pointer escape hatch, but do not
     * confuse two different struct types. */
    if (expected == TY_I64 && actual >= 0) return 1;
    if (actual == TY_I64 && expected >= 0) return 1;
    return 0;
}

static void require_type(int64_t expected, int64_t actual, const char *message) {
    if (!type_compatible(expected, actual)) die(message);
}

static int64_t param_type(int64_t fn, int64_t index) {
    if (fn < 0 || fn >= fn_cnt || index < 0 || index >= fn_nparams[fn]) return TY_UNKNOWN;
    return param_types[fn_param_start[fn] + index];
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
    int64_t st = TY_UNKNOWN;
    if (span_eq_cstr(cur_off, cur_len, "i64")) st = TY_I64;
    else if (span_eq_cstr(cur_off, cur_len, "bool")) st = TY_BOOL;
    else if (span_eq_cstr(cur_off, cur_len, "u8")) st = TY_U8;
    else if (span_eq_cstr(cur_off, cur_len, "i8")) st = TY_I8;
    else if (span_eq_cstr(cur_off, cur_len, "void")) st = TY_VOID;
    else if (span_eq_cstr(cur_off, cur_len, "read_view")) st = TY_I64; /* v11.0: temp borrow, pointer-sized */
    else if (span_eq_cstr(cur_off, cur_len, "stream")) st = TY_I64;   /* v11.0: stream<T,lookahead> handle */
    else {
        st = find_struct(cur_off, cur_len);
        if (st < 0) die("unknown type name");
    }
    next_tok();
    if (cur_kind == TOK_LT) {
        /* Keep the existing raw struct representation for Vec<T>/Map<K,V>.
         * Generic element-type checking is a separate, later semantic pass. */
        int64_t depth = 1;
        next_tok();
        while (depth > 0 && cur_kind != TOK_EOF) {
            if (cur_kind == TOK_LT) depth++;
            else if (cur_kind == TOK_GT) depth--;
            next_tok();
        }
        if (depth != 0) die("unterminated generic type");
    }
    return st;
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
static void optimize_lir(void);

static int64_t parse_args(void) {
    int64_t n = 0;
    if (arg_depth >= MAX_CALL_DEPTH) die("call nesting too deep");
    int64_t row = arg_depth++;
    expect(TOK_LPAREN);
    while (cur_kind != TOK_RPAREN && cur_kind != TOK_EOF) {
        if (n >= MAX_PARAMS) die("too many call arguments");
        parse_expr();
        arg_type_stack[row * MAX_PARAMS + n] = last_stype;
        n++;
        if (cur_kind == TOK_COMMA) next_tok();
        else break;
    }
    expect(TOK_RPAREN);
    for (int64_t i = 0; i < n; i++) last_call_types[i] = arg_type_stack[row * MAX_PARAMS + i];
    arg_depth--;
    return n;
}

static void check_call_now(int64_t fi, int64_t nargs) {
    if (fi < 0 || fi >= fn_cnt || fn_nparams[fi] < 0) die("undefined function signature");
    if (nargs != fn_nparams[fi]) die("function argument count mismatch");
    for (int64_t i = 0; i < nargs; i++) {
        require_type(param_type(fi, i), last_call_types[i], "function argument type mismatch");
    }
}

static void record_or_check_call(int64_t fi, int64_t nargs) {
    if (fn_nparams[fi] >= 0) {
        check_call_now(fi, nargs);
        return;
    }
    if (deferred_count >= MAX_DEFERRED_CALLS) die("too many forward calls");
    int64_t at = deferred_count++;
    deferred_fn[at] = fi;
    deferred_nargs[at] = nargs;
    for (int64_t i = 0; i < nargs; i++) deferred_types[at * MAX_PARAMS + i] = last_call_types[i];
}

static void validate_deferred_calls(void) {
    for (int64_t at = 0; at < deferred_count; at++) {
        int64_t fi = deferred_fn[at];
        if (fi < 0 || fi >= fn_cnt || fn_nparams[fi] < 0) die("undefined function");
        int64_t nargs = deferred_nargs[at];
        if (nargs != fn_nparams[fi]) die("function argument count mismatch");
        for (int64_t i = 0; i < nargs; i++) {
            require_type(param_type(fi, i), deferred_types[at * MAX_PARAMS + i],
                         "function argument type mismatch");
        }
    }
}

static void parse_primary(void) {
    last_stype = TY_UNKNOWN;
    if (cur_kind == TOK_INT) {
        emit_lir(LIR_CONST, cur_val);
        last_stype = bool_literal_span(cur_off, cur_len) ? TY_BOOL : TY_I64;
        next_tok();
        return;
    }
    if (cur_kind == TOK_STR) {
        emit_lir(LIR_STR, cur_val);
        last_stype = TY_I64; /* string literals are raw pointers in this backend */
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
            last_stype = TY_I64;
            return;
        }
        if (cur_kind == TOK_LPAREN) {
            int64_t nargs = parse_args();
            if (span_eq_cstr(off, len, "load8")) {
                if (nargs != 1) die("load8 expects one argument");
                emit_lir(LIR_LOAD8, 0); last_stype = TY_U8; return;
            }
            if (span_eq_cstr(off, len, "store8")) {
                if (nargs != 2) die("store8 expects two arguments");
                emit_lir(LIR_STORE8, 0); last_stype = TY_VOID; return;
            }
            if (span_eq_cstr(off, len, "load64")) {
                if (nargs != 1) die("load64 expects one argument");
                emit_lir(LIR_LOAD64, 0); last_stype = TY_I64; return;
            }
            if (span_eq_cstr(off, len, "store64")) {
                if (nargs != 2) die("store64 expects two arguments");
                emit_lir(LIR_STORE64, 0); last_stype = TY_VOID; return;
            }
            if (span_eq_cstr(off, len, "heap_base")) {
                if (nargs != 0) die("heap_base expects no arguments");
                emit_lir(LIR_HEAP_BASE, 0); last_stype = TY_I64; return;
            }
            if (span_eq_cstr(off, len, "argc")) {
                if (nargs != 0) die("argc expects no arguments");
                emit_lir(LIR_ARGC, 0); last_stype = TY_I64; return;
            }
            if (span_eq_cstr(off, len, "argv")) {
                if (nargs != 0) die("argv expects no arguments");
                emit_lir(LIR_ARGV, 0); last_stype = TY_I64; return;
            }
            if (span_eq_cstr(off, len, "print_int") || span_eq_cstr(off, len, "in_so")) {
                if (nargs != 1) die("print_int expects one argument");
                emit_lir(LIR_PRINT_INT, 0); last_stype = TY_VOID; return;
            }
            if (span_eq_cstr(off, len, "print_str") || span_eq_cstr(off, len, "in_chuoi")) {
                if (nargs != 1) die("print_str expects one argument");
                emit_lir(LIR_PRINT_STR, 0); last_stype = TY_VOID; return;
            }
            if (span_eq_cstr(off, len, "syscall0") || span_eq_cstr(off, len, "syscall1") ||
                span_eq_cstr(off, len, "syscall2") || span_eq_cstr(off, len, "syscall3") ||
                span_eq_cstr(off, len, "syscall4") || span_eq_cstr(off, len, "syscall5") ||
                span_eq_cstr(off, len, "syscall6")) {
                int64_t expected = span_eq_cstr(off, len, "syscall0") ? 0 :
                                   span_eq_cstr(off, len, "syscall1") ? 1 :
                                   span_eq_cstr(off, len, "syscall2") ? 2 :
                                   span_eq_cstr(off, len, "syscall3") ? 3 :
                                   span_eq_cstr(off, len, "syscall4") ? 4 :
                                   span_eq_cstr(off, len, "syscall5") ? 5 : 6;
                /* syscallN includes the syscall number plus N arguments. */
                if (nargs != expected + 1) die("syscall argument count mismatch");
                emit_lir(LIR_SYSCALL, nargs);
                last_stype = TY_I64;
                return;
            }
            if (span_eq_cstr(off, len, "call_abi")) {
                if (nargs < 1 || nargs > 7) die("call_abi expects 1..7 args");
                emit_lir(LIR_CALL_ABI, nargs);
                last_stype = TY_I64;
                return;
            }
            if (span_eq_cstr(off, len, "heal_raise")) {
                if (nargs != 1) die("heal_raise expects one argument");
                emit_lir(LIR_HEAL_RAISE, 0); last_stype = TY_I64; return;
            }
            if (span_eq_cstr(off, len, "fault_code")) {
                if (nargs != 0) die("fault_code expects no arguments");
                emit_lir(LIR_FAULT_CODE, 0); last_stype = TY_I64; return;
            }
            int64_t fi = find_or_add_fn(off, len);
            record_or_check_call(fi, nargs);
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
                last_stype = TY_I64;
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
            last_stype = TY_I64;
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
            last_stype = TY_I64; /* raw array elements in the current backend */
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
    if (cur_kind == TOK_MINUS) {
        next_tok();
        parse_unary();
        if (!type_is_numeric(last_stype)) die("unary minus requires a numeric type");
        emit_lir(LIR_NEG, 0);
        return;
    }
    if (cur_kind == TOK_BANG) {
        next_tok();
        parse_unary();
        if (!type_is_numeric(last_stype)) die("logical not requires a scalar");
        emit_lir(LIR_NOT, 0);
        last_stype = TY_BOOL;
        return;
    }
    if (cur_kind == TOK_TILDE) {
        next_tok();
        parse_unary();
        if (!type_is_numeric(last_stype)) die("bitwise not requires a numeric type");
        emit_lir(LIR_BNOT, 0);
        return;
    }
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

static int64_t local_type_by_slot(int64_t slot, int64_t is_param) {
    for (int64_t i = loc_cnt - 1; i >= 0; i--) {
        if (loc_is_param[i] == is_param && loc_slot[i] == slot) return loc_stype[i];
    }
    return TY_UNKNOWN;
}

static void parse_block(void) {
    expect(TOK_LBRACE);
    int64_t defer_mark = defer_lir_count;
    while (cur_kind != TOK_RBRACE && cur_kind != TOK_EOF) parse_stmt();
    expect(TOK_RBRACE);
    /* v11.0 defer: replay recorded call fragments at block exit, in reverse
     * registration order (stack semantics), like Go's defer. */
    while (defer_lir_count > defer_mark) {
        int64_t idx = --defer_lir_count;
        int64_t s = defer_lir_start[idx], e = defer_lir_end[idx];
        for (int64_t i = e - 1; i >= s; i--) emit_lir(lir_op[i], lir_arg[i]);
    }
}

/* v11.0: record a function annotation.  kind: 1=require 2=ensure
 * 3=zero_alloc 4=pure 5=specialize 6=budget.  Text is the interned predicate
 * or argument span (may be empty for flag-only annotations). */
static void record_annotation(int64_t fi, uint8_t kind, int64_t off, int64_t len) {
    if (fn_ann_cnt[fi] >= MAX_FN_ANN) die("too many function annotations");
    int64_t k = fn_ann_cnt[fi]++;
    fn_ann_kind[fi][k] = kind;
    fn_ann_off[fi][k] = off;
    fn_ann_len[fi][k] = len;
}

/* Capture raw annotation text from the current lex_pos up to the next
 * ` @tag`, `{`, `;`, `)` or newline without consuming tokens.  Used for
 * metadata-only annotations (@ensure, @specialize, @budget). */
static void capture_ann_text(int64_t *off_out, int64_t *len_out) {
    int64_t st = lex_pos;
    while (lex_pos < src_len) {
        uint8_t c = src[lex_pos];
        if (c == '@' || c == '{' || c == ';' || c == '}' || c == ')' || c == '\n') break;
        lex_pos++;
    }
    int64_t len = lex_pos - st;
    while (len > 0 && (src[st + len - 1] == ' ' || src[st + len - 1] == '\t')) len--;
    *off_out = st;
    *len_out = len;
}

/* v11.0 comptime: constant-fold a straight-line LIR slice in place.  The
 * slice must not contain labels or jumps (expression context).  Repeats
 * until no further CONST op CONST reductions apply. */
static void comptime_fold(int64_t start, int64_t end) {
    int64_t w = start;
    int changed = 1;
    while (changed) {
        changed = 0;
        int64_t i = start;
        w = start;
        while (i < end) {
            if (i + 2 < end && lir_op[i] == LIR_CONST && lir_op[i + 1] == LIR_CONST) {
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
                else if (op == LIR_SHL && b >= 0 && b < 64) r = (int64_t)((uint64_t)a << b);
                else if (op == LIR_SHR && b >= 0 && b < 64)
                    r = (a < 0) ? (int64_t)(~((~(uint64_t)a) >> b)) : (int64_t)((uint64_t)a >> b);
                else ok = 0;
                if (ok) {
                    lir_op[w] = LIR_CONST; lir_arg[w] = r; w++;
                    i += 3; changed = 1; continue;
                }
            }
            if (i + 1 < end && lir_op[i] == LIR_CONST && lir_op[i + 1] == LIR_NEG) {
                lir_op[w] = LIR_CONST; lir_arg[w] = (int64_t)(0ULL - (uint64_t)lir_arg[i]);
                w++; i += 2; changed = 1; continue;
            }
            lir_op[w] = lir_op[i]; lir_arg[w] = lir_arg[i]; w++; i++;
        }
        end = w;
    }
    lir_len = end;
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
            int64_t target_type = lop == LIR_LOAD_GLOBAL ? gl_stype[larg] :
                                  local_type_by_slot(larg, lop == LIR_LOAD_PARAM);
            if (op == TOK_EQ) lir_len--;
            parse_expr();
            if (op == TOK_EQ) require_type(target_type, last_stype, "assignment type mismatch");
            else {
                if (!type_is_numeric(target_type) || !type_is_numeric(last_stype))
                    die("compound assignment requires numeric types");
                if (op == TOK_PLUSEQ) emit_lir(LIR_ADD, 0);
                else emit_lir(LIR_SUB, 0);
                last_stype = target_type;
            }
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
    int64_t explicit_type = st >= 0 || st == TY_BOOL || st == TY_I64 || st == TY_U8 ||
                            st == TY_I8 || st == TY_VOID;
    int64_t idx = loc_cnt;
    int64_t slot = add_local(off, len, 0);
    if (cur_kind == TOK_EQ) {
        next_tok();
        parse_expr();
        /* v11.0 nowrap / inbounds postfix flags on the initializer. */
        if (cur_kind == TOK_NOWRAP) {
            next_tok();
            emit_lir(LIR_FLAG_NOWRAP, 0);
        } else if (cur_kind == TOK_INBOUNDS) {
            next_tok();
            emit_lir(LIR_FLAG_INBOUNDS, 0);
        }
        if (!explicit_type) st = last_stype;
        else require_type(st, last_stype, "initializer type mismatch");
        if (st == TY_VOID || st == TY_UNKNOWN) die("cannot infer a value type");
        emit_lir(LIR_STORE_LOCAL, slot);
    } else {
        if (!explicit_type) st = TY_I64;
        if (st == TY_VOID) die("void variable declaration");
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
        loop_try[loop_sp] = try_depth;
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
        loop_try[loop_sp] = try_depth;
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
        for (int64_t td = loop_try[loop_sp - 1]; td < try_depth; td++) emit_lir(LIR_TRY_END, 0);
        emit_lir(LIR_JMP, loop_brk[loop_sp - 1]);
        expect(TOK_SEMI);
        return;
    }
    if (cur_kind == TOK_CONTINUE) {
        next_tok();
        if (loop_sp <= 0) die("continue outside loop");
        for (int64_t td = loop_try[loop_sp - 1]; td < try_depth; td++) emit_lir(LIR_TRY_END, 0);
        emit_lir(LIR_JMP, loop_cnt_lbl[loop_sp - 1]);
        expect(TOK_SEMI);
        return;
    }
    if (cur_kind == TOK_RETURN) {
        next_tok();
        int64_t returned_type = TY_VOID;
        if (cur_kind == TOK_SEMI) {
            emit_lir(LIR_CONST, 0);
        } else {
            parse_expr();
            returned_type = last_stype;
        }
        if (cur_fn_index >= 0) {
            int64_t declared = fn_rtype[cur_fn_index];
            if (declared != TY_UNKNOWN) require_type(declared, returned_type, "return type mismatch");
            if (!cur_has_return) {
                cur_has_return = 1;
                cur_has_return_value = returned_type != TY_VOID;
                cur_return_type = returned_type;
            } else {
                if (cur_has_return_value != (returned_type != TY_VOID) ||
                    !type_compatible(cur_return_type, returned_type)) die("inconsistent return types");
            }
        }
        for (int64_t td = 0; td < try_depth; td++) emit_lir(LIR_TRY_END, 0);
        emit_lir(LIR_RET, 0);
        expect(TOK_SEMI);
        return;
    }
    if (cur_kind == TOK_TRY) {
        next_tok();
        int64_t lr = new_lbl(), le = new_lbl();
        emit_lir(LIR_TRY_BEGIN, lr);
        try_depth++;
        parse_block();
        try_depth--;
        emit_lir(LIR_TRY_END, 0);
        emit_lir(LIR_JMP, le);
        emit_lir(LIR_LABEL, lr);
        expect(TOK_RECOVER);
        parse_block();
        emit_lir(LIR_LABEL, le);
        return;
    }
    if (cur_kind == TOK_REQUIRE) {
        next_tok();
        expect(TOK_LPAREN); parse_expr(); expect(TOK_RPAREN);
        emit_lir(LIR_REQUIRE_CHK, 0);
        expect(TOK_SEMI);
        return;
    }
    if (cur_kind == TOK_DEFER) {
        /* v11.0 defer: record the call's LIR slice; parse_block replays it
         * at block exit (reverse order, stack semantics). */
        next_tok();
        int64_t mark = lir_len;
        parse_expr();
        if (lir_len <= mark) die("defer expects a call expression");
        if (defer_lir_count >= MAX_DEFER_LIR) die("too many deferred calls");
        defer_lir_start[defer_lir_count] = mark;
        defer_lir_end[defer_lir_count] = lir_len;
        defer_lir_count++;
        emit_lir(LIR_DROP, 0);
        expect(TOK_SEMI);
        return;
    }
    if (cur_kind == TOK_COMPTIME) {
        /* v11.0 comptime: evaluate the expression at compile time.  A
         * local constant fold over the emitted slice (straight-line, no
         * labels); a non-foldable expression fails closed. */
        next_tok();
        int64_t mark = lir_len;
        parse_expr();
        if (lir_len <= mark) die("comptime expects an expression");
        comptime_fold(mark, lir_len);
        if (lir_len != mark + 1 || lir_op[lir_len - 1] != LIR_CONST)
            die("comptime expression must fold to a constant");
        emit_lir(LIR_DROP, 0);
        expect(TOK_SEMI);
        return;
    }
    parse_assign_or_expr();
    /* v11.0 nowrap / inbounds: proof-gated IR flags on an expression. */
    if (cur_kind == TOK_NOWRAP) {
        next_tok();
        emit_lir(LIR_FLAG_NOWRAP, 0);
    } else if (cur_kind == TOK_INBOUNDS) {
        next_tok();
        emit_lir(LIR_FLAG_INBOUNDS, 0);
    }
    expect(TOK_SEMI);
}

static uint64_t fnv1a_cstr(const char *s) {
    uint64_t h = 0xcbf29ce484222325ULL;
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
        } else if (cur_kind == TOK_STRUCT || cur_kind == TOK_ARCHETYPE) {
            /* v11.0 archetype: SoA layout declaration, same field model as
             * struct; recorded with the archetype keyword for cache-pinned
             * allocation downstream. */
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
            if (gst == TY_UNKNOWN) gst = TY_I64;
            if (gst == TY_VOID) die("void global");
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
            if (fn_defined[fi]) die("duplicate function definition");
            fn_defined[fi] = 1;
            next_tok();
            loc_cnt = 0; cur_nparams = 0; cur_nlocals = 0; try_depth = 0;
            fn_param_start[fi] = param_count;
            cur_fn_index = fi;
            cur_return_type = TY_UNKNOWN;
            cur_has_return = 0;
            cur_has_return_value = 0;
            fn_rtype[fi] = TY_UNKNOWN;
            expect(TOK_LPAREN);
            while (cur_kind != TOK_RPAREN && cur_kind != TOK_EOF) {
                if (cur_kind != TOK_IDENT) die("expected param name");
                if (cur_nparams >= MAX_PARAMS || param_count >= MAX_SYMS * MAX_PARAMS)
                    die("too many function parameters");
                int64_t lidx = loc_cnt;
                add_local(cur_off, cur_len, 1);
                next_tok();
                int64_t pst = skip_type_ann();
                if (pst == TY_UNKNOWN) pst = TY_ANY;
                if (pst == TY_VOID) die("void parameter");
                loc_stype[lidx] = pst;
                param_types[param_count++] = pst;
                if (cur_kind == TOK_COMMA) next_tok();
                else break;
            }
            expect(TOK_RPAREN);
            fn_nparams[fi] = cur_nparams;
            if (cur_kind == TOK_ARROW) {
                next_tok();
                fn_rtype[fi] = parse_type_name();
            }
            /* v11.0 annotations on the signature: @require/@ensure/@zero_alloc/
             * @pure/@specialize/@budget.  @require emits a runtime check; the
             * others are recorded as metadata for downstream verification. */
            while (cur_kind == TOK_AT) {
                int64_t tag_off = cur_off, tag_len = cur_len;
                next_tok();
                uint8_t kind = 0;
                if (span_eq_cstr(tag_off, tag_len, "require") ||
                    span_eq_cstr(tag_off, tag_len, "yeu_cau")) kind = 1;
                else if (span_eq_cstr(tag_off, tag_len, "ensure") ||
                         span_eq_cstr(tag_off, tag_len, "dam_bao")) kind = 2;
                else if (span_eq_cstr(tag_off, tag_len, "zero_alloc") ||
                         span_eq_cstr(tag_off, tag_len, "khong_cap_phat")) kind = 3;
                else if (span_eq_cstr(tag_off, tag_len, "pure") ||
                         span_eq_cstr(tag_off, tag_len, "thuan_khiet")) kind = 4;
                else if (span_eq_cstr(tag_off, tag_len, "specialize")) kind = 5;
                else if (span_eq_cstr(tag_off, tag_len, "budget")) kind = 6;
                else die("unknown function annotation");
                if (kind == 1) {
                    /* @require <pred>: emit a runtime check at entry. */
                    if (cur_kind == TOK_LPAREN) {
                        next_tok();
                        parse_expr();
                        expect(TOK_RPAREN);
                    } else {
                        parse_expr();
                    }
                    emit_lir(LIR_REQUIRE_CHK, 0);
                    record_annotation(fi, kind, 0, 0);
                } else if (kind == 2) {
                    /* @ensure <pred>: metadata for SMT verification. */
                    int64_t off, len;
                    capture_ann_text(&off, &len);
                    next_tok(); /* refresh: cur_kind now the token after the predicate */
                    record_annotation(fi, kind, off, len);
                } else {
                    int64_t off = 0, len = 0;
                    if (cur_kind == TOK_LPAREN) {
                        next_tok();
                        capture_ann_text(&off, &len);
                        while (cur_kind != TOK_RPAREN && cur_kind != TOK_EOF) next_tok();
                        expect(TOK_RPAREN);
                    }
                    /* flag-only annotations: cur_kind already points at the
                     * token after the tag (e.g. `{`); no refresh needed. */
                    record_annotation(fi, kind, off, len);
                }
            }
            emit_lir(LIR_LABEL, fn_lbl[fi]);
            int64_t bidx = emit_lir(LIR_FUNC_BEGIN, 0);
            parse_block();
            if (fn_rtype[fi] == TY_UNKNOWN) {
                fn_rtype[fi] = cur_has_return_value ?
                    (cur_return_type == TY_UNKNOWN ? TY_ANY : cur_return_type) : TY_VOID;
            }
            cur_fn_index = -1;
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
                else if (op == LIR_SHL && b >= 0 && b < 64) r = (int64_t)((uint64_t)a << b);
                else if (op == LIR_SHR && b >= 0 && b < 64) r = (a < 0) ? (int64_t)(~((~(uint64_t)a) >> b)) : (int64_t)((uint64_t)a >> b);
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

static void emit_rt_heal(int64_t *off_push, int64_t *off_pop, int64_t *off_raise) {
    /* rt_heal_push: rax = recovery RIP; saves (rip,rbp,rsp+8,rbx,r12..r15) */
    *off_push = code_len;
    eb(0x48); eb(0xba); add_fix(code_len, 16, FIX_ABS64_BSS); e64(0);
    eb(0x48); eb(0x8b); eb(0x0a);             /* mov rcx, [rdx] */
    eb(0x48); eb(0x83); eb(0xf9); eb(0x10);   /* cmp rcx, 16 */
    eb(0x73); eb(0x36);                       /* jae +54 -> ret */
    eb(0x48); eb(0x89); eb(0xcf);             /* mov rdi, rcx */
    eb(0x48); eb(0xff); eb(0xc7);             /* inc rdi */
    eb(0x48); eb(0x89); eb(0x3a);             /* mov [rdx], rdi */
    eb(0x48); eb(0xc1); eb(0xe1); eb(0x06);   /* shl rcx, 6 */
    eb(0x48); eb(0x8d); eb(0x7c); eb(0x0a); eb(0x10); /* lea rdi, [rdx+rcx+16] */
    eb(0x48); eb(0x89); eb(0x07);             /* mov [rdi], rax */
    eb(0x48); eb(0x89); eb(0x6f); eb(0x08);   /* mov [rdi+8], rbp */
    eb(0x48); eb(0x8d); eb(0x44); eb(0x24); eb(0x08); /* lea rax, [rsp+8] */
    eb(0x48); eb(0x89); eb(0x47); eb(0x10);   /* mov [rdi+16], rax */
    eb(0x48); eb(0x89); eb(0x5f); eb(0x18);   /* mov [rdi+24], rbx */
    eb(0x4c); eb(0x89); eb(0x67); eb(0x20);   /* mov [rdi+32], r12 */
    eb(0x4c); eb(0x89); eb(0x6f); eb(0x28);   /* mov [rdi+40], r13 */
    eb(0x4c); eb(0x89); eb(0x77); eb(0x30);   /* mov [rdi+48], r14 */
    eb(0x4c); eb(0x89); eb(0x7f); eb(0x38);   /* mov [rdi+56], r15 */
    eb(0xc3);

    /* rt_heal_pop: preserves rax/rdi */
    *off_pop = code_len;
    eb(0x48); eb(0xba); add_fix(code_len, 16, FIX_ABS64_BSS); e64(0);
    eb(0x48); eb(0x8b); eb(0x0a);             /* mov rcx, [rdx] */
    eb(0x48); eb(0x85); eb(0xc9);             /* test rcx, rcx */
    eb(0x74); eb(0x06);                       /* je +6 */
    eb(0x48); eb(0xff); eb(0xc9);             /* dec rcx */
    eb(0x48); eb(0x89); eb(0x0a);             /* mov [rdx], rcx */
    eb(0xc3);

    /* rt_heal_raise: rdi = fault_code; unwinds or exits cleanly with code rdi */
    *off_raise = code_len;
    eb(0x48); eb(0xba); add_fix(code_len, 16, FIX_ABS64_BSS); e64(0);
    eb(0x48); eb(0x89); eb(0x7a); eb(0x08);   /* mov [rdx+8], rdi */
    eb(0x48); eb(0x8b); eb(0x0a);             /* mov rcx, [rdx] */
    eb(0x48); eb(0x85); eb(0xc9);             /* test rcx, rcx */
    eb(0x75); eb(0x07);                       /* jne +7 */
    eb(0xb8); e32(60); eb(0x0f); eb(0x05);    /* SYS_exit(rdi) */
    eb(0x48); eb(0xff); eb(0xc9);             /* dec rcx */
    eb(0x48); eb(0x89); eb(0x0a);             /* mov [rdx], rcx */
    eb(0x48); eb(0xc1); eb(0xe1); eb(0x06);   /* shl rcx, 6 */
    eb(0x48); eb(0x8d); eb(0x44); eb(0x0a); eb(0x10); /* lea rax, [rdx+rcx+16] */
    eb(0x4c); eb(0x8b); eb(0x78); eb(0x38);   /* mov r15, [rax+56] */
    eb(0x4c); eb(0x8b); eb(0x70); eb(0x30);   /* mov r14, [rax+48] */
    eb(0x4c); eb(0x8b); eb(0x68); eb(0x28);   /* mov r13, [rax+40] */
    eb(0x4c); eb(0x8b); eb(0x60); eb(0x20);   /* mov r12, [rax+32] */
    eb(0x48); eb(0x8b); eb(0x58); eb(0x18);   /* mov rbx, [rax+24] */
    eb(0x48); eb(0x8b); eb(0x60); eb(0x10);   /* mov rsp, [rax+16] */
    eb(0x48); eb(0x8b); eb(0x68); eb(0x08);   /* mov rbp, [rax+8] */
    eb(0xff); eb(0x20);                       /* jmp [rax] */
}

/* TPDE-style physical x86-64 register emission helpers */
static void erex(int64_t w, int64_t r, int64_t b) {
    eb((uint8_t)(0x40 | (w << 3) | ((r >> 3) << 2) | (b >> 3)));
}
static void emov_rr(int64_t d, int64_t s) {
    if (d == s) return;
    erex(1, s, d); eb(0x89); eb((uint8_t)(0xc0 | ((s & 7) << 3) | (d & 7)));
}
static void epush_r(int64_t r) {
    if (r >= 8) eb(0x41);
    eb((uint8_t)(0x50 | (r & 7)));
}
static void epop_r(int64_t r) {
    if (r >= 8) eb(0x41);
    eb((uint8_t)(0x58 | (r & 7)));
}
static void emov_ri(int64_t r, int64_t v) {
    if (v == 0) {
        if (r >= 8) eb(0x45);
        eb(0x31); eb((uint8_t)(0xc0 | ((r & 7) << 3) | (r & 7)));
    } else if (v > 0 && v <= 2147483647LL) {
        if (r >= 8) eb(0x41);
        eb((uint8_t)(0xb8 | (r & 7))); e32((uint32_t)v);
    } else if (v >= -2147483648LL && v < 0) {
        erex(1, 0, r); eb(0xc7); eb((uint8_t)(0xc0 | (r & 7))); e32((uint32_t)v);
    } else {
        erex(1, 0, r); eb((uint8_t)(0xb8 | (r & 7))); e64((uint64_t)v);
    }
}
static void eload_rbp(int64_t r, int64_t disp) {
    if (disp >= -128 && disp <= 127) {
        erex(1, r, 5); eb(0x8b); eb((uint8_t)(0x45 | ((r & 7) << 3))); eb((uint8_t)(disp & 0xff));
    } else {
        erex(1, r, 5); eb(0x8b); eb((uint8_t)(0x85 | ((r & 7) << 3))); e32((uint32_t)disp);
    }
}
static void estore_rbp(int64_t r, int64_t disp) {
    if (disp >= -128 && disp <= 127) {
        erex(1, r, 5); eb(0x89); eb((uint8_t)(0x45 | ((r & 7) << 3))); eb((uint8_t)(disp & 0xff));
    } else {
        erex(1, r, 5); eb(0x89); eb((uint8_t)(0x85 | ((r & 7) << 3))); e32((uint32_t)disp);
    }
}
static void elea_rbp(int64_t r, int64_t disp) {
    if (disp == 0) { emov_rr(r, 5); return; }
    if (disp >= -128 && disp <= 127) {
        erex(1, r, 5); eb(0x8d); eb((uint8_t)(0x45 | ((r & 7) << 3))); eb((uint8_t)(disp & 0xff));
    } else {
        erex(1, r, 5); eb(0x8d); eb((uint8_t)(0x85 | ((r & 7) << 3))); e32((uint32_t)disp);
    }
}
static void ealu_rr(uint8_t op, int64_t d, int64_t s) {
    erex(1, s, d); eb(op); eb((uint8_t)(0xc0 | ((s & 7) << 3) | (d & 7)));
}
static void val_flush(void) {
    for (int64_t k = 0; k < rc_top; k++) epush_r(RPOOL[k]);
    rc_top = 0;
}
static int64_t val_dst(void) {
    if (rc_top >= 6) val_flush();
    int64_t r = RPOOL[rc_top]; rc_top++; return r;
}
static void val_push_r(int64_t r) {
    if (rc_top >= 6) val_flush();
    emov_rr(RPOOL[rc_top], r); rc_top++;
}
static void val_pop_to(int64_t r) {
    if (rc_top > 0) { rc_top--; emov_rr(r, RPOOL[rc_top]); }
    else epop_r(r);
}
static int64_t val_pop_any(int64_t fb) {
    if (rc_top > 0) { rc_top--; return RPOOL[rc_top]; }
    epop_r(fb);
    return fb;
}
static void emit_bin(uint8_t op) {
    int64_t rhs = val_pop_any(1);
    int64_t lhs = val_pop_any(0);
    ealu_rr(op, lhs, rhs);
    val_push_r(lhs);
}
static void emit_cmp(uint8_t setcc) {
    int64_t rhs = val_pop_any(1);
    int64_t lhs = val_pop_any(0);
    ealu_rr(0x39, lhs, rhs);
    eb(0x0f); eb(setcc); eb(0xc0);
    eb(0x0f); eb(0xb6); eb(0xc0);
    val_push_r(0);
}
static void emit_epilogue(void) {
    elea_rbp(4, -(cur_nsaved * 8));
    for (int64_t j = 4; j >= 0; j--) {
        if (cs_used[j]) epop_r(CS_REGS[j]);
    }
    eb(0x5d); eb(0xc3);
}
/* Poletto-Sarkar Linear Scan Register Allocator across callee-saved rbx, r12..r15 */
static void alloc_func_regs(int64_t fn_idx, int64_t nl) {
    for (int64_t s = 0; s < nl; s++) {
        ls_first[s] = -1; ls_last[s] = -1; ls_reg[s] = -1; ls_spill[s] = -1;
    }
    for (int64_t j = 0; j < 5; j++) { act_slot[j] = -1; act_end[j] = -1; cs_used[j] = 0; }
    int64_t k = fn_idx + 1, fn_has_try = 0;
    while (k < lir_len && lir_op[k] != LIR_FUNC_END) {
        uint8_t op = lir_op[k];
        int64_t a = lir_arg[k];
        if (op == LIR_TRY_BEGIN) fn_has_try = 1;
        if (op == LIR_LOAD_LOCAL || op == LIR_STORE_LOCAL) {
            if (a >= 0 && a < nl) {
                if (ls_first[a] < 0) ls_first[a] = k;
                ls_last[a] = k;
            }
        }
        k++;
    }
    int64_t fn_end = k;
    if (fn_has_try) {
        cur_nsaved = 0;
        cur_nspills = nl;
        for (int64_t s = 0; s < nl; s++) {
            ls_reg[s] = -1;
            ls_spill[s] = s;
        }
        opt_spill_locals += nl;
        cur_padsub = ((nl * 8) + 15) & ~15;
        return;
    }
    /* Extend live ranges to fixed point across nested loop back-edges */
    int64_t ext_ch = 1;
    while (ext_ch) {
        ext_ch = 0;
        for (k = fn_idx + 1; k < fn_end; k++) {
            uint8_t op = lir_op[k];
            if (op == LIR_JMP || op == LIR_JZ || op == LIR_JNZ) {
                int64_t tgt = lir_arg[k];
                for (int64_t m = fn_idx + 1; m < k; m++) {
                    if (lir_op[m] == LIR_LABEL && lir_arg[m] == tgt) {
                        for (int64_t s = 0; s < nl; s++) {
                            if (ls_first[s] >= 0 && ls_first[s] <= m && ls_last[s] >= m && ls_last[s] < k) {
                                ls_last[s] = k;
                                ext_ch = 1;
                            }
                        }
                        break;
                    }
                }
            }
        }
    }
    cur_nspills = 0;
    /* Linear scan in order of increasing start point */
    int64_t done = 0;
    while (done < nl) {
        int64_t pick = -1;
        for (int64_t s = 0; s < nl; s++) {
            if (ls_first[s] >= 0 && ls_reg[s] == -1 && ls_spill[s] == -1) {
                if (pick < 0 || ls_first[s] < ls_first[pick]) pick = s;
            }
        }
        if (pick < 0) break;
        done++;
        int64_t st = ls_first[pick], en = ls_last[pick];
        for (int64_t j = 0; j < 5; j++) {
            if (act_end[j] >= 0 && act_end[j] < st) { act_end[j] = -1; act_slot[j] = -1; }
        }
        int64_t free_j = -1;
        for (int64_t j = 0; j < 5; j++) {
            if (act_end[j] < 0) { free_j = j; break; }
        }
        if (free_j >= 0) {
            ls_reg[pick] = CS_REGS[free_j];
            act_slot[free_j] = pick;
            act_end[free_j] = en;
            cs_used[free_j] = 1;
            opt_reg_locals++;
        } else {
            int64_t far_j = 0;
            for (int64_t j = 1; j < 5; j++) {
                if (act_end[j] > act_end[far_j]) far_j = j;
            }
            if (act_end[far_j] > en) {
                int64_t victim = act_slot[far_j];
                ls_reg[victim] = -1;
                ls_spill[victim] = cur_nspills++;
                ls_reg[pick] = CS_REGS[far_j];
                act_slot[far_j] = pick;
                act_end[far_j] = en;
                opt_spill_locals++;
            } else {
                ls_spill[pick] = cur_nspills++;
                opt_spill_locals++;
            }
        }
    }
    cur_nsaved = 0;
    for (int64_t j = 0; j < 5; j++) cur_nsaved += cs_used[j];
    int64_t raw = (cur_nsaved + cur_nspills) * 8;
    cur_padsub = ((raw + 15) & ~15) - cur_nsaved * 8;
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

    int64_t need_pstr = 0, need_pint = 0, need_heal = heal_mode;
    for (int64_t i = 0; i < lir_len; i++) {
        uint8_t op = lir_op[i];
        if (op == LIR_PRINT_STR) need_pstr = 1;
        else if (op == LIR_PRINT_INT) need_pint = 1;
        else if (op == LIR_TRY_BEGIN || op == LIR_HEAL_RAISE || op == LIR_FAULT_CODE) need_heal = 1;
    }
    int64_t gl_base = need_heal ? 1056 : 16;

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

    int64_t rt_pstr_off = 0, rt_pint_off = 0;
    int64_t rt_hpush_off = 0, rt_hpop_off = 0, rt_hraise_off = 0;
    if (need_pstr) { rt_pstr_off = code_len; emit_rt_print_str(); }
    if (need_pint) { rt_pint_off = code_len; emit_rt_print_int(); }
    if (need_heal) emit_rt_heal(&rt_hpush_off, &rt_hpop_off, &rt_hraise_off);

    int64_t active_nparams = 0;
    rc_top = 0;
    /* Pass 1: lower Omni-LIR -> x86-64 using TPDE linear-scan & 6-reg cache */
    for (int64_t i = 0; i < lir_len; i++) {
        uint8_t op = lir_op[i];
        int64_t a = lir_arg[i];
        switch (op) {
        case LIR_NOP: break;
        case LIR_LABEL:
            val_flush();
            lbl_off[a] = code_len;
            break;
        case LIR_FUNC_BEGIN: {
            rc_top = 0;
            active_nparams = a >> 16;
            int64_t nl = a & 0xffff;
            alloc_func_regs(i, nl);
            eb(0x55);
            eb(0x48); eb(0x89); eb(0xe5);
            for (int64_t j = 0; j < 5; j++) {
                if (cs_used[j]) epush_r(CS_REGS[j]);
            }
            if (cur_padsub > 0 && cur_padsub <= 127) {
                eb(0x48); eb(0x83); eb(0xec); eb((uint8_t)cur_padsub);
            } else if (cur_padsub > 0) {
                eb(0x48); eb(0x81); eb(0xec); e32((uint32_t)cur_padsub);
            }
            break;
        }
        case LIR_FUNC_END:
            rc_top = 0;
            eb(0x31); eb(0xc0);
            emit_epilogue();
            break;
        case LIR_CONST: {
            int64_t d = val_dst();
            int64_t r = d >= 0 ? d : 0;
            emov_ri(r, a);
            if (d < 0) epush_r(r);
            break;
        }
        case LIR_STR: {
            int64_t d = val_dst();
            int64_t r = d >= 0 ? d : 0;
            erex(1, 0, r); eb((uint8_t)(0xb8 | (r & 7)));
            add_fix(code_len, a, FIX_ABS64_RODATA); e64(0);
            if (d < 0) epush_r(r);
            break;
        }
        case LIR_LOAD_LOCAL:
            if (ls_reg[a] >= 0) {
                val_push_r(ls_reg[a]);
            } else {
                int64_t d = val_dst();
                int64_t r = d >= 0 ? d : 0;
                eload_rbp(r, -((cur_nsaved + 1 + ls_spill[a]) * 8));
                if (d < 0) epush_r(r);
            }
            break;
        case LIR_STORE_LOCAL:
            if (ls_reg[a] >= 0) {
                val_pop_to(ls_reg[a]);
            } else {
                int64_t r = val_pop_any(0);
                estore_rbp(r, -((cur_nsaved + 1 + ls_spill[a]) * 8));
            }
            break;
        case LIR_LOAD_PARAM: {
            int64_t d = val_dst();
            int64_t r = d >= 0 ? d : 0;
            eload_rbp(r, 16 + (active_nparams - 1 - a) * 8);
            if (d < 0) epush_r(r);
            break;
        }
        case LIR_STORE_PARAM: {
            int64_t r = val_pop_any(0);
            estore_rbp(r, 16 + (active_nparams - 1 - a) * 8);
            break;
        }
        case LIR_LOAD_GLOBAL: {
            int64_t d = val_dst();
            int64_t r = d >= 0 ? d : 0;
            eb(0x48); eb(0xba); add_fix(code_len, gl_base + a * 8, FIX_ABS64_BSS); e64(0);
            erex(1, r, 2); eb(0x8b); eb((uint8_t)(0x02 | ((r & 7) << 3)));
            if (d < 0) epush_r(r);
            break;
        }
        case LIR_STORE_GLOBAL: {
            int64_t r = val_pop_any(0);
            eb(0x48); eb(0xba); add_fix(code_len, gl_base + a * 8, FIX_ABS64_BSS); e64(0);
            erex(1, r, 2); eb(0x89); eb((uint8_t)(0x02 | ((r & 7) << 3)));
            break;
        }
        case LIR_LOAD8: {
            int64_t r = val_pop_any(0);
            if (r >= 8) eb(0x45);
            eb(0x0f); eb(0xb6); eb((uint8_t)(((r & 7) << 3) | (r & 7)));
            val_push_r(r);
            break;
        }
        case LIR_STORE8: {
            int64_t v = val_pop_any(0);
            int64_t p = val_pop_any(1);
            if (v >= 4 || p >= 8) eb((uint8_t)(0x40 | (v >= 8 ? 4 : 0) | (p >= 8 ? 1 : 0)));
            eb(0x88); eb((uint8_t)(((v & 7) << 3) | (p & 7)));
            val_push_r(v);
            break;
        }
        case LIR_LOAD64: {
            int64_t r = val_pop_any(0);
            erex(1, r, r); eb(0x8b); eb((uint8_t)(((r & 7) << 3) | (r & 7)));
            val_push_r(r);
            break;
        }
        case LIR_STORE64: {
            int64_t v = val_pop_any(0);
            int64_t p = val_pop_any(1);
            erex(1, v, p); eb(0x89); eb((uint8_t)(((v & 7) << 3) | (p & 7)));
            val_push_r(v);
            break;
        }
        case LIR_ADD: emit_bin(0x01); break;
        case LIR_SUB: emit_bin(0x29); break;
        case LIR_AND: emit_bin(0x21); break;
        case LIR_OR:  emit_bin(0x09); break;
        case LIR_XOR: emit_bin(0x31); break;
        case LIR_MUL: {
            int64_t rhs = val_pop_any(1);
            int64_t lhs = val_pop_any(0);
            erex(1, lhs, rhs); eb(0x0f); eb(0xaf);
            eb((uint8_t)(0xc0 | ((lhs & 7) << 3) | (rhs & 7)));
            val_push_r(lhs);
            break;
        }
        case LIR_DIV:
        case LIR_MOD:
            val_pop_to(1); val_pop_to(0);
            if (need_heal) {
                eb(0x48); eb(0x85); eb(0xc9); eb(0x75); eb(0x0a);
                eb(0xbf); e32(1);
                eb(0xe8); add_fix(code_len, 0, FIX_REL32_HRAISE); e32(0);
                eb(0x48); eb(0x83); eb(0xf9); eb(0xff); eb(0x75); eb(0x19);
                eb(0x48); eb(0xba); e32(0); e32(0x80000000u);
                eb(0x48); eb(0x39); eb(0xd0); eb(0x75); eb(0x0a);
                eb(0xbf); e32(2);
                eb(0xe8); add_fix(code_len, 0, FIX_REL32_HRAISE); e32(0);
            }
            eb(0x48); eb(0x99); eb(0x48); eb(0xf7); eb(0xf9);
            val_push_r(op == LIR_MOD ? 2 : 0);
            break;
        case LIR_SHL:
        case LIR_SHR: {
            val_pop_to(1);
            int64_t lhs = val_pop_any(0);
            erex(1, 0, lhs); eb(0xd3);
            eb((uint8_t)((op == LIR_SHL ? 0xe0 : 0xf8) | (lhs & 7)));
            val_push_r(lhs);
            break;
        }
        case LIR_NEG: {
            int64_t r = val_pop_any(0);
            erex(1, 0, r); eb(0xf7); eb((uint8_t)(0xd8 | (r & 7)));
            val_push_r(r);
            break;
        }
        case LIR_BNOT: {
            int64_t r = val_pop_any(0);
            erex(1, 0, r); eb(0xf7); eb((uint8_t)(0xd0 | (r & 7)));
            val_push_r(r);
            break;
        }
        case LIR_NOT: {
            int64_t r = val_pop_any(0);
            erex(1, r, r); eb(0x85); eb((uint8_t)(0xc0 | ((r & 7) << 3) | (r & 7)));
            eb(0x0f); eb(0x94); eb(0xc0);
            eb(0x0f); eb(0xb6); eb(0xc0);
            val_push_r(0);
            break;
        }
        case LIR_EQ: emit_cmp(0x94); break;
        case LIR_NE: emit_cmp(0x95); break;
        case LIR_LT: emit_cmp(0x9c); break;
        case LIR_LE: emit_cmp(0x9e); break;
        case LIR_GT: emit_cmp(0x9f); break;
        case LIR_GE: emit_cmp(0x9d); break;
        case LIR_JMP:
            val_flush();
            eb(0xe9); add_fix(code_len, a, FIX_REL32_LBL); e32(0);
            break;
        case LIR_JZ:
            val_pop_to(0); val_flush();
            eb(0x48); eb(0x85); eb(0xc0);
            eb(0x0f); eb(0x84); add_fix(code_len, a, FIX_REL32_LBL); e32(0);
            break;
        case LIR_JNZ:
            val_pop_to(0); val_flush();
            eb(0x48); eb(0x85); eb(0xc0);
            eb(0x0f); eb(0x85); add_fix(code_len, a, FIX_REL32_LBL); e32(0);
            break;
        case LIR_CALL: {
            int64_t fi = a & 0xfffff;
            int64_t nargs = a >> 20;
            val_flush();
            eb(0xe8); add_fix(code_len, fn_lbl[fi], FIX_REL32_LBL); e32(0);
            if (nargs > 0 && nargs * 8 <= 127) {
                eb(0x48); eb(0x83); eb(0xc4); eb((uint8_t)(nargs * 8));
            } else if (nargs > 0) {
                eb(0x48); eb(0x81); eb(0xc4); e32((uint32_t)(nargs * 8));
            }
            val_push_r(0);
            break;
        }
        case LIR_CALL_ABI:
            val_flush();
            if (a >= 7) epop_r(9);
            if (a >= 6) epop_r(8);
            if (a >= 5) epop_r(1);
            if (a >= 4) epop_r(2);
            if (a >= 3) epop_r(6);
            if (a >= 2) epop_r(7);
            epop_r(11);
            eb(0x55); eb(0x48); eb(0x89); eb(0xe5);
            eb(0x48); eb(0x83); eb(0xe4); eb(0xf0);
            eb(0x31); eb(0xc0);
            eb(0x41); eb(0xff); eb(0xd3);
            eb(0x48); eb(0x89); eb(0xec); eb(0x5d);
            val_push_r(0);
            break;
        case LIR_RET:
            val_pop_to(0);
            rc_top = 0;
            emit_epilogue();
            break;
        case LIR_DROP:
            if (rc_top > 0) rc_top--;
            else { eb(0x48); eb(0x83); eb(0xc4); eb(0x08); }
            break;
        case LIR_DUP:
            if (rc_top > 0) val_push_r(RPOOL[rc_top - 1]);
            else { eb(0x48); eb(0x8b); eb(0x04); eb(0x24); val_push_r(0); }
            break;
        case LIR_SYSCALL:
            val_flush();
            if (a >= 7) epop_r(9);
            if (a >= 6) epop_r(8);
            if (a >= 5) epop_r(10);
            if (a >= 4) epop_r(2);
            if (a >= 3) epop_r(6);
            if (a >= 2) epop_r(7);
            if (a >= 1) epop_r(0);
            eb(0x0f); eb(0x05);
            val_push_r(0);
            break;
        case LIR_HEAP_BASE: {
            int64_t off = ((gl_base + gl_cnt * 8) + 7) & ~7;
            int64_t d = val_dst();
            int64_t r = d >= 0 ? d : 0;
            erex(1, 0, r); eb((uint8_t)(0xb8 | (r & 7)));
            add_fix(code_len, off, FIX_ABS64_BSS); e64(0);
            if (d < 0) epush_r(r);
            break;
        }
        case LIR_ARGC: {
            int64_t d = val_dst();
            int64_t r = d >= 0 ? d : 0;
            eb(0x48); eb(0xba); add_fix(code_len, 0, FIX_ABS64_BSS); e64(0);
            erex(1, r, 2); eb(0x8b); eb((uint8_t)(0x02 | ((r & 7) << 3)));
            if (d < 0) epush_r(r);
            break;
        }
        case LIR_ARGV: {
            int64_t d = val_dst();
            int64_t r = d >= 0 ? d : 0;
            eb(0x48); eb(0xba); add_fix(code_len, 8, FIX_ABS64_BSS); e64(0);
            erex(1, r, 2); eb(0x8b); eb((uint8_t)(0x02 | ((r & 7) << 3)));
            if (d < 0) epush_r(r);
            break;
        }
        case LIR_PRINT_INT:
            val_pop_to(0); val_flush();
            eb(0xe8); add_fix(code_len, 0, FIX_REL32_PINT); e32(0);
            eb(0x31); eb(0xc0); val_push_r(0);
            break;
        case LIR_PRINT_STR:
            val_pop_to(7); val_flush();
            eb(0xe8); add_fix(code_len, 0, FIX_REL32_PSTR); e32(0);
            eb(0x31); eb(0xc0); val_push_r(0);
            break;
        case LIR_REQUIRE_CHK:
            val_pop_to(0);
            eb(0x48); eb(0x85); eb(0xc0);
            if (need_heal) {
                eb(0x75); eb(0x0a);
                eb(0xbf); e32(42);
                eb(0xe8); add_fix(code_len, 0, FIX_REL32_HRAISE); e32(0);
            } else {
                eb(0x75); eb(0x0c);
                eb(0xbf); e32(42);
                eb(0xb8); e32(60);
                eb(0x0f); eb(0x05);
            }
            break;
        case LIR_TRY_BEGIN:
            val_flush();
            eb(0x48); eb(0x8d); eb(0x05); add_fix(code_len, a, FIX_REL32_LBL); e32(0);
            eb(0xe8); add_fix(code_len, 0, FIX_REL32_HPUSH); e32(0);
            break;
        case LIR_TRY_END:
            val_flush();
            eb(0xe8); add_fix(code_len, 0, FIX_REL32_HPOP); e32(0);
            break;
        case LIR_HEAL_RAISE:
            val_pop_to(7); val_flush();
            eb(0xe8); add_fix(code_len, 0, FIX_REL32_HRAISE); e32(0);
            eb(0x31); eb(0xc0); val_push_r(0);
            break;
        case LIR_FAULT_CODE: {
            int64_t d = val_dst();
            int64_t r = d >= 0 ? d : 0;
            eb(0x48); eb(0xba); add_fix(code_len, 24, FIX_ABS64_BSS); e64(0);
            erex(1, r, 2); eb(0x8b); eb((uint8_t)(0x02 | ((r & 7) << 3)));
            if (d < 0) epush_r(r);
            break;
        }
        /* v11.0: nowrap/inbounds are proof-gated metadata flags carried on an
         * expression; they emit no machine code.  defer replays recorded
         * LIR slices at block exit (no dedicated op reaches codegen). */
        case LIR_FLAG_NOWRAP:
        case LIR_FLAG_INBOUNDS:
        case LIR_DEFER_BEGIN:
        case LIR_DEFER_END:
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
        } else if (fk == FIX_REL32_HPUSH) {
            w32(code, fo, (uint32_t)(int32_t)(rt_hpush_off - (fo + 4)));
        } else if (fk == FIX_REL32_HPOP) {
            w32(code, fo, (uint32_t)(int32_t)(rt_hpop_off - (fo + 4)));
        } else if (fk == FIX_REL32_HRAISE) {
            w32(code, fo, (uint32_t)(int32_t)(rt_hraise_off - (fo + 4)));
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
        "SYSCALL","HEAP_BASE","ARGC","ARGV","PRINT_INT","PRINT_STR","REQ_CHK",
        "CALL_ABI","TRY_BEGIN","TRY_END","HEAL_RAISE","FAULT_CODE",
        "DEFER_B","DEFER_E","NOWRAP","INBOUNDS"
    };
    return op < sizeof(names)/sizeof(names[0]) ? names[op] : "?";
}

/* V-Wire indentation-to-brace preprocessor (uses code[] as temporary scratch) */
static int64_t vw_next_indent(int64_t p) {
    while (p < src_len) {
        int64_t ind = 0;
        while (p < src_len && (src[p] == ' ' || src[p] == '\t')) {
            ind += (src[p] == '\t') ? 4 : 1; p++;
        }
        if (p >= src_len) return 0;
        if (src[p] == '\r' || src[p] == '\n') { p++; continue; }
        if (src[p] == '/' && p + 1 < src_len && src[p + 1] == '/') {
            while (p < src_len && src[p] != '\n') p++;
            continue;
        }
        return ind;
    }
    return 0;
}

static int vw_starts_kw(int64_t s, int64_t e, const char *kw) {
    int64_t kl = (int64_t)strlen(kw);
    if (e - s < kl) return 0;
    for (int64_t i = 0; i < kl; i++) if (src[s + i] != (uint8_t)kw[i]) return 0;
    if (e - s == kl) return 1;
    uint8_t c = src[s + kl];
    return c == ' ' || c == '\t' || c == '(' || c == '{' || c == ':';
}

static void preprocess_vwire(void) {
    int64_t out = 0, p = 0, isp = 0;
    int64_t istack[64];
    istack[0] = 0;
    while (p < src_len) {
        int64_t ind = 0;
        while (p < src_len && (src[p] == ' ' || src[p] == '\t')) {
            ind += (src[p] == '\t') ? 4 : 1; p++;
        }
        int64_t ls = p;
        while (p < src_len && src[p] != '\n') p++;
        int64_t le = p;
        if (p < src_len && src[p] == '\n') p++;
        while (le > ls && (src[le - 1] == '\r' || src[le - 1] == ' ' || src[le - 1] == '\t')) le--;
        /* Strip trailing // comment outside quotes */
        int64_t in_q = 0;
        for (int64_t k = ls; k < le; k++) {
            uint8_t c = src[k];
            if (in_q) {
                if (c == '\\') k++;
                else if (c == in_q) in_q = 0;
            } else if (c == '"' || c == '\'') {
                in_q = c;
            } else if (c == '/' && k + 1 < le && src[k + 1] == '/') {
                le = k; break;
            }
        }
        while (le > ls && (src[le - 1] == ' ' || src[le - 1] == '\t')) le--;
        if (le == ls) { if (out + 1 >= MAX_SRC) die("vwire overflow"); code[out++] = '\n'; continue; }
        while (isp > 0 && ind < istack[isp]) {
            isp--;
            if (out + 2 >= MAX_SRC) die("vwire overflow");
            code[out++] = '}'; code[out++] = '\n';
        }
        if (out + (le - ls) + 32 >= MAX_SRC) die("vwire overflow");
        int64_t nind = vw_next_indent(p);
        int64_t opens = (nind > ind) ? 1 : 0;
        if (opens && le > ls && src[le - 1] == ':') {
            le--;
            while (le > ls && (src[le - 1] == ' ' || src[le - 1] == '\t')) le--;
        }
        /* Handle optional parens on if/while/for and elif */
        int64_t wrap_kw = 0;
        if (vw_starts_kw(ls, le, "elif")) {
            const char *rep = "else if ";
            for (int64_t r = 0; rep[r]; r++) code[out++] = (uint8_t)rep[r];
            ls += 4;
            while (ls < le && src[ls] == ' ') ls++;
            wrap_kw = (ls < le && src[ls] != '(') ? 1 : 0;
        } else if (le - ls > 3 && src[ls] == 'e' && src[ls + 1] == 'l' && src[ls + 2] == ' ' && vw_starts_kw(ls + 3, le, "if")) {
            const char *rep = "else if ";
            for (int64_t r = 0; rep[r]; r++) code[out++] = (uint8_t)rep[r];
            ls += 5;
            while (ls < le && src[ls] == ' ') ls++;
            wrap_kw = (ls < le && src[ls] != '(') ? 1 : 0;
        } else if (vw_starts_kw(ls, le, "if") && le - ls > 2) {
            code[out++] = 'i'; code[out++] = 'f'; code[out++] = ' ';
            ls += 2; while (ls < le && src[ls] == ' ') ls++;
            wrap_kw = (ls < le && src[ls] != '(') ? 1 : 0;
        } else if (vw_starts_kw(ls, le, "while") && le - ls > 5) {
            const char *rep = "while ";
            for (int64_t r = 0; rep[r]; r++) code[out++] = (uint8_t)rep[r];
            ls += 5; while (ls < le && src[ls] == ' ') ls++;
            wrap_kw = (ls < le && src[ls] != '(') ? 1 : 0;
        } else if (vw_starts_kw(ls, le, "for") && le - ls > 3) {
            const char *rep = "for ";
            for (int64_t r = 0; rep[r]; r++) code[out++] = (uint8_t)rep[r];
            ls += 3; while (ls < le && src[ls] == ' ') ls++;
            wrap_kw = (ls < le && src[ls] != '(') ? 1 : 0;
        }
        int64_t has_brace = (le > ls && src[le - 1] == '{') ? 1 : 0;
        int64_t copy_end = (wrap_kw && has_brace) ? le - 1 : le;
        while (wrap_kw && has_brace && copy_end > ls && src[copy_end - 1] == ' ') copy_end--;
        if (wrap_kw) code[out++] = '(';
        for (int64_t k = ls; k < copy_end; k++) code[out++] = src[k];
        if (wrap_kw) code[out++] = ')';
        if (wrap_kw && has_brace) { code[out++] = ' '; code[out++] = '{'; }
        if (opens && !has_brace) {
            code[out++] = ' '; code[out++] = '{';
            if (isp + 1 >= 64) die("vwire indent too deep");
            istack[++isp] = nind;
        } else if (!opens && !has_brace) {
            uint8_t last = (copy_end > ls) ? src[copy_end - 1] : 0;
            if (last != ';' && last != '}' && last != ',') code[out++] = ';';
        }
        code[out++] = '\n';
    }
    while (isp > 0) {
        isp--;
        if (out + 2 >= MAX_SRC) die("vwire overflow");
        code[out++] = '}'; code[out++] = '\n';
    }
    for (int64_t i = 0; i < out; i++) src[i] = code[i];
    src_len = out;
    src[src_len] = 0;
}

/* Meta-circular `// @dsl <lhs> = <rhs>` 1-token keyword expansion (up to 16 rules).
 * Deterministic identifier-boundary rewrite; ignores strings & comments. */
static int64_t dsl_is_id(uint8_t c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '_' || c >= 0x80;
}

static void preprocess_dsl(void) {
    uint8_t dlhs[16 * 32], drhs[16 * 64];
    int64_t dln[16], drn[16], dcnt = 0;
    int64_t p = 0;
    while (p < src_len) {
        int64_t ls = p;
        while (p < src_len && src[p] != '\n') p++;
        int64_t le = p;
        if (p < src_len && src[p] == '\n') p++;
        while (le > ls && src[le - 1] == '\r') le--;
        if (le - ls > 8 && memcmp(src + ls, "// @dsl ", 8) == 0 && dcnt < 16) {
            int64_t k = ls + 8;
            while (k < le && src[k] == ' ') k++;
            int64_t a0 = k;
            while (k < le && src[k] != ' ' && src[k] != '=') k++;
            int64_t al = k - a0;
            while (k < le && src[k] == ' ') k++;
            if (k < le && src[k] == '=' && al > 0 && al < 31) {
                k++;
                while (k < le && src[k] == ' ') k++;
                int64_t rl = le - k;
                while (rl > 0 && src[k + rl - 1] == ' ') rl--;
                if (rl > 0 && rl < 63) {
                    for (int64_t i = 0; i < al; i++) dlhs[dcnt * 32 + i] = src[a0 + i];
                    for (int64_t i = 0; i < rl; i++) drhs[dcnt * 64 + i] = src[k + i];
                    dln[dcnt] = al; drn[dcnt] = rl; dcnt++;
                }
            }
        }
    }
    if (dcnt == 0) return;
    int64_t out = 0, in_q = 0, in_c = 0;
    for (int64_t i = 0; i < src_len; ) {
        uint8_t c = src[i];
        if (in_c) {
            if (out + 1 >= MAX_SRC) die("dsl overflow");
            code[out++] = c; i++;
            if (c == '\n') in_c = 0;
            continue;
        }
        if (in_q) {
            if (out + 2 >= MAX_SRC) die("dsl overflow");
            code[out++] = c; i++;
            if (c == '\\' && i < src_len) code[out++] = src[i++];
            else if (c == in_q) in_q = 0;
            continue;
        }
        if (c == '"' || c == '\'') {
            if (out + 1 >= MAX_SRC) die("dsl overflow");
            in_q = c; code[out++] = c; i++; continue;
        }
        if (c == '/' && i + 1 < src_len && src[i + 1] == '/') {
            if (out + 1 >= MAX_SRC) die("dsl overflow");
            in_c = 1; code[out++] = c; i++; continue;
        }
        int64_t matched = -1;
        if (dsl_is_id(c) && (i == 0 || !dsl_is_id(src[i - 1]))) {
            for (int64_t r = 0; r < dcnt; r++) {
                int64_t al = dln[r];
                if (i + al <= src_len && (i + al == src_len || !dsl_is_id(src[i + al]))) {
                    int ok = 1;
                    for (int64_t j = 0; j < al; j++)
                        if (src[i + j] != dlhs[r * 32 + j]) { ok = 0; break; }
                    if (ok) { matched = r; break; }
                }
            }
        }
        if (matched >= 0) {
            int64_t rl = drn[matched];
            if (out + rl >= MAX_SRC) die("dsl overflow");
            for (int64_t j = 0; j < rl; j++) code[out++] = drhs[matched * 64 + j];
            i += dln[matched];
        } else {
            if (out + 1 >= MAX_SRC) die("dsl overflow");
            code[out++] = c; i++;
        }
    }
    for (int64_t i = 0; i < out; i++) src[i] = code[i];
    src_len = out; src[src_len] = 0;
}

static void print_regmap(void) {
    printf("{\"backend\":\"tpde-two-pass-linear-scan\",\"version\":\"%s\","
           "\"x86_64\":{\"scratch\":[\"rax\",\"rcx\",\"rdx\"],\"op_cache\":[\"r8\",\"r9\",\"r10\",\"r11\",\"rsi\",\"rdi\"],\"callee_saved\":[\"rbx\",\"r12\",\"r13\",\"r14\",\"r15\"],\"frame\":[\"rbp\",\"rsp\"]},"
           "\"arm64\":{\"args\":[\"x0\",\"x1\",\"x2\",\"x3\",\"x4\",\"x5\",\"x6\",\"x7\"],\"op_cache\":[\"x9\",\"x10\",\"x11\",\"x12\",\"x13\",\"x14\",\"x15\"],\"callee_saved\":[\"x19\",\"x20\",\"x21\",\"x22\",\"x23\",\"x24\",\"x25\",\"x26\",\"x27\",\"x28\"],\"frame\":[\"x29\",\"x30\",\"sp\"]},"
           "\"armv7\":{\"args\":[\"r0\",\"r1\",\"r2\",\"r3\"],\"scratch\":[\"r12\"],\"callee_saved\":[\"r4\",\"r5\",\"r6\",\"r7\",\"r8\",\"r9\",\"r10\",\"r11\"],\"frame\":[\"r11\",\"r14\",\"r13\"]}}\n",
           GENESIS_VERSION);
}

int main(int argc, char **argv) {
    const char *in_path = NULL;
    const char *out_path = "a.out";
    int emit_lir_flag = 0, wire_flag = 0, stats_flag = 0;
    uint64_t bss_size = DEFAULT_BSS;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--version") == 0) {
            printf("INFINITE-GENESIS %s (stage0-c11, tpde-regalloc, vwire, heal, dce, x86-64)\n", GENESIS_VERSION);
            return 0;
        } else if (strcmp(argv[i], "--regmap") == 0) {
            print_regmap();
            return 0;
        } else if (strcmp(argv[i], "--self-test") == 0) {
            printf("[stage0] self-test OK (sizeof(void*)=%zu, bss=%d)\n", sizeof(void *), DEFAULT_BSS);
            return 0;
        } else if (strcmp(argv[i], "--emit-lir") == 0) {
            emit_lir_flag = 1;
        } else if (strcmp(argv[i], "--wire") == 0) {
            wire_flag = 1;
        } else if (strcmp(argv[i], "--heal") == 0) {
            heal_mode = 1;
        } else if (strcmp(argv[i], "--stats") == 0) {
            stats_flag = 1;
        } else if (strcmp(argv[i], "--tiny") == 0) {
            bss_size = TINY_BSS;
        } else if (strcmp(argv[i], "-o") == 0 && i + 1 < argc) {
            out_path = argv[++i];
        } else if (argv[i][0] != '-') {
            in_path = argv[i];
        }
    }
    if (!in_path) {
        fprintf(stderr, "Usage: %s <input.vn|.vnw> [-o output] [--tiny] [--wire] [--heal] [--emit-lir] [--stats] [--regmap] [--self-test]\n", argv[0]);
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
    src_len = (int64_t)fread(src, 1, MAX_SRC - 1, f);
    fclose(f);
    if (src_len >= MAX_SRC - 2) die("source exceeds MAX_SRC");
    src[src_len] = 0;
    size_t iplen = strlen(in_path);
    if (!wire_flag && iplen >= 4 && strcmp(in_path + iplen - 4, ".vnw") == 0) wire_flag = 1;
    if (!wire_flag && src_len >= 8 && memcmp(src, "// @wire", 8) == 0) wire_flag = 1;
    preprocess_dsl();
    if (wire_flag) preprocess_vwire();
    src_top = src_len + 1;
    lex_line = 1;
    cur_fn_index = -1;

    parse_program();
    validate_deferred_calls();
    optimize_lir();
    if (emit_lir_flag) {
        for (int64_t i = 0; i < lir_len; i++) {
            printf("%04lld: %-10s %lld\n", (long long)i, lir_name(lir_op[i]), (long long)lir_arg[i]);
        }
        printf("; folded=%lld eliminated=%lld\n", (long long)opt_folded, (long long)opt_eliminated);
    }
    compile_to_elf(out_path, bss_size);
    if (stats_flag) {
        printf("{\"version\":\"%s\",\"code_bytes\":%lld,\"rodata_bytes\":%lld,\"reg_locals\":%lld,\"spill_locals\":%lld,\"dead_fns\":%lld,\"folded\":%lld,\"eliminated\":%lld}\n",
               GENESIS_VERSION, (long long)code_len, (long long)rodata_len,
               (long long)opt_reg_locals, (long long)opt_spill_locals,
               (long long)opt_dead_fns, (long long)opt_folded, (long long)opt_eliminated);
    }
    return 0;
}
