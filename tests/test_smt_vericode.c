#include "core/smt.h"
#include "core/vericode.h"

#include <assert.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static void test_sat(void) {
    sat_solver_t s;
    int clause[2] = { 1, 1 };
    sat_init(&s, 1);
    assert(sat_add_clause(&s, clause, 1) == 0);
    clause[0] = -1;
    assert(sat_add_clause(&s, clause, 1) == 0);
    assert(sat_solve(&s) == 0);

    sat_init(&s, 1);
    clause[0] = 1; clause[1] = -1;
    assert(sat_add_clause(&s, clause, 2) == 0);
    assert(sat_solve(&s) == 1);
    assert(s.model[1] == 0 || s.model[1] == 1);

    sat_init(&s, 1);
    clause[0] = 2;
    assert(sat_add_clause(&s, clause, 1) == -1);
    clause[0] = 0;
    assert(sat_add_clause(&s, clause, 1) == -1);
    assert(sat_add_clause(&s, NULL, 1) == -1);
    assert(sat_add_clause(&s, clause, -1) == -1);
}

static void test_difference_logic(void) {
    dl_solver_t d;
    dl_init(&d, 2);
    assert(dl_add_ge(&d, 1, 5) == 0);
    assert(dl_add_le(&d, 1, 3) == 0);
    assert(dl_check_sat(&d) == 0);

    dl_init(&d, 2);
    assert(dl_add_ge(&d, 1, 0) == 0);
    assert(dl_add_le(&d, 1, 9) == 0);
    assert(dl_check_sat(&d) == 1);
    assert(dl_prove_diff(&d, 1, 0, 9) == 1);
    assert(dl_prove_diff(&d, 1, 0, 8) == 0);
    assert(dl_prove_bounds(&d, 1, 0, 0, 10) == 1);
    assert(dl_prove_bounds(&d, 1, 0, 1, 10) == 0);
    assert(dl_prove_loop_bounds(0, 1, 10, 1, 10) == 1);
    assert(dl_prove_loop_bounds(0, 1, 10, 0, 10) == 0);
    assert(dl_prove_loop_bounds(-1, 1, 10, 1, 10) == 0);
    assert(dl_prove_loop_bounds(9, -1, 0, 1, 10) == 1);
    assert(dl_add_diff(&d, -1, 1, 0) == -1);
    assert(dl_add_diff(&d, 1, 3, 0) == -1);

    dl_init(&d, 1);
    assert(dl_add_le(&d, 1, INT64_MAX) == 0);
    assert(dl_add_ge(&d, 1, INT64_MIN) == 0);
    assert(dl_check_sat(&d) == 1);
    assert(dl_prove_diff(&d, 1, 0, INT64_MAX) == 0);
}

static void expect_not_proved(const char *src) {
    vericode_report_t report;
    vericode_status_t status = vericode_verify_source(src, &report);
    assert(status != VC_PROVED);
}

static void test_vericode(void) {
    vericode_report_t report;
    const char *good =
        "// @intent: Increment non-negative index\n"
        "// @require: x >= 0\n"
        "// @require: x < 100\n"
        "// @ensure: ret >= 1\n"
        "// @ensure: ret <= 100\n"
        "fn inc(x) {\n  return x + 1;\n}\n";
    assert(vericode_verify_source(good, &report) == VC_PROVED);
    assert(report.ensures_proved == 2);

    const char *bad =
        "// @require: x >= 0\n"
        "// @ensure: ret >= 5\n"
        "fn inc(x) {\n  return x + 1;\n}\n";
    assert(vericode_verify_source(bad, &report) == VC_REFUTED);
    assert(report.counterexample[0] != '\0');

    expect_not_proved(
        "// @require: x >= 0\n"
        "// @require: this is not a predicate\n"
        "// @ensure: ret >= 0\n"
        "fn f(x) {\nreturn x;\n}\n");
    expect_not_proved(
        "// @require: x >= 0\n"
        "// @ensure: ret >= 0\n"
        "// @ensure: ret >\n"
        "fn f(x) {\nreturn x;\n}\n");
    expect_not_proved(
        "// @require: x >= 0\n"
        "// @ensure: ret >= 0\n"
        "fn f(x) {\nreturn x;\n}\n"
        "this line is not a recognized contract or assignment\n");
    expect_not_proved(
        "// @require: x >= 0\n"
        "// @ensure: ret >= 0\n"
        "fn f(x) { return x; }\n");
}

int main(void) {
    test_sat();
    test_difference_logic();
    test_vericode();
    puts("SMT/vericode regression: PASS");
    return 0;
}
