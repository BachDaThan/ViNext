/*
 * ViNext v14.0 — Approval Gate implementation (see .h for contract).
 *
 * Fail-closed discipline: ag_fail_close() is the ONLY path that ends
 * a pending gate unsuccessfully — it rolls the frozen chrono_sandbox
 * checkpoint back atomically (digest-verified), zeroizes the nonce +
 * challenge, bumps the rollback counter and closes. Every error path
 * funnels into it, so no caller-visible failure can leave a gate
 * pending with stale state.
 *
 * The commit path keeps the frozen state (the human approved exactly
 * this world) and consumes the nonce: challenge/nonce zeroized, the
 * committed challenge digest retained ONLY for replay detection.
 *
 * Challenge derivation: nonce = SHA3-256(seed48 || tool || args ||
 * now_be64). The 5 free digits come from nonce words via the
 * unbiased multiply-shift map (w*10)>>32 (Lemire scaling, no modulo
 * bias); digit 6 is the omni_num Verhoeff check digit, so single
 * digit typos / transpositions from the human are caught locally
 * before the constant-time compare.
 */
#include "approval_gate.h"

#include <string.h>
#include "../security/security.h"
#include "../security/secret_shield.h"
#include "omni_num.h"

_Static_assert(AG_NONCE_BYTES == 32, "nonce is one SHA3-256 block");
_Static_assert(AG_CHALLENGE_DIGITS == 6, "5 free digits + Verhoeff");

/* ------------------------------------------------------------ classify - */

int ag_classify(const char *tool, const char *args) {
    if (!tool) return AG_CLASS_NONE;
    if (strncmp(tool, "money_", 6) == 0) return AG_CLASS_MONEY;
    if (strncmp(tool, "msg_", 4) == 0) return AG_CLASS_MSG;
    if (strncmp(tool, "exec_shell", 10) == 0) return AG_CLASS_EXEC_SHELL;
    if (strncmp(tool, "browser_auth", 12) == 0)
        return AG_CLASS_BROWSER_AUTH;
    if (strcmp(tool, "file_write_outside_sandbox") == 0)
        return AG_CLASS_FILE_OUT;
    /* defense in depth: any write op that names an outside path */
    if (strncmp(tool, "file_write", 10) == 0 && args) {
        if (strstr(args, "/home/") || strstr(args, "C:\\Users") ||
            strstr(args, "C:/Users") || strstr(args, ".."))
            return AG_CLASS_FILE_OUT;
    }
    return AG_CLASS_NONE;
}

const char *ag_status_name(const ag_gate_t *g) {
    if (!g) return "GATE_CLOSED";
    if (g->pending) return "GATE_PENDING_APPROVAL";
    if (g->committed) return "GATE_COMMITTED";
    return "GATE_CLOSED";
}

/* ------------------------------------------------------- fail close --- */

static void ag_zero_secret(ag_gate_t *g) {
    volatile uint8_t *n = (volatile uint8_t *)g->nonce;
    for (size_t i = 0; i < AG_NONCE_BYTES; i++) n[i] = 0u;
    volatile char *c = (volatile char *)g->challenge;
    for (size_t i = 0; i < AG_CHALLENGE_DIGITS + 1u; i++) c[i] = 0;
}

static int ag_fail_close(ag_gate_t *g, cs_sandbox_t *sb, int reason) {
    if (g->frozen && sb) {
        if (cs_rollback(sb) != CS_OK) {
            /* rollback itself failed: still zeroize + close — the gate
             * must never stay pending on damaged state */
            ag_zero_secret(g);
            g->pending = 0;
            g->rollbacks++;
            return AG_E_ROLLBACK;
        }
    }
    ag_zero_secret(g);
    g->pending = 0;
    g->frozen = 0;
    g->rollbacks++;
    return reason;
}

/* ------------------------------------------------------------ helpers - */

static void ag_be64(uint8_t *out, uint64_t v) {
    for (int i = 0; i < 8; i++)
        out[i] = (uint8_t)(v >> (56 - 8 * i));
}

/* constant-time digit compare, returns 1 when equal */
static int ag_ct_digits_eq(const char *a, const char *b, size_t n) {
    volatile uint8_t d = 0;
    for (size_t i = 0; i < n; i++)
        d |= (uint8_t)((unsigned char)a[i] ^ (unsigned char)b[i]);
    return d == 0;
}

/* ------------------------------------------------------------- open --- */

