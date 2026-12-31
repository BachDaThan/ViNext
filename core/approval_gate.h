/*
 * ViNext v14.0 — Interactive Human-in-the-Loop Approval Gate.
 *
 * Sensitive operations (money_*, msg_*, file_write_outside_sandbox,
 * browser_auth_action, exec_shell) must NOT execute on agent intent
 * alone. The gate freezes the current process state into a
 * chrono_sandbox CoW checkpoint, issues a ONE-TIME human challenge —
 * a 6-digit Verhoeff-checked code bound to a SHA3-256 nonce — and
 * only commits when the human returns the exact code before the
 * 300 s TTL (measured with the caller-provided q_entropy physical
 * clock). Wrong code (3 attempts), TTL expiry, watchdog stall or
 * explicit cancel ALL roll the frozen state back atomically and
 * fail-closed: the sensitive op never runs on stale/frozen state.
 *
 * State machine:
 *   CLOSED --ag_open(sensitive)--> GATE_PENDING_APPROVAL
 *   GATE_PENDING_APPROVAL --ag_verify(correct & fresh)--> COMMITTED
 *       (nonce + challenge zeroized; re-presenting the same code is
 *        detected as AG_E_REPLAY, never a second approval)
 *   GATE_PENDING_APPROVAL --ag_verify(wrong x3 / expired)--> ROLLED BACK
 *   GATE_PENDING_APPROVAL --ag_watchdog(stall > 60 s)----> ROLLED BACK
 *   GATE_PENDING_APPROVAL --ag_cancel -------------------> ROLLED BACK
 *
 * DGM >=3 approaches compared (anti-laziness mandate):
 *   1. Prompt-only confirmation ("type yes"): REJECTED — trivially
 *      spoofed by a confused agent, no replay protection, no state
 *      freeze, no expiry.
 *   2. Persistent signed approval tokens (agent keeps a capability):
 *      REJECTED — a stolen token file approves forever, offline
 *      replay impossible to detect, wrong-party approval.
 *   3. Ephemeral Verhoeff + SHA3-256 nonce challenge bound to a CoW
 *      state freeze (CHOSEN): the approval is worthless after 300 s,
 *      after one use, and after any state divergence; wrong/expired
 *      input rolls the world back instead of proceeding.
 *
 * Factions: Ascetics (single fixed 1 KiB gate struct, zero heap),
 * Expansionists (5 sensitive classes + proof digest for audit),
 * Wardens (fail-closed on every path, TTL + watchdog + max attempts,
 * constant-time code compare), Synthesists (reuses chrono_sandbox CoW,
 * omni_num Verhoeff and FIPS 202 SHA3 unchanged).
 */
#ifndef VINEXT_APPROVAL_GATE_H
#define VINEXT_APPROVAL_GATE_H

#include <stddef.h>
#include <stdint.h>
#include "../security/chrono_sandbox.h"

#define AG_CHALLENGE_DIGITS 6u
#define AG_NONCE_BYTES      32u
#define AG_TTL_NS           300000000000ULL   /* 300 s via q_entropy    */
#define AG_WATCHDOG_NS      60000000000ULL    /* 60 s stall watchdog    */
#define AG_MAX_ATTEMPTS     3u
#define AG_TOOL_MAX         48u
#define AG_ARGS_MAX         128u
#define AG_STATE_BUDGET     1024u             /* static-asserted below  */

enum {
    AG_OK          =  0,
    AG_E_ARG       = -1,
    AG_E_NOPEND    = -2,   /* no gate open (also: used-up nonce)        */
    AG_E_BADCODE   = -3,   /* wrong digits / failed Verhoeff            */
    AG_E_EXPIRED   = -4,   /* older than AG_TTL_NS -> rolled back       */
    AG_E_REPLAY    = -5,   /* committed code re-presented               */
    AG_E_WATCHDOG  = -6,   /* flow stalled > AG_WATCHDOG_NS -> rollback */
    AG_E_ROLLBACK  = -7,   /* cs_rollback itself failed (state damaged) */
    AG_E_MAXATT    = -8,   /* attempts exhausted -> rolled back         */
    AG_E_BUSY      = -9,   /* open() while a gate is pending            */
    AG_E_ENT       = -10   /* entropy source refused (fail-closed)      */
};

