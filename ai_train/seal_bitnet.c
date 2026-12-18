#include "seal_bitnet.h"
#include "../security/security.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static uint64_t sm64(uint64_t x) {
    x += 0x9e3779b97f4a7c15ULL;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
    return x ^ (x >> 31);
}

static float clampf(float v, float lo, float hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

void seal_sync_packed(seal_net_t *net) {
    bitnet_quantize(net->lat1, SEAL_HID, SEAL_IN, net->p1, &net->m1);
    bitnet_quantize(net->lat2, SEAL_OUT, SEAL_HID, net->p2, &net->m2);
}

void seal_init(seal_net_t *net, uint64_t seed) {
    if (!net) return;
    memset(net, 0, sizeof(*net));
    net->rng = seed ? seed : 0x5ea1b17ULL;
    uint64_t s = net->rng;
    for (int i = 0; i < SEAL_W1_N; i++) {
        s = sm64(s);
        float u = (float)((int)(s % 2001u) - 1000) / 1000.0f;
        net->lat1[i] = u * 0.6f;
    }
    for (int i = 0; i < SEAL_W2_N; i++) {
        s = sm64(s);
        float u = (float)((int)(s % 2001u) - 1000) / 1000.0f;
        net->lat2[i] = u * 0.6f;
    }
    net->rng = s;
    net->last_loss = 99.0f;
    seal_sync_packed(net);
}

void seal_encode_text(const char *text, float out[SEAL_IN]) {
    for (int i = 0; i < SEAL_IN; i++) out[i] = 0.0f;
    if (!text) return;
    size_t len = strlen(text);
    for (size_t i = 0; i < len; i++) {
        uint8_t c0 = (uint8_t)text[i];
        uint8_t c1 = (i + 1 < len) ? (uint8_t)text[i + 1] : 0;
        uint8_t c2 = (i + 2 < len) ? (uint8_t)text[i + 2] : 0;
        uint64_t h = ((uint64_t)c0 * 131u) ^ ((uint64_t)c1 * 16777619u) ^ ((uint64_t)c2 * 2654435761u);
        h = sm64(h);
        int b0 = (int)(h & 15u);
        int b1 = (int)((h >> 8) & 15u);
        out[b0] += (h & 0x10000u) ? 1.0f : -1.0f;
        out[b1] += (h & 0x20000u) ? 0.5f : -0.5f;
    }
    float norm = 0.0f;
    for (int i = 0; i < SEAL_IN; i++) norm += out[i] * out[i];
    norm = sqrtf(norm);
    if (norm > 1e-6f) {
        for (int i = 0; i < SEAL_IN; i++) out[i] /= norm;
    } else {
        out[0] = 1.0f;
    }
}

int seal_forward(const seal_net_t *net, const float x[SEAL_IN],
                 float logits_out[SEAL_OUT], float probs_out[SEAL_OUT]) {
    if (!net || !x) return 0;
    float h[SEAL_HID];
    float logits[SEAL_OUT];
    bitnet_gemv(&net->m1, x, h);
    for (int i = 0; i < SEAL_HID; i++) {
        if (h[i] < 0.0f) h[i] = 0.0f; /* ReLU */
    }
    bitnet_gemv(&net->m2, h, logits);
    float mx = logits[0];
    int best = 0;
    for (int o = 1; o < SEAL_OUT; o++) {
        if (logits[o] > mx) { mx = logits[o]; best = o; }
    }
    float sum = 0.0f;
    float pr[SEAL_OUT];
    for (int o = 0; o < SEAL_OUT; o++) {
        float z = clampf(logits[o] - mx, -20.0f, 0.0f);
        pr[o] = expf(z);
        sum += pr[o];
    }
    if (sum < 1e-12f) sum = 1.0f;
    for (int o = 0; o < SEAL_OUT; o++) {
        pr[o] /= sum;
        if (logits_out) logits_out[o] = logits[o];
        if (probs_out) probs_out[o] = pr[o];
    }
    return best;
}

float seal_eval_batch(const seal_net_t *net, const seal_sample_t *batch, size_t n, float *acc_out) {
    if (!net || !batch || n == 0) { if (acc_out) *acc_out = 0.0f; return 0.0f; }
    double loss = 0.0, wsum = 0.0;
    size_t ok = 0;
    for (size_t i = 0; i < n; i++) {
        float pr[SEAL_OUT];
        int pred = seal_forward(net, batch[i].x, NULL, pr);
        int t = batch[i].target;
        if (t < 0 || t >= SEAL_OUT) continue;
        float w = batch[i].weight > 0.0f ? batch[i].weight : 1.0f;
        float p = pr[t] < 1e-7f ? 1e-7f : pr[t];
        loss += (double)w * (-(double)logf(p));
        wsum += (double)w;
        if (pred == t) ok++;
    }
    if (acc_out) *acc_out = (float)ok / (float)n;
    return wsum > 0.0 ? (float)(loss / wsum) : 0.0f;
}

/* Smooth latent-weight evaluation (for low-variance MeZO SPSA gradients) */
static float seal_eval_latent(const seal_net_t *net, const seal_sample_t *batch, size_t n) {
    double loss = 0.0, wsum = 0.0;
    for (size_t i = 0; i < n; i++) {
        int t = batch[i].target;
        if (t < 0 || t >= SEAL_OUT) continue;
        float h[SEAL_HID];
        for (int r = 0; r < SEAL_HID; r++) {
            float s = 0.0f;
            const float *wr = net->lat1 + r * SEAL_IN;
            for (int c = 0; c < SEAL_IN; c++) s += wr[c] * batch[i].x[c];
            h[r] = s > 0.0f ? s : 0.0f;
        }
        float lg[SEAL_OUT];
        float mx = -1e30f;
        for (int o = 0; o < SEAL_OUT; o++) {
            float s = 0.0f;
            const float *wo = net->lat2 + o * SEAL_HID;
            for (int r = 0; r < SEAL_HID; r++) s += wo[r] * h[r];
            lg[o] = s;
            if (s > mx) mx = s;
        }
        float sum = 0.0f;
        for (int o = 0; o < SEAL_OUT; o++) sum += expf(clampf(lg[o] - mx, -20.0f, 0.0f));
        float p = expf(clampf(lg[t] - mx, -20.0f, 0.0f)) / (sum > 1e-12f ? sum : 1.0f);
        float w = batch[i].weight > 0.0f ? batch[i].weight : 1.0f;
        loss += (double)w * (-(double)logf(p < 1e-7f ? 1e-7f : p));
        wsum += (double)w;
    }
    return wsum > 0.0 ? (float)(loss / wsum) : 0.0f;
}

/* O(1)-extra-memory in-place Rademacher perturbation by +/- scale */
static void seal_perturb(seal_net_t *net, uint64_t seed, float scale) {
    uint64_t s = seed;
    for (int i = 0; i < SEAL_W1_N; i++) {
        s = sm64(s);
        net->lat1[i] += (s & 1u) ? scale : -scale;
    }
    for (int i = 0; i < SEAL_W2_N; i++) {
        s = sm64(s);
        net->lat2[i] += (s & 1u) ? scale : -scale;
    }
}

/* Local backprop-free Forward-Forward hidden-layer update */
static void seal_ff_step(seal_net_t *net, const float x[SEAL_IN], int is_pos, float lr) {
    const float theta = 2.0f;
    float h[SEAL_HID];
    float g = 0.0f;
    for (int r = 0; r < SEAL_HID; r++) {
        float s = 0.0f;
        for (int c = 0; c < SEAL_IN; c++) s += net->lat1[r * SEAL_IN + c] * x[c];
        h[r] = s > 0.0f ? s : 0.0f;
        g += h[r] * h[r];
    }
    float sig = 1.0f / (1.0f + expf(-clampf(g - theta, -15.0f, 15.0f)));
    float delta = is_pos ? -(1.0f - sig) : sig;
    for (int r = 0; r < SEAL_HID; r++) {
        if (h[r] <= 0.0f) continue;
        float grad = clampf(2.0f * delta * h[r], -2.0f, 2.0f);
        for (int c = 0; c < SEAL_IN; c++) {
            float v = net->lat1[r * SEAL_IN + c] - lr * grad * x[c];
            net->lat1[r * SEAL_IN + c] = clampf(v, -2.5f, 2.5f);
        }
    }
}

int seal_apply_self_edit(seal_net_t *net, const seal_sample_t *batch, size_t n,
                         int mezo_steps, int ff_steps, float lr, float eps,
                         seal_edit_report_t *rep_out) {
    if (!net || !batch || n == 0) return -1;
    if (eps < 1e-4f) eps = 0.05f;
    if (lr <= 0.0f) lr = 0.08f;

    float acc0 = 0.0f, loss0 = seal_eval_batch(net, batch, n, &acc0);
    /* Snapshot latent weights for safe rollback on regression */
    float bak1[SEAL_W1_N], bak2[SEAL_W2_N];
    memcpy(bak1, net->lat1, sizeof(bak1));
    memcpy(bak2, net->lat2, sizeof(bak2));

    /* 1. Optional Forward-Forward local unsupervised/contrastive adaptation */
    for (int s = 0; s < ff_steps; s++) {
        const seal_sample_t *sp = &batch[(size_t)s % n];
        seal_ff_step(net, sp->x, 1, lr * 0.25f);
        float neg[SEAL_IN];
        for (int i = 0; i < SEAL_IN; i++) neg[i] = -sp->x[(i + 5) & 15];
        seal_ff_step(net, neg, 0, lr * 0.25f);
        net->ff_steps_total++;
    }

    /* 2. MeZO O(1)-memory zeroth-order SPSA on latent weights (STE to ternary) */
    for (int s = 0; s < mezo_steps; s++) {
        uint64_t zseed = (net->rng = sm64(net->rng));
        seal_perturb(net, zseed, +eps);
        float lp = seal_eval_latent(net, batch, n);
        seal_perturb(net, zseed, -2.0f * eps);
        float lm = seal_eval_latent(net, batch, n);
        seal_perturb(net, zseed, +eps); /* restore */
        float proj = clampf((lp - lm) / (2.0f * eps), -4.0f, 4.0f);
        seal_perturb(net, zseed, -lr * proj);
        net->mezo_steps_total++;
    }
    for (int i = 0; i < SEAL_W1_N; i++) net->lat1[i] = clampf(net->lat1[i], -2.5f, 2.5f);
    for (int i = 0; i < SEAL_W2_N; i++) net->lat2[i] = clampf(net->lat2[i], -2.5f, 2.5f);

    /* Re-quantize to packed 1.60 bpw ternary and evaluate */
    seal_sync_packed(net);
    float acc1 = 0.0f, loss1 = seal_eval_batch(net, batch, n, &acc1);

    int accepted = (loss1 <= loss0 + 1e-4f || acc1 > acc0 + 1e-4f) ? 1 : 0;
    if (accepted) {
        net->edits_applied++;
        net->last_loss = loss1;
    } else {
        memcpy(net->lat1, bak1, sizeof(bak1));
        memcpy(net->lat2, bak2, sizeof(bak2));
        seal_sync_packed(net);
        net->edits_rolled_back++;
        loss1 = loss0;
        acc1 = acc0;
    }

    if (rep_out) {
        rep_out->loss_before = loss0;
        rep_out->loss_after = loss1;
        rep_out->acc_before = acc0;
        rep_out->acc_after = acc1;
        rep_out->accepted = accepted;
        rep_out->samples_used = (uint32_t)n;
        rep_out->packed_bytes = SEAL_P1_B + SEAL_P2_B;
    }
    return 0;
}

size_t seal_make_curriculum(const char *rule_text, int target_cls,
                            seal_sample_t *out, size_t max_out) {
    if (!rule_text || !out || max_out == 0 || target_cls < 0 || target_cls >= SEAL_OUT) return 0;
    float base[SEAL_IN];
    seal_encode_text(rule_text, base);
    size_t want = max_out < 4 ? max_out : 4;
    for (size_t k = 0; k < want; k++) {
        uint64_t s = sm64(0x13579bdfULL + k * 97ULL + (uint64_t)target_cls);
        for (int i = 0; i < SEAL_IN; i++) {
            s = sm64(s);
            float jitter = (k == 0) ? 0.0f : ((float)((int)(s % 201u) - 100) / 1000.0f);
            out[k].x[i] = base[i] + jitter;
        }
        out[k].target = target_cls;
        out[k].weight = (k == 0) ? 1.5f : 0.8f;
    }
    return want;
}

typedef struct {
    uint32_t magic;
    uint32_t version;
    uint32_t edits_applied;
    uint32_t edits_rolled_back;
    float    scale1;
    float    scale2;
    uint8_t  p1[SEAL_P1_B];
    uint8_t  p2[SEAL_P2_B];
    uint8_t  sha3[32];
} seal_disk_t;

int seal_save(const seal_net_t *net, const char *path) {
    if (!net || !path) return -1;
    seal_disk_t d;
    memset(&d, 0, sizeof(d));
    d.magic = SEAL_MAGIC;
    d.version = 1;
    d.edits_applied = net->edits_applied;
    d.edits_rolled_back = net->edits_rolled_back;
    d.scale1 = net->m1.scale;
    d.scale2 = net->m2.scale;
    memcpy(d.p1, net->p1, SEAL_P1_B);
    memcpy(d.p2, net->p2, SEAL_P2_B);
    sha3_256((const uint8_t *)&d, offsetof(seal_disk_t, sha3), d.sha3);
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    int we = (fwrite(&d, 1, sizeof(d), f) != sizeof(d));
    if (fclose(f) != 0 || we) return -1;
    return 0;
}

int seal_load(seal_net_t *net, const char *path) {
    if (!net || !path) return -1;
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    seal_disk_t d;
    size_t got = fread(&d, 1, sizeof(d), f);
    fclose(f);
    if (got != sizeof(d) || d.magic != SEAL_MAGIC || d.version != 1) return -1;
    uint8_t exp[32];
    sha3_256((const uint8_t *)&d, offsetof(seal_disk_t, sha3), exp);
    uint8_t diff = 0;
    for (int i = 0; i < 32; i++) diff |= (uint8_t)(exp[i] ^ d.sha3[i]);
    if (diff != 0) return -2;
    seal_init(net, 0x5ea1b17ULL);
    memcpy(net->p1, d.p1, SEAL_P1_B);
    memcpy(net->p2, d.p2, SEAL_P2_B);
    net->m1.scale = d.scale1;
    net->m2.scale = d.scale2;
    bitnet_dequantize(&net->m1, net->lat1);
    bitnet_dequantize(&net->m2, net->lat2);
    net->edits_applied = d.edits_applied;
    net->edits_rolled_back = d.edits_rolled_back;
    return 0;
}
