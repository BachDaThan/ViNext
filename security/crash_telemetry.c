/*
 * ViNext v3.1 — Opt-In Anonymous Crash Telemetry Reporter (C11 + POSIX)
 */
#define _POSIX_C_SOURCE 200809L
#include "crash_telemetry.h"
#include <ctype.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

const char *ct_platform_os(void) {
#if defined(ESP_PLATFORM)
    return "esp32-freertos";
#elif defined(_WIN32)
    return "windows";
#elif defined(__APPLE__)
    return "macos";
#elif defined(__ANDROID__)
    return "android";
#elif defined(__linux__)
    return "linux";
#else
    return "unknown";
#endif
}

const char *ct_platform_arch(void) {
#if defined(__x86_64__) || defined(_M_X64)
    return "x86_64";
#elif defined(__aarch64__) || defined(_M_ARM64)
    return "aarch64";
#elif defined(__arm__) || defined(_M_ARM)
    return "armv7";
#elif defined(__riscv) && (__riscv_xlen == 64)
    return "riscv64";
#elif defined(__XTENSA__)
    return "xtensa";
#elif defined(__wasm32__)
    return "wasm32";
#else
    return "unknown";
#endif
}

const char *ct_signal_name(int sig) {
    switch (sig) {
    case 0: return "NONE";
    case SIGSEGV: return "SIGSEGV";
    case SIGABRT: return "SIGABRT";
    case SIGFPE:  return "SIGFPE";
    case SIGBUS:  return "SIGBUS";
    case SIGILL:  return "SIGILL";
    default:      return "SIGNAL";
    }
}

static int is_tok_char(unsigned char c) {
    return isalnum(c) || c == '_' || c == '-' || c == '.' || c == '/';
}

static int ci_starts_with(const char *s, const char *pfx) {
    while (*pfx) {
        if (tolower((unsigned char)*s) != tolower((unsigned char)*pfx)) return 0;
        s++; pfx++;
    }
    return 1;
}

static int match_ipv4(const char *s, size_t *len_out) {
    const char *p = s;
    for (int oct = 0; oct < 4; oct++) {
        if (oct > 0) { if (*p != '.') return 0; p++; }
        if (!isdigit((unsigned char)*p)) return 0;
        int val = 0, d = 0;
        while (isdigit((unsigned char)*p) && d < 3) { val = val * 10 + (*p - '0'); p++; d++; }
        if (val > 255 || isdigit((unsigned char)*p)) return 0;
    }
    if (isalnum((unsigned char)*p) || *p == '.') return 0;
    *len_out = (size_t)(p - s);
    return 1;
}

static int match_email(const char *s, size_t *len_out) {
    const char *p = s;
    while (isalnum((unsigned char)*p) || *p == '.' || *p == '_' || *p == '+' || *p == '-') p++;
    if (p == s || *p != '@') return 0;
    p++;
    const char *dom = p;
    int dots = 0;
    while (isalnum((unsigned char)*p) || *p == '-' || *p == '.') { if (*p == '.') dots++; p++; }
    if (p == dom || dots == 0) return 0;
    *len_out = (size_t)(p - s);
    return 1;
}

static void emit_lit(char *dst, size_t cap, size_t *w, const char *lit) {
    while (*lit && *w + 1 < cap) dst[(*w)++] = *lit++;
}

