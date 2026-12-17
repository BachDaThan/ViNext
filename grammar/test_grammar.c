#include "parser.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void) {
    const char *vi = "t\xe1\xba\xa1o h\xc3\xa0m tong a v\xc3\xa0 b tr\xe1\xba\xa3_v\xe1\xbb\x81 a c\xe1\xbb\x99ng b";
    const char *en = "create function tong a and b return a plus b";
    const char *ja = "\xe9\x96\xa2\xe6\x95\xb0 tong a \xe3\x81\xa8 b \xe8\xbf\x94\xe3\x81\x99 a \xe8\xb6\xb3\xe3\x81\x99 b";
    const char *ko = "\xed\x95\xa8\xec\x88\x98 tong a \xec\x99\x80 b \xeb\xb0\x98\xed\x99\x98 a \xeb\x8d\x94\xed\x95\x98\xea\xb8\xb0 b";

    gast_t avi, aen, aja, ako;
    glang_t lvi, len, lja, lko;
    assert(grammar_parse(vi, &avi, &lvi) == 0 && lvi == LANG_VI);
    assert(grammar_parse(en, &aen, &len) == 0 && len == LANG_EN);
    assert(grammar_parse(ja, &aja, &lja) == 0 && lja == LANG_JA);
    assert(grammar_parse(ko, &ako, &lko) == 0 && lko == LANG_KO);
    assert(grammar_ast_equal(&avi, &aen));
    assert(grammar_ast_equal(&avi, &aja));
    assert(grammar_ast_equal(&avi, &ako));
    assert(grammar_anchor_verify(&avi) == 1);

    char vn[256];
    assert(grammar_linearize(&avi, LANG_VINEXT, vn, sizeof(vn)) == 0);
    assert(strcmp(vn, "fn tong(a: i64, b: i64) -> i64 { return a + b; }") == 0);

    gast_t aif;
    assert(grammar_parse("n\xe1\xba\xbfu x l\xe1\xbb\x9bn_h\xc6\xa1n 10 th\xc3\xac in \"OK\"", &aif, NULL) == 0);
    assert(grammar_anchor_verify(&aif) == 1);

    gast_t aui;
    assert(grammar_parse("t\xe1\xba\xa1o n\xc3\xbat \"Run\" 40 60 160 44 \"#2563eb\"", &aui, NULL) == 0);
    assert(grammar_anchor_verify(&aui) == 1);

    printf("[grammar] Zero-LLM VI/EN/JA/KO parser + Anchor round-trip PASS (%s)\n", vn);
    return 0;
}
