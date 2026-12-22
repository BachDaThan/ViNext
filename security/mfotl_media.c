#include "security.h"
#include <stdio.h>
#include <string.h>

void mfotl_init(mfotl_mon_t *m) { if (m) memset(m, 0, sizeof(*m)); }

void mfotl_record(mfotl_mon_t *m, uint64_t ts_ms, const char *pred, const char *arg) {
    if (!m || !pred || !arg) return;
    if (m->len < 0) m->len = 0;
    if (m->len > MFOTL_MAX_EVENTS) m->len = MFOTL_MAX_EVENTS;
    if (m->len >= MFOTL_MAX_EVENTS) {
        memmove(&m->events[0], &m->events[1], (MFOTL_MAX_EVENTS - 1) * sizeof(mfotl_ev_t));
        m->len--;
    }
    mfotl_ev_t *e = &m->events[m->len++];
    e->ts_ms = ts_ms;
    snprintf(e->pred, sizeof(e->pred), "%.23s", pred);
    snprintf(e->arg, sizeof(e->arg), "%.23s", arg);
}

int mfotl_once(const mfotl_mon_t *m, uint64_t now_ms, uint64_t a, uint64_t b,
               const char *pred, const char *arg) {
    if (!m || !pred || !arg || a > b) return 0;
    int len = m->len;
    if (len < 0) len = 0;
    if (len > MFOTL_MAX_EVENTS) len = MFOTL_MAX_EVENTS;
    for (int i = 0; i < len; i++) {
        const mfotl_ev_t *e = &m->events[i];
        if (e->ts_ms > now_ms) continue;
        uint64_t dt = now_ms - e->ts_ms;
        if (dt >= a && dt <= b && strcmp(e->pred, pred) == 0 && strcmp(e->arg, arg) == 0) return 1;
    }
    return 0;
}

int mfotl_check_agent_policy(const mfotl_mon_t *m, uint64_t now_ms, const char *action, const char *target) {
    if (!action || !target) return 0;
    /* Rule 1: write_file(p) requires ONCE[0, 5000] approved(p) */
    if (strcmp(action, "write_file") == 0) {
        return mfotl_once(m, now_ms, 0, 5000, "approved", target);
    }
    /* Rule 2: net_send(x) forbidden if ONCE[0, 60000] read_secret(x) */
    if (strcmp(action, "net_send") == 0) {
        return !mfotl_once(m, now_ms, 0, 60000, "read_secret", target);
    }
    /* Rule 3 (v10 GENESIS-AMBIENT): money_ and msg_ actions are locked
     * behind a fresh ONCE[0, 5000] approved(target) confirmation. */
    if (strncmp(action, "money_", 6) == 0 || strncmp(action, "msg_", 4) == 0) {
        return mfotl_once(m, now_ms, 0, 5000, "approved", target);
    }
    return 1;
}



int mfotl_media_restore_allowed(const mfotl_mon_t *m, uint64_t now_ms, uint32_t media_flags) {
    static const char *const blocked_args[] = {
        "password", "otp", "flag_secure", "ota", "local_mosaic"
    };
    static const char *const blocked_preds[] = {
        "password_field", "otp_field", "FLAG_SECURE", "ota_package", "intentional_mosaic"
    };
    if (!m || m->len < 0 || m->len > MFOTL_MAX_EVENTS ||
        (media_flags & ~MFOTL_MEDIA_FORBIDDEN_MASK) != 0 ||
        (media_flags & MFOTL_MEDIA_FORBIDDEN_MASK) != 0) return 0;
    for (int i = 0; i < m->len; i++) {
        const mfotl_ev_t *e = &m->events[i];
        if (!memchr(e->pred, '\0', sizeof(e->pred)) || !memchr(e->arg, '\0', sizeof(e->arg))) return 0;
        if (e->ts_ms > now_ms || now_ms - e->ts_ms > 1000ULL) continue;
        if (strcmp(e->pred, "media_exclude") == 0) {
            int known = 0;
            for (size_t k = 0; k < sizeof(blocked_args) / sizeof(blocked_args[0]); k++) {
                if (strcmp(e->arg, blocked_args[k]) == 0) return 0;
                if (strcmp(e->arg, "none") == 0 || strcmp(e->arg, "public") == 0) known = 1;
            }
            if (!known) return 0; /* unknown exclusion labels are fail-closed */
        } else if (strcmp(e->pred, "media_read") == 0) {
            for (size_t k = 0; k < sizeof(blocked_args) / sizeof(blocked_args[0]); k++) {
                if (strcmp(e->arg, blocked_args[k]) == 0) return 0;
            }
        }
        for (size_t k = 0; k < sizeof(blocked_preds) / sizeof(blocked_preds[0]); k++) {
            if (strcmp(e->pred, blocked_preds[k]) == 0) return 0;
        }
    }
    return 1;
}
