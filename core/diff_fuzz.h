#ifndef GENESIS_DIFF_FUZZ_H
#define GENESIS_DIFF_FUZZ_H

#include <stdint.h>

typedef struct {
    uint64_t seed;
    int      total_cases;        /* total random functions + standalone programs tested */
    int      batched_programs;   /* number of multi-function ELF64 binaries compiled */
    int      standalone_programs;/* number of single-program ELF64 binaries compiled */
    int      passed_cases;
    int      failed_cases;
    int      stage0_mismatches;  /* stage0 stdout != oracle */
    int      stage2_mismatches;  /* stage2 stdout != oracle */
    int      elf_mismatches;     /* stage0 ELF bytes != stage2 ELF bytes */
    int      compile_errors;
    int      lang_counts[4];     /* EN, VI, JA, KO */
    int      regressions_saved;
    double   elapsed_ms;
    char     first_repro[256];
} fuzz_stats_t;

/*
 * Run 3-way differential fuzzing:
 *   Oracle 1: exact C11 two's-complement evaluator
 *   Oracle 2: ref_compiler (e.g. build/genesis_stage0)
 *   Oracle 3: compiler     (e.g. build/genesis_compiler, self-hosted)
 * Also checks byte-for-byte ELF64 equality between Oracle 2 and Oracle 3.
 * Returns 0 if 0 failures, non-zero if any discrepancy was found.
 */
int diff_fuzz_run(const char *compiler, const char *ref_compiler,
                  int num_cases, int num_standalone, uint64_t seed,
                  const char *regress_dir, fuzz_stats_t *stats);

int diff_fuzz_write_json(const fuzz_stats_t *s, const char *path);

#endif
