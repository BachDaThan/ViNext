#define _DEFAULT_SOURCE
#include "security.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

static void compute_cap_mac(const uint8_t key[32], const cap_token_t *t, uint8_t mac[32]) {
    uint8_t buf[32 + 25];
    memcpy(buf, key, 32);
    memcpy(buf + 32, &t->subject_id, 8);
    memcpy(buf + 40, &t->rights, 4);
    memcpy(buf + 44, &t->epoch, 4);
    memcpy(buf + 48, &t->expires_ms, 8);
    buf[56] = t->is_honey;
    sha3_256(buf, sizeof(buf), mac);
}

void cap_auth_init(cap_authority_t *a, const uint8_t master_key[32]) {
    memset(a, 0, sizeof(*a));
    memcpy(a->master_key, master_key, 32);
    a->cur_epoch = 1;
}

cap_token_t cap_mint(const cap_authority_t *a, uint64_t subj, uint32_t rights, uint64_t exp_ms, uint8_t is_honey) {
    cap_token_t t;
    memset(&t, 0, sizeof(t));
    t.subject_id = subj; t.rights = rights; t.epoch = a->cur_epoch;
    t.expires_ms = exp_ms; t.is_honey = is_honey;
    compute_cap_mac(a->master_key, &t, t.mac);
    return t;
}

int cap_attenuate(const cap_authority_t *a, const cap_token_t *parent, uint32_t new_rights, cap_token_t *child) {
    if ((new_rights & ~parent->rights) != 0u) return -1; /* cannot escalate! */
    uint8_t chk[32];
    compute_cap_mac(a->master_key, parent, chk);
    if (memcmp(chk, parent->mac, 32) != 0) return -1;
    *child = *parent;
    child->rights = new_rights;
    compute_cap_mac(a->master_key, child, child->mac);
    return 0;
}

int cap_check(cap_authority_t *a, const cap_token_t *tok, uint32_t req_right, uint64_t now_ms) {
    if (a->quarantined_subject != 0 && a->quarantined_subject == tok->subject_id) return 0;
    uint8_t chk[32];
    compute_cap_mac(a->master_key, tok, chk);
    uint8_t diff = 0;
    for (int i = 0; i < 32; i++) diff |= (uint8_t)(chk[i] ^ tok->mac[i]);
    if (diff != 0) return 0;
    if (tok->is_honey) {
        a->honey_triggered++;
        a->quarantined_subject = tok->subject_id;
        return 0;
    }
    if (tok->epoch < a->cur_epoch) return 0;
    if (now_ms > tok->expires_ms) return 0;
    return (tok->rights & req_right) == req_right;
}

/* Userspace Polymorphic MTD */
static void xor_transform(uint8_t *dst, const uint8_t *src, size_t n, uint64_t key) {
    for (size_t i = 0; i < n; i++) {
        uint8_t kb = (uint8_t)((key >> ((i & 7) * 8)) ^ (uint8_t)(i * 0x9eu));
        dst[i] = src[i] ^ kb;
    }
}

static void scrub(void *p, size_t n) {
    volatile uint8_t *vp = (volatile uint8_t *)p;
    for (size_t i = 0; i < n; i++) vp[i] = 0;
}

int mtd_alloc(mtd_region_t *r, size_t size, uint64_t init_key) {
    long ps = sysconf(_SC_PAGESIZE);
    size_t psz = ps > 0 ? (size_t)ps : 4096;
    size_t msz = ((size + psz - 1) / psz) * psz;
    void *p = mmap(NULL, msz, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED) return -1;
    memset(p, 0, msz);
    r->ptr = p; r->size = size; r->map_size = msz; r->mask_key = init_key; r->relocations = 0;
    return 0;
}

int mtd_write(mtd_region_t *r, const void *src, size_t len) {
    if (!r->ptr || len > r->size) return -1;
    xor_transform((uint8_t *)r->ptr, (const uint8_t *)src, len, r->mask_key);
    return 0;
}

int mtd_read(const mtd_region_t *r, void *dst, size_t len) {
    if (!r->ptr || len > r->size) return -1;
    xor_transform((uint8_t *)dst, (const uint8_t *)r->ptr, len, r->mask_key);
    return 0;
}

