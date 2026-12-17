/* Unified CLI utility bridging /core, /grammar, /targets for MCP & scripting */
#include "cache_blake3.h"
#include "smt.h"
#include "../grammar/parser.h"
#include "../targets/targets.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void print_json_escaped(const char *s) {
    putchar('"');
    for (; *s; s++) {
        if (*s == '"') fputs("\\\"", stdout);
        else if (*s == '\\') fputs("\\\\", stdout);
        else if (*s == '\n') fputs("\\n", stdout);
        else if (*s == '\r') fputs("\\r", stdout);
        else if (*s == '\t') fputs("\\t", stdout);
        else putchar(*s);
    }
    putchar('"');
}

int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "Usage: genesis_cli <hash|parse|prove-diff|emit-verilog|emit-c> ...\n");
        return 2;
    }
    if (strcmp(argv[1], "hash") == 0 && argc >= 3) {
        uint8_t out[32]; char hex[65];
        b3_hash(argv[2], strlen(argv[2]), out);
        b3_to_hex(out, hex);
        printf("{\"algorithm\":\"blake3\",\"hex\":\"%s\"}\n", hex);
        return 0;
    }
    if (strcmp(argv[1], "parse") == 0 && argc >= 3) {
        gast_t ast; glang_t lang;
        if (grammar_parse(argv[2], &ast, &lang) != 0) {
            printf("{\"ok\":false,\"error\":\"unrecognized grammar phrase\"}\n");
            return 1;
        }
        char vn[512], en[512], vi[512], ja[512], ko[512];
        grammar_linearize(&ast, LANG_VINEXT, vn, sizeof(vn));
        grammar_linearize(&ast, LANG_EN, en, sizeof(en));
        grammar_linearize(&ast, LANG_VI, vi, sizeof(vi));
        grammar_linearize(&ast, LANG_JA, ja, sizeof(ja));
        grammar_linearize(&ast, LANG_KO, ko, sizeof(ko));
        int anchor = grammar_anchor_verify(&ast);
        printf("{\"ok\":true,\"detected\":\"%s\",\"anchor_verified\":%s,\"vinext\":",
               grammar_lang_name(lang), anchor ? "true" : "false");
        print_json_escaped(vn);
        fputs(",\"translations\":{\"en\":", stdout); print_json_escaped(en);
        fputs(",\"vi\":", stdout); print_json_escaped(vi);
        fputs(",\"ja\":", stdout); print_json_escaped(ja);
        fputs(",\"ko\":", stdout); print_json_escaped(ko);
        fputs("}}\n", stdout);
        return 0;
    }
    /* prove-diff <lo1> <hi1> <bound_c>: given lo1 <= x1 <= hi1, prove x1 <= bound_c */
    if (strcmp(argv[1], "prove-diff") == 0 && argc >= 5) {
        int64_t lo = strtoll(argv[2], NULL, 10);
        int64_t hi = strtoll(argv[3], NULL, 10);
        int64_t c  = strtoll(argv[4], NULL, 10);
        dl_solver_t d; dl_init(&d, 1);
        dl_add_ge(&d, 1, lo);
        dl_add_le(&d, 1, hi);
        int sat = dl_check_sat(&d);
        int proved = sat ? dl_prove_diff(&d, 1, 0, c) : 0;
        printf("{\"premises_sat\":%s,\"proved\":%s,\"query\":\"x <= %lld given %lld <= x <= %lld\"}\n",
               sat ? "true" : "false", proved ? "true" : "false",
               (long long)c, (long long)lo, (long long)hi);
        return 0;
    }
    if (strcmp(argv[1], "emit-verilog") == 0 && argc >= 4) {
        char buf[1024];
        if (emit_verilog_alu(argv[2], argv[3][0], buf, sizeof(buf)) != 0) return 1;
        fputs(buf, stdout);
        return 0;
    }
    if (strcmp(argv[1], "emit-c") == 0 && argc >= 4) {
        char buf[512];
        if (emit_c_kernel(argv[2], argv[3][0], buf, sizeof(buf)) != 0) return 1;
        fputs(buf, stdout);
        return 0;
    }
    return 2;
}