int ag_open(ag_gate_t *g, cs_sandbox_t *sb, const char *tool,
            const char *args, uint64_t now_ns, const uint8_t seed48[48]) {
    if (!g || !tool) return AG_E_ARG;
    if (g->pending) return AG_E_BUSY;
    int cls = ag_classify(tool, args);
    if (cls == AG_CLASS_NONE) {
        g->pending = 0;
        g->committed = 0;
        return AG_OK;                       /* not sensitive: no gate */
    }
    uint32_t rb = g->rollbacks, cm = g->commits;   /* audit counters survive */
    memset(g, 0, sizeof *g);
    g->rollbacks = rb;
    g->commits = cm;
    g->cls = (uint8_t)cls;
    strncpy(g->tool, tool, AG_TOOL_MAX - 1);
    if (args) strncpy(g->args, args, AG_ARGS_MAX - 1);

    /* nonce = SHA3(seed48? || tool || args || now_be64) */
    uint8_t buf[AG_TOOL_MAX + AG_ARGS_MAX + 8 + 48];
    size_t off = 0;
    if (seed48) {
        memcpy(buf + off, seed48, 48);
        off += 48;
    }
    size_t tl = strlen(g->tool);
    memcpy(buf + off, g->tool, tl);
    off += tl;
    size_t al = strlen(g->args);
    memcpy(buf + off, g->args, al);
    off += al;
    ag_be64(buf + off, now_ns);
    off += 8;
    sha3_256(buf, off, g->nonce);

    /* 5 free digits via unbiased multiply-shift on nonce words, then
     * the omni_num Verhoeff check digit */
    char five[6];
    for (int d = 0; d < 5; d++) {
        uint32_t w = 0;
        memcpy(&w, g->nonce + (size_t)d * 4u, 4u);   /* host order OK:
                                                        only feeding PRNG */
        uint32_t scaled = (uint32_t)(((uint64_t)w * 10ull) >> 32);
        five[d] = (char)('0' + scaled);
    }
    five[5] = '\0';
    uint8_t chk = on_verhoeff_digit(five, 5);
    if (chk > 9) return AG_E_ARG;
    for (int d = 0; d < 5; d++) g->challenge[d] = five[d];
    g->challenge[5] = (char)('0' + chk);
    g->challenge[6] = '\0';

    g->opened_ns = now_ns;
    g->last_poll_ns = now_ns;
    g->attempts = 0;

    if (sb) {
        if (cs_checkpoint(sb) != CS_OK) {
            ag_zero_secret(g);
            g->challenge[0] = '\0';
            return AG_E_ENT;
        }
        g->frozen = 1;
    }
    g->pending = 1;
    return AG_OK;
}

/* ----------------------------------------------------------- verify --- */

int ag_verify(ag_gate_t *g, cs_sandbox_t *sb, const char *code,
              uint64_t now_ns) {
    if (!g || !code) return AG_E_ARG;
    if (!g->pending) {
        /* replay detection: the committed challenge digest matches? */
        uint8_t dig[32];
        sha3_256((const uint8_t *)code, AG_CHALLENGE_DIGITS, dig);
        if (g->committed &&
            memcmp(dig, g->used_digest, 32) == 0)
            return AG_E_REPLAY;
        return AG_E_NOPEND;
    }
    /* TTL first: a stale gate is rolled back with NO code oracle */
    if (now_ns < g->opened_ns || now_ns - g->opened_ns > AG_TTL_NS)
        return ag_fail_close(g, sb, AG_E_EXPIRED);

    int shaped = 1;
    for (size_t i = 0; i < AG_CHALLENGE_DIGITS; i++) {
        if (code[i] < '0' || code[i] > '9') shaped = 0;
    }
    if (code[AG_CHALLENGE_DIGITS] != '\0' || !shaped ||
        on_verhoeff_valid(code, AG_CHALLENGE_DIGITS) != 1) {
        g->attempts++;
        if (g->attempts >= AG_MAX_ATTEMPTS)
            return ag_fail_close(g, sb, AG_E_MAXATT);
        return AG_E_BADCODE;
    }
    if (!ag_ct_digits_eq(code, g->challenge, AG_CHALLENGE_DIGITS)) {
        g->attempts++;
        if (g->attempts >= AG_MAX_ATTEMPTS)
            return ag_fail_close(g, sb, AG_E_MAXATT);
        return AG_E_BADCODE;
    }

    /* ---- commit ------------------------------------------------ */
    uint8_t pre[AG_NONCE_BYTES + AG_CHALLENGE_DIGITS + AG_TOOL_MAX];
    memcpy(pre, g->nonce, AG_NONCE_BYTES);
    memcpy(pre + AG_NONCE_BYTES, g->challenge, AG_CHALLENGE_DIGITS);
    size_t tl = strlen(g->tool);
    memcpy(pre + AG_NONCE_BYTES + AG_CHALLENGE_DIGITS, g->tool, tl);
    sha3_256(pre, AG_NONCE_BYTES + AG_CHALLENGE_DIGITS + tl, g->proof);
    sha3_256((const uint8_t *)g->challenge, AG_CHALLENGE_DIGITS,
             g->used_digest);
    ag_zero_secret(g);
    g->pending = 0;
    g->frozen = 0;              /* state stays (approved) */
    g->committed = 1;
    g->commits++;
    return AG_OK;
}

/* ---------------------------------------------------------- watchdog -- */

int ag_watchdog(ag_gate_t *g, cs_sandbox_t *sb, uint64_t now_ns) {
    if (!g) return AG_E_ARG;
    if (!g->pending) return AG_OK;
    /* TTL expiry enforced on the watchdog path too (fail-closed) */
    if (now_ns < g->opened_ns || now_ns - g->opened_ns > AG_TTL_NS)
        return ag_fail_close(g, sb, AG_E_EXPIRED);
    if (now_ns < g->last_poll_ns ||
        now_ns - g->last_poll_ns > AG_WATCHDOG_NS)
        return ag_fail_close(g, sb, AG_E_WATCHDOG);
    g->last_poll_ns = now_ns;
    return AG_OK;
}

/* ------------------------------------------------------------ cancel -- */

int ag_cancel(ag_gate_t *g, cs_sandbox_t *sb) {
    if (!g) return AG_E_ARG;
    if (!g->pending) return AG_OK;
    return ag_fail_close(g, sb, AG_OK);
}