int mtd_relocate(mtd_region_t *r, uint64_t new_key) {
    if (!r->ptr) return -1;
    /* Allocate fresh mapping BEFORE unmapping old so the kernel returns a distinct VA */
    void *np = mmap(NULL, r->map_size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (np == MAP_FAILED) return -1;
    uint8_t *tmp = (uint8_t *)malloc(r->size);
    if (!tmp) { munmap(np, r->map_size); return -1; }
    mtd_read(r, tmp, r->size);
    xor_transform((uint8_t *)np, tmp, r->size, new_key);
    scrub(tmp, r->size); free(tmp);
    scrub(r->ptr, r->size);
    munmap(r->ptr, r->map_size);
    r->ptr = np; r->mask_key = new_key; r->relocations++;
    return 0;
}

void mtd_free(mtd_region_t *r) {
    if (r->ptr) { scrub(r->ptr, r->size); munmap(r->ptr, r->map_size); r->ptr = NULL; }
}

/* MFOTL Monitor */
void mfotl_init(mfotl_mon_t *m) { memset(m, 0, sizeof(*m)); }

void mfotl_record(mfotl_mon_t *m, uint64_t ts_ms, const char *pred, const char *arg) {
    if (m->len >= MFOTL_MAX_EVENTS) {
        memmove(&m->events[0], &m->events[1], (MFOTL_MAX_EVENTS - 1) * sizeof(mfotl_ev_t));
        m->len--;
    }
    mfotl_ev_t *e = &m->events[m->len++];
    e->ts_ms = ts_ms;
    snprintf(e->pred, sizeof(e->pred), "%s", pred);
    snprintf(e->arg, sizeof(e->arg), "%s", arg);
}

int mfotl_once(const mfotl_mon_t *m, uint64_t now_ms, uint64_t a, uint64_t b,
               const char *pred, const char *arg) {
    for (int i = 0; i < m->len; i++) {
        const mfotl_ev_t *e = &m->events[i];
        if (e->ts_ms > now_ms) continue;
        uint64_t dt = now_ms - e->ts_ms;
        if (dt >= a && dt <= b && strcmp(e->pred, pred) == 0 && strcmp(e->arg, arg) == 0) return 1;
    }
    return 0;
}

int mfotl_check_agent_policy(const mfotl_mon_t *m, uint64_t now_ms, const char *action, const char *target) {
    /* Rule 1: write_file(p) requires ONCE[0, 5000] approved(p) */
    if (strcmp(action, "write_file") == 0) {
        return mfotl_once(m, now_ms, 0, 5000, "approved", target);
    }
    /* Rule 2: net_send(x) forbidden if ONCE[0, 60000] read_secret(x) */
    if (strcmp(action, "net_send") == 0) {
        return !mfotl_once(m, now_ms, 0, 60000, "read_secret", target);
    }
    return 1;
}

/* Deterministic Time-Travel Replay Debugger */
void tt_init(tt_dbg_t *d) { memset(d, 0, sizeof(*d)); }

int tt_exec_set(tt_dbg_t *d, int var_id, int64_t new_val, const char *label) {
    if (d->cur_tick >= TT_MAX_STEPS || var_id < 0 || var_id >= TT_MAX_VARS) return -1;
    tt_delta_t *e = &d->log[d->cur_tick];
    e->tick = d->cur_tick; e->var_id = var_id;
    e->old_val = d->vars[var_id]; e->new_val = new_val;
    snprintf(e->label, sizeof(e->label), "%s", label);
    d->vars[var_id] = new_val;
    d->cur_tick++;
    d->total_ticks = d->cur_tick;
    return 0;
}

int tt_seek(tt_dbg_t *d, int target_tick) {
    if (target_tick < 0 || target_tick > d->total_ticks) return -1;
    while (d->cur_tick > target_tick) {
        d->cur_tick--;
        tt_delta_t *e = &d->log[d->cur_tick];
        d->vars[e->var_id] = e->old_val;
    }
    while (d->cur_tick < target_tick) {
        tt_delta_t *e = &d->log[d->cur_tick];
        d->vars[e->var_id] = e->new_val;
        d->cur_tick++;
    }
    return 0;
}

int tt_explain_root_cause(const tt_dbg_t *d, int var_id, int vi_lang, char *out, size_t cap) {
    for (int i = d->cur_tick - 1; i >= 0; i--) {
        if (d->log[i].var_id == var_id) {
            if (vi_lang) {
                snprintf(out, cap, "Bien v%d thay doi tai buoc %d (%lld -> %lld) do '%s'",
                         var_id, d->log[i].tick, (long long)d->log[i].old_val,
                         (long long)d->log[i].new_val, d->log[i].label);
            } else {
                snprintf(out, cap, "Var v%d last mutated at tick %d (%lld -> %lld) by '%s'",
                         var_id, d->log[i].tick, (long long)d->log[i].old_val,
                         (long long)d->log[i].new_val, d->log[i].label);
            }
            return d->log[i].tick;
        }
    }
    return -1;
}