void ct_sanitize(const char *src, char *dst, size_t cap) {
    if (!dst || cap == 0) return;
    if (!src) { dst[0] = '\0'; return; }
    static const char *const SECRET_PFX[] = {
        "github_pat_", "ghp_", "gho_", "ghu_", "ghs_", "AIza", "hf_", "sk-"
    };
    static const char *const KV_PFX[] = {
        "api_key=", "apikey=", "password=", "passwd=", "token=", "secret=", "psk=", "bearer "
    };
    size_t w = 0;
    const char *p = src;
    while (*p && w + 1 < cap) {
        size_t ml = 0;
        /* Home directories */
        if (strncmp(p, "/home/", 6) == 0 || strncmp(p, "/Users/", 7) == 0) {
            p += (p[1] == 'h') ? 6 : 7;
            while (*p && *p != '/' && !isspace((unsigned char)*p) && *p != '"' && *p != '\'') p++;
            emit_lit(dst, cap, &w, "<HOME>");
            continue;
        }
        if (ci_starts_with(p, "C:\\Users\\")) {
            p += 9;
            while (*p && *p != '\\' && *p != '/' && !isspace((unsigned char)*p)) p++;
            emit_lit(dst, cap, &w, "<HOME>");
            continue;
        }
        /* Known token prefixes */
        int hit = 0;
        for (size_t k = 0; k < sizeof(SECRET_PFX) / sizeof(SECRET_PFX[0]); k++) {
            size_t pl = strlen(SECRET_PFX[k]);
            if (strncmp(p, SECRET_PFX[k], pl) == 0 && isalnum((unsigned char)p[pl])) {
                p += pl;
                while (is_tok_char((unsigned char)*p)) p++;
                emit_lit(dst, cap, &w, "<REDACTED>");
                hit = 1;
                break;
            }
        }
        if (hit) continue;
        /* Key=value secrets */
        for (size_t k = 0; k < sizeof(KV_PFX) / sizeof(KV_PFX[0]); k++) {
            size_t pl = strlen(KV_PFX[k]);
            if (ci_starts_with(p, KV_PFX[k])) {
                for (size_t i = 0; i < pl && w + 1 < cap; i++) dst[w++] = p[i];
                p += pl;
                while (*p && !isspace((unsigned char)*p) && *p != '&' && *p != ',' && *p != '"' && *p != '\'') p++;
                emit_lit(dst, cap, &w, "<REDACTED>");
                hit = 1;
                break;
            }
        }
        if (hit) continue;
        /* Email addresses */
        if (match_email(p, &ml)) {
            emit_lit(dst, cap, &w, "<EMAIL>");
            p += ml;
            continue;
        }
        /* IPv4 addresses */
        if ((p == src || !isalnum((unsigned char)p[-1])) && match_ipv4(p, &ml)) {
            emit_lit(dst, cap, &w, "<IP>");
            p += ml;
            continue;
        }
        dst[w++] = (*p == '\r' || *p == '\n') ? ' ' : *p;
        p++;
    }
    dst[w] = '\0';
}

void ct_fingerprint(const ct_snapshot_t *snap, char out_hex[17]) {
    char buf[512];
    char comp[32], lbls[256] = "";
    ct_sanitize(snap->component, comp, sizeof(comp));
    int start = snap->trace.total_ticks > 3 ? snap->trace.total_ticks - 3 : 0;
    size_t lp = 0;
    for (int i = start; i < snap->trace.total_ticks && i < TT_MAX_STEPS; i++) {
        char cl[48];
        ct_sanitize(snap->trace.log[i].label, cl, sizeof(cl));
        int n = snprintf(lbls + lp, sizeof(lbls) - lp, "%s%s", lp ? "|" : "", cl);
        if (n < 0 || lp + (size_t)n >= sizeof(lbls)) break;
        lp += (size_t)n;
    }
    int n = snprintf(buf, sizeof(buf), "v3.1|%s|%s|%d|%d|%s",
                     comp, ct_signal_name(snap->signum), snap->exit_code, snap->fault_var, lbls);
    if (n < 0) n = 0;
    if ((size_t)n >= sizeof(buf)) n = (int)sizeof(buf) - 1;
    uint8_t h[32];
    sha3_256((const uint8_t *)buf, (size_t)n, h);
    char full[65];
    keccak_hex(h, 32, full);
    memcpy(out_hex, full, 16);
    out_hex[16] = '\0';
}

int ct_save_snapshot(int opt_in, const char *path, const ct_snapshot_t *snap) {
    if (!opt_in) return CT_ERR_NOT_OPT_IN;
    if (!path || !snap) return CT_ERR_PARAM;
    FILE *f = fopen(path, "wb");
    if (!f) return CT_ERR_IO;
    int ok = fwrite(snap, sizeof(*snap), 1, f) == 1;
    fclose(f);
    return ok ? CT_OK : CT_ERR_IO;
}

int ct_load_snapshot(const char *path, ct_snapshot_t *snap) {
    if (!path || !snap) return CT_ERR_PARAM;
    FILE *f = fopen(path, "rb");
    if (!f) return CT_ERR_IO;
    size_t nr = fread(snap, sizeof(*snap), 1, f);
    fclose(f);
    if (nr != 1) return CT_ERR_FORMAT;
    if (snap->magic != CT_SNAP_MAGIC || snap->version != CT_SNAP_VERSION) return CT_ERR_FORMAT;
    if (snap->trace.total_ticks < 0 || snap->trace.total_ticks > TT_MAX_STEPS) return CT_ERR_FORMAT;
    if (snap->trace.cur_tick < 0 || snap->trace.cur_tick > snap->trace.total_ticks)
        snap->trace.cur_tick = snap->trace.total_ticks;
    snap->component[sizeof(snap->component) - 1] = '\0';
    snap->detail[sizeof(snap->detail) - 1] = '\0';
    for (int i = 0; i < snap->trace.total_ticks; i++)
        snap->trace.log[i].label[sizeof(snap->trace.log[i].label) - 1] = '\0';
    return CT_OK;
}

