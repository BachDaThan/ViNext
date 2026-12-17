/*
 * ViNext v3.1 — Opt-In Anonymous Crash Telemetry Reporter
 * Strictly opt-in: NEVER writes or transmits telemetry unless opt_in == 1.
 * Privacy-first: scrubs home paths, tokens/API keys, IPv4 addresses & emails;
 * never collects hostnames, usernames, MACs, env vars, or raw user prompts.
 * Signal capture uses strictly async-signal-safe syscalls (open/write/close/_exit).
 */
#ifndef VINEXT_CRASH_TELEMETRY_H
#define VINEXT_CRASH_TELEMETRY_H

#include "security.h"
#include <stddef.h>
#include <stdint.h>

#define CT_SNAP_MAGIC   0x52434e56u /* "VNCR" */
#define CT_SNAP_VERSION 1u

typedef enum {
    CT_OK = 0,
    CT_ERR_NOT_OPT_IN = -1,
    CT_ERR_PARAM = -2,
    CT_ERR_IO = -3,
    CT_ERR_FORMAT = -4,
    CT_ERR_OVERFLOW = -5
} ct_status_t;

typedef struct {
    uint32_t magic;
    uint32_t version;
    int32_t  signum;
    int32_t  exit_code;
    int32_t  fault_var;
    char     component[32];
    char     detail[160];
    tt_dbg_t trace;
} ct_snapshot_t;

/* Compile-time anonymized OS & CPU arch identifiers (no hostname/username) */
const char *ct_platform_os(void);
const char *ct_platform_arch(void);
const char *ct_signal_name(int signum);

/* Scrub PII/secrets (paths, tokens, IPv4, email) into dst */
void ct_sanitize(const char *src, char *dst, size_t cap);

/* Deterministic 16-hex deduplication fingerprint via SHA3-256 */
void ct_fingerprint(const ct_snapshot_t *snap, char out_hex[17]);

/* Save/load compact binary snapshot (opt_in must be 1 for save) */
int ct_save_snapshot(int opt_in, const char *path, const ct_snapshot_t *snap);
int ct_load_snapshot(const char *path, ct_snapshot_t *snap);

/* Format anonymized GitHub Issues JSON payload with dedup marker & TT trace */
int ct_format_issue_json(int opt_in, const ct_snapshot_t *snap, char *out, size_t cap, size_t *out_len);

/* Install async-signal-safe crash handlers (refuses if opt_in != 1).
 * dbg_ptr and snap_path must remain valid while handlers are active. */
int ct_install_handlers(int opt_in, const char *snap_path, const char *component, const tt_dbg_t *dbg_ptr);

#endif
