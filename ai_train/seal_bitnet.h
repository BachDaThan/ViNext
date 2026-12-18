#ifndef VINEXT_SEAL_BITNET_H
#define VINEXT_SEAL_BITNET_H

#include "../compression/compression.h"
#include <stddef.h>
#include <stdint.h>

/*
 * ViNext v6.0 Omega — SEAL-BitNet Self-Adapting Ternary Weights (1.58-bit, 1.60 bpw)
 *
 * A compact, 100% CPU, 0-GPU, 2-layer ternary network (IN=16 -> HID=24 -> OUT=10)
 * trained continuously via:
 *   1. Self-Edits curriculum generated from verified SOAR/E-Graph/POET discoveries
 *      or frontier AI distillations (via MCP `vinext_frontier_distill`).
 *   2. MeZO (O(1)-extra-memory zeroth-order SPSA using seed-replayed Rademacher
 *      perturbations + straight-through ternary quantization {-1, 0, +1}).
 *   3. Forward-Forward local goodness update on hidden layer 1 (0 backprop).
 *
 * Forward inference uses `bitnet_gemv` (strictly multiplication-free inner loop,
 * 5 trits/byte = 1.60 bpw). Updates are guarded by automatic snapshot/rollback:
 * if a Self-Edit round degrades validation loss, prior packed weights are restored.
 */

#define SEAL_IN    16
#define SEAL_HID   24
#define SEAL_OUT   10   /* matches SO_COUNT=10 opcodes for Neuro-Symbolic Reflex Loop */
#define SEAL_W1_N  (SEAL_HID * SEAL_IN)   /* 384 */
#define SEAL_W2_N  (SEAL_OUT * SEAL_HID)  /* 240 */
#define SEAL_P1_B  ((SEAL_W1_N + 4) / 5)  /* 77 B */
#define SEAL_P2_B  ((SEAL_W2_N + 4) / 5)  /* 48 B */
#define SEAL_DIM   (SEAL_W1_N + SEAL_W2_N) /* 624 total ternary weights */
#define SEAL_MAX_EDITS 64
#define SEAL_MAGIC 0x4e424c53u /* "SLBN" */

typedef struct {
    float x[SEAL_IN];
    int   target;      /* class index in [0, SEAL_OUT - 1] */
    float weight;      /* sample importance (> 0) */
} seal_sample_t;

typedef struct {
    /* Packed 1.60 bpw ternary matrices (canonical inference & persistence format) */
    uint8_t      p1[SEAL_P1_B];
    uint8_t      p2[SEAL_P2_B];
    bitnet_mat_t m1;
    bitnet_mat_t m2;
    /* Latent master weights used only during MeZO/FF STE training steps */
    float        lat1[SEAL_W1_N];
    float        lat2[SEAL_W2_N];
    /* Training telemetry */
    uint32_t     edits_applied;
    uint32_t     edits_rolled_back;
    uint64_t     mezo_steps_total;
    uint64_t     ff_steps_total;
    float        last_loss;
    uint64_t     rng;
} seal_net_t;

typedef struct {
    float    loss_before;
    float    loss_after;
    float    acc_before;
    float    acc_after;
    int      accepted; /* 1 if loss_after <= loss_before, else rolled back */
    uint32_t samples_used;
    size_t   packed_bytes;
} seal_edit_report_t;

void  seal_init(seal_net_t *net, uint64_t seed);
void  seal_sync_packed(seal_net_t *net);

/* Encode arbitrary UTF-8 task/theorem/opcode text into normalized SEAL_IN features */
void  seal_encode_text(const char *text, float out[SEAL_IN]);

/* Multiplication-free BitNet 1.58-bit forward pass producing logits & softmax probs */
int   seal_forward(const seal_net_t *net, const float x[SEAL_IN],
                   float logits_out[SEAL_OUT], float probs_out[SEAL_OUT]);

/* Cross-entropy loss & top-1 accuracy over a batch */
float seal_eval_batch(const seal_net_t *net, const seal_sample_t *batch, size_t n, float *acc_out);

/* Self-Edit step: MeZO O(1)-memory SPSA + Forward-Forward local update + rollback guard */
int   seal_apply_self_edit(seal_net_t *net, const seal_sample_t *batch, size_t n,
                           int mezo_steps, int ff_steps, float lr, float eps,
                           seal_edit_report_t *rep_out);

/* Generate a Self-Edit curriculum batch from a verified text rule + preferred opcode/class */
size_t seal_make_curriculum(const char *rule_text, int target_cls,
                            seal_sample_t *out, size_t max_out);

/* Compact persistence (packed ternary 125 B + scales + SHA3-256 integrity checksum) */
int   seal_save(const seal_net_t *net, const char *path);
int   seal_load(seal_net_t *net, const char *path);

#endif