static int json_escape(const char *src, char *dst, size_t cap, size_t *w) {
    for (const unsigned char *p = (const unsigned char *)src; *p; p++) {
        const char *esc = NULL;
        char ubuf[8];
        if (*p == '"') esc = "\\\"";
        else if (*p == '\\') esc = "\\\\";
        else if (*p == '\n') esc = "\\n";
        else if (*p == '\r') esc = "\\r";
        else if (*p == '\t') esc = "\\t";
        else if (*p < 0x20) { snprintf(ubuf, sizeof(ubuf), "\\u%04x", *p); esc = ubuf; }
        if (esc) {
            size_t l = strlen(esc);
            if (*w + l + 1 >= cap) return 0;
            memcpy(dst + *w, esc, l); *w += l;
        } else {
            if (*w + 2 >= cap) return 0;
            dst[(*w)++] = (char)*p;
        }
    }
    dst[*w] = '\0';
    return 1;
}

int ct_format_issue_json(int opt_in, const ct_snapshot_t *snap, char *out, size_t cap, size_t *out_len) {
    if (!opt_in) return CT_ERR_NOT_OPT_IN;
    if (!snap || !out || cap < 512) return CT_ERR_PARAM;

    char fp[17], comp[32], detail[160];
    ct_fingerprint(snap, fp);
    ct_sanitize(snap->component[0] ? snap->component : "runtime", comp, sizeof(comp));
    ct_sanitize(snap->detail, detail, sizeof(detail));

    char rc_en[160] = "unknown", rc_vi[160] = "khong ro";
    if (snap->fault_var >= 0 && snap->fault_var < TT_MAX_VARS && snap->trace.total_ticks > 0) {
        tt_explain_root_cause(&snap->trace, snap->fault_var, 0, rc_en, sizeof(rc_en));
        tt_explain_root_cause(&snap->trace, snap->fault_var, 1, rc_vi, sizeof(rc_vi));
        char tmp_e[160], tmp_v[160];
        ct_sanitize(rc_en, tmp_e, sizeof(tmp_e));
        ct_sanitize(rc_vi, tmp_v, sizeof(tmp_v));
        snprintf(rc_en, sizeof(rc_en), "%s", tmp_e);
        snprintf(rc_vi, sizeof(rc_vi), "%s", tmp_v);
    }

    char *body = (char *)malloc(8192);
    if (!body) return CT_ERR_OVERFLOW;
    int bp = snprintf(body, 8192,
        "<!-- vinext-crash-fp:%s -->\n"
        "### Anonymous Opt-In Crash Telemetry (`ViNext 3.1.0`)\n\n"
        "- **Fingerprint:** `%s`\n"
        "- **Component:** `%s`\n"
        "- **Platform:** `%s/%s`\n"
        "- **Signal / Exit:** `%s` (sig=%d, exit=%d)\n"
        "- **Detail (sanitized):** `%s`\n"
        "- **Root Cause (EN):** %s\n"
        "- **Root Cause (VI):** %s\n\n"
        "#### Time-Travel Debugger Delta Log (%d ticks)\n"
        "```json\n[\n",
        fp, fp, comp, ct_platform_os(), ct_platform_arch(),
        ct_signal_name(snap->signum), snap->signum, snap->exit_code,
        detail[0] ? detail : "none", rc_en, rc_vi, snap->trace.total_ticks);

    int show_start = snap->trace.total_ticks > 32 ? snap->trace.total_ticks - 32 : 0;
    for (int i = show_start; i < snap->trace.total_ticks && bp < 7600; i++) {
        const tt_delta_t *e = &snap->trace.log[i];
        char cl[48], ecl[96];
        size_t ew = 0;
        ct_sanitize(e->label, cl, sizeof(cl));
        json_escape(cl, ecl, sizeof(ecl), &ew);
        bp += snprintf(body + bp, (size_t)(8192 - bp),
            "  {\"tick\":%d,\"var\":%d,\"old\":%lld,\"new\":%lld,\"label\":\"%s\"}%s\n",
            e->tick, e->var_id, (long long)e->old_val, (long long)e->new_val,
            ecl, (i + 1 < snap->trace.total_ticks) ? "," : "");
    }
    uint8_t digest[32];
    char dhex[65];
    sha3_256((const uint8_t *)body, (size_t)bp, digest);
    keccak_hex(digest, 32, dhex);
    bp += snprintf(body + bp, (size_t)(8192 - bp),
        "]\n```\n\n- **SHA3-256:** `%.16s`\n"
        "- *No hostname, username, IP, API key, or user prompt was included.*\n", dhex);

    char title[160];
    snprintf(title, sizeof(title), "[Crash Telemetry] %s %s (%s/%s) [%s]",
             comp, ct_signal_name(snap->signum), ct_platform_os(), ct_platform_arch(), fp);

    size_t w = 0;
    int ok = 1;
    const char *p1 = "{\"title\":\"";
    const char *p2 = "\",\"body\":\"";
    const char *p3 = "\",\"labels\":[\"auto-crash-telemetry\",\"triage\"]}";
    if (strlen(p1) + 1 >= cap) ok = 0;
    if (ok) { memcpy(out + w, p1, strlen(p1)); w += strlen(p1); }
    if (ok) ok = json_escape(title, out, cap, &w);
    if (ok && w + strlen(p2) + 1 < cap) { memcpy(out + w, p2, strlen(p2)); w += strlen(p2); } else ok = 0;
    if (ok) ok = json_escape(body, out, cap, &w);
    if (ok && w + strlen(p3) + 1 < cap) { memcpy(out + w, p3, strlen(p3)); w += strlen(p3); out[w] = '\0'; } else ok = 0;
    free(body);
    if (!ok) return CT_ERR_OVERFLOW;
    if (out_len) *out_len = w;
    return CT_OK;
}