/* Sensitive-operation classes (order = audit severity). */
enum {
    AG_CLASS_NONE = 0,
    AG_CLASS_MONEY,          /* money_*                                    */
    AG_CLASS_MSG,            /* msg_*                                      */
    AG_CLASS_FILE_OUT,       /* file_write_outside_sandbox / writes        */
    AG_CLASS_BROWSER_AUTH,   /* browser_auth_action                        */
    AG_CLASS_EXEC_SHELL      /* exec_shell                                 */
};

typedef struct {
    int      pending;        /* GATE_PENDING_APPROVAL flag                 */
    int      committed;      /* last gate committed (replay detector on)   */
    uint8_t  cls;
    char     tool[AG_TOOL_MAX];
    char     args[AG_ARGS_MAX];
    uint8_t  nonce[AG_NONCE_BYTES];  /* zeroized after commit/rollback    */
    char     challenge[AG_CHALLENGE_DIGITS + 1];
    uint8_t  used_digest[32];        /* sha3(challenge) of committed gate */
    uint8_t  proof[32];              /* sha3(nonce||challenge||tool) on commit */
    uint64_t opened_ns;
    uint64_t last_poll_ns;
    uint32_t attempts;
    uint32_t rollbacks;
    uint32_t commits;
    int      frozen;         /* cs checkpoint active                       */
} ag_gate_t;

_Static_assert(sizeof(ag_gate_t) <= AG_STATE_BUDGET,
               "approval gate stays within the 1 KiB static budget");

/* Classify a proposed op. AG_CLASS_NONE means "no human gate needed". */
int ag_classify(const char *tool, const char *args);

/* Wire status name for reports/tests: "GATE_PENDING_APPROVAL",
 * "GATE_COMMITTED", "GATE_ROLLED_BACK", "GATE_CLOSED". */
const char *ag_status_name(const ag_gate_t *g);

/* Open a gate for `tool(args)`.
 *   sb    : optional chrono_sandbox — when non-NULL the current state
 *           is frozen via cs_checkpoint (CoW) and every failure path
 *           rolls it back atomically; NULL = stateless gate.
 *   now_ns: q_entropy physical clock (ag_watchdog / ag_verify compare
 *           against it; virtual clocks are fine for tests).
 *   seed48: optional 48-byte entropy for the nonce; NULL derives the
 *           nonce from (tool || args || now) deterministically — the
 *           challenge is still one-time because the nonce is consumed.
 * Returns AG_OK (gate pending or class NONE), AG_E_BUSY (one gate at
 * a time), AG_E_ARG, AG_E_ENT (sb freeze failed), AG_E_ROLLBACK. */
int ag_open(ag_gate_t *g, cs_sandbox_t *sb, const char *tool,
            const char *args, uint64_t now_ns, const uint8_t seed48[48]);

/* Verify a human-entered challenge code. AG_OK commits (state kept),
 * everything else fail-closes: attempts++, on AG_MAX_ATTEMPTS the
 * frozen state rolls back and the gate closes. Expired gates roll
 * back BEFORE any comparison (no oracle on stale state). */
int ag_verify(ag_gate_t *g, cs_sandbox_t *sb, const char *code,
              uint64_t now_ns);

/* Watchdog poll: call once per event-loop turn. A pending gate whose
 * flow stalled (> AG_WATCHDOG_NS since the last poll) or expired is
 * rolled back and closed. AG_OK when healthy (or nothing pending). */
int ag_watchdog(ag_gate_t *g, cs_sandbox_t *sb, uint64_t now_ns);

/* Explicit cancel: rollback + close. AG_OK even when nothing pending. */
int ag_cancel(ag_gate_t *g, cs_sandbox_t *sb);

#endif /* VINEXT_APPROVAL_GATE_H */
