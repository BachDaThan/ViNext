#ifndef VINEXT_OMNI_ACTUATOR_H
#define VINEXT_OMNI_ACTUATOR_H

#include "../ai_train/seal_bitnet.h"
#include "../core/omni_num.h"
#include <stddef.h>
#include <stdint.h>

/*
 * ViNext v10.0 — Pillar 4: OMNI-ACTUATOR (Miền 8 & Miền 9)
 *
 * Miền 8 — App & Web control:
 *   - Set-of-Mark encoder with TOON-style compression: numbered element
 *     marks -> role dictionary + delta ids + inline labels (lossless).
 *   - OS-CATALYST action-run compressor: consecutive same-verb actions
 *     collapse into run-length records (lossless decode).
 *   - Macro 8.9xx self-learning: record a GUI macro, derive a
 *     slot-normalized fingerprint (structure, not coordinates), replay
 *     with fresh bindings -> 0-token repetition.
 *
 * Miền 9 — Game co-pilot (dual loop):
 *   - Cloud tactical loop (10-15 s cadence): <=15-token delta summary
 *     of the game state (only what changed).
 *   - Local 60 Hz reflex loop: SEAL-BitNet 1.58-bit opcode inference +
 *     SAD exhaustive-shift motion prediction. The struct only receives
 *     frame buffers handed over by the caller: ptrace_calls is a hard
 *     counter that MUST stay 0 (0 ptrace / 0 game-RAM reads by design).
 *   - Co-pilot voice cue: Vietnamese 6-tone id (1..6) for overlay TTS.
 *   - Output side: core/drivers/usb_hid.vn builds boot-protocol reports.
 *
 * DGM >=3 approaches compared for the SoM encoder (measured in
 * tests/test_v10_actuator.c on a 6-mark screen):
 *   1. raw JSON per mark (string roles) 374 B — rejected (token cost),
 *   2. CSV rows with named roles        160 B — rejected (no role reuse),
 *   3. role dict + delta ids + labels   140 B — CHOSEN (lossless, 0 malloc).
 * Ratio vs JSON 2.7x; vs named-CSV 1.14x on tiny screens, widening as
 * role names and label lengths grow.
 */

#define OA_MAX_MARKS      64u
#define OA_MAX_ROLES      16u
#define OA_MAX_ACTIONS    48u
#define OA_SOM_OUT        2048u
#define OA_CAT_OUT        1024u
#define OA_LABEL_MAX      12u
#define OA_MACRO_MAX      8u
#define OA_SUMMARY_TOK    15u

/* ---- Miền 8: Set-of-Mark ---------------------------------------------- */
typedef struct {
    uint16_t id;
    uint8_t  role;                    /* 0..255 semantic role id           */
    int16_t  x, y;
    uint16_t w, h;
    char     label[OA_LABEL_MAX];     /* "" = none                         */
} oa_mark_t;

int    oa_som_encode(const oa_mark_t *marks, size_t n, char *out, size_t cap);
int    oa_som_decode(const char *in, oa_mark_t *marks, size_t max,
                     size_t *n_out);
/* JSON baseline used by the DGM comparison (never used in hot path). */
size_t oa_som_bytes_json(const oa_mark_t *marks, size_t n);

/* ---- Miền 8: OS-CATALYST action runs ---------------------------------- */
enum { OA_ACT_TAP = 0, OA_ACT_SWIPE = 1, OA_ACT_KEY = 2, OA_ACT_TYPE = 3 };

typedef struct {
    uint8_t  verb;                    /* OA_ACT_*                           */
    int32_t  a, b, c, d;              /* tap:(a=x,b=y)  swipe:(a=x0,b=y0,
                                       * c=x1,d=y1)  key:(a=keycode)        */
    char     text[OA_LABEL_MAX];      /* OA_ACT_TYPE payload ("" otherwise) */
} oa_action_t;

int oa_catalyst_encode(const oa_action_t *acts, size_t n, char *out, size_t cap);
int oa_catalyst_decode(const char *in, oa_action_t *acts, size_t max,
                       size_t *n_out);
size_t oa_catalyst_bytes_naive(const oa_action_t *acts, size_t n);

/* ---- Miền 8: Macro 8.9xx ---------------------------------------------- */
typedef struct {
    uint16_t   concept;               /* lexicon concept 9xx (8.9xx band)  */
    uint8_t    n;
    oa_action_t acts[OA_MACRO_MAX];
    uint64_t   fp;                    /* slot-normalized structure hash    */
    uint8_t    nslots;
} oa_macro_t;

uint64_t oa_macro_fingerprint(const oa_action_t *acts, size_t n,
                              uint8_t *nslots_out);
int  oa_macro_record(oa_macro_t *m, uint16_t concept,
                     const oa_action_t *acts, size_t n);
/* Replay with new slot bindings (nbind == m->nslots). */
int  oa_macro_replay(const oa_macro_t *m, const int32_t *bindings, size_t nbind,
                     oa_action_t *out, size_t max, size_t *n_out);

/* ---- Miền 9: tactical cloud loop -------------------------------------- */
typedef struct {
    int32_t  hp, mana, enemy_hp;
    int32_t  x, y;
    uint8_t  cd[3];
    uint32_t flags;
} oa_game_state_t;

/* <= OA_SUMMARY_TOK tokens, changed-fields-only vs prev. */
int oa_tactical_summary(const oa_game_state_t *cur,
                        const oa_game_state_t *prev, char *out, size_t cap);

/* ---- Miền 9: local 60 Hz reflex loop ---------------------------------- */
typedef struct {
    uint64_t ptrace_calls;            /* MUST stay 0 (0 ptrace discipline) */
    uint64_t ram_reads;               /* MUST stay 0 (no game memory peeks)*/
    uint8_t  last_opcode;
    int32_t  last_sad;
    uint32_t ticks;
} oa_reflex_t;

void oa_reflex_init(oa_reflex_t *r);

/* Exhaustive shift search (|dx|,|dy| <= 8) minimizing SAD.
 * Returns 0 with (vx,vy); -1 on bad input. Real motion estimation. */
int oa_sad_velocity(const uint8_t *prev, const uint8_t *cur, int w, int h,
                    int *vx, int *vy);

/* One 60 Hz tick: SAD features + state -> SEAL opcode (0..9).
 * 0 = ok, <0 = fail-closed. Increments ticks; ptrace/ram stay 0. */
int oa_reflex_step(oa_reflex_t *r, const seal_net_t *net,
                   const oa_game_state_t *st,
                   const uint8_t *prev_frame, const uint8_t *cur_frame,
                   int w, int h, int *opcode_out, float *conf_out);

/* ---- Miền 9: co-pilot voice cue (VN 6-tone) --------------------------- */
typedef struct {
    uint8_t  tone_id;                 /* 1..6 (ngang/hỏi/huyền/sắc/ngã/nặng) */
    uint16_t dur_ms;
    uint8_t  urgent;
} oa_cue_t;

int oa_copilot_cue(const oa_game_state_t *cur,
                   const oa_game_state_t *prev, oa_cue_t *out);

#endif /* VINEXT_OMNI_ACTUATOR_H */