/* Async-signal-safe crash state (populated before any signal fires) */
static char              g_snap_path[256];
static ct_snapshot_t     g_snap_buf;
static const tt_dbg_t   *g_dbg_ptr = NULL;
static volatile sig_atomic_t g_opt_in = 0;
static volatile sig_atomic_t g_in_handler = 0;

static void ct_signal_handler(int sig) {
    if (!g_opt_in || g_in_handler) _exit(128 + sig);
    g_in_handler = 1;
    g_snap_buf.magic = CT_SNAP_MAGIC;
    g_snap_buf.version = CT_SNAP_VERSION;
    g_snap_buf.signum = sig;
    g_snap_buf.exit_code = 128 + sig;
    if (g_dbg_ptr) {
        const uint8_t *src = (const uint8_t *)g_dbg_ptr;
        uint8_t *dst = (uint8_t *)&g_snap_buf.trace;
        for (size_t i = 0; i < sizeof(tt_dbg_t); i++) dst[i] = src[i];
        int tt = g_snap_buf.trace.total_ticks;
        if (tt > 0 && tt <= TT_MAX_STEPS)
            g_snap_buf.fault_var = g_snap_buf.trace.log[tt - 1].var_id;
    }
    int fd = open(g_snap_path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (fd >= 0) {
        const uint8_t *p = (const uint8_t *)&g_snap_buf;
        size_t rem = sizeof(g_snap_buf);
        while (rem > 0) {
            ssize_t r = write(fd, p, rem);
            if (r <= 0) break;
            p += r; rem -= (size_t)r;
        }
        close(fd);
    }
    _exit(128 + sig);
}

int ct_install_handlers(int opt_in, const char *snap_path, const char *component, const tt_dbg_t *dbg_ptr) {
    if (!opt_in) return CT_ERR_NOT_OPT_IN;
    if (!snap_path || !snap_path[0]) return CT_ERR_PARAM;
    memset(&g_snap_buf, 0, sizeof(g_snap_buf));
    g_snap_buf.fault_var = -1;
    snprintf(g_snap_path, sizeof(g_snap_path), "%s", snap_path);
    snprintf(g_snap_buf.component, sizeof(g_snap_buf.component), "%s", component ? component : "runtime");
    snprintf(g_snap_buf.detail, sizeof(g_snap_buf.detail), "captured by async-signal-safe handler");
    g_dbg_ptr = dbg_ptr;
    g_opt_in = 1;

    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = ct_signal_handler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESETHAND;
    const int sigs[] = { SIGSEGV, SIGABRT, SIGFPE, SIGBUS, SIGILL };
    for (size_t i = 0; i < sizeof(sigs) / sizeof(sigs[0]); i++) {
        sigaction(sigs[i], &sa, NULL);
    }
    return CT_OK;
}
