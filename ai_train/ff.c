#include "ai_train.h"
#include <math.h>
#include <string.h>

static uint32_t ffrng = 2026u;
static float ffrand(void) {
    ffrng = ffrng * 1664525u + 1013904223u;
    return ((float)(ffrng >> 8) / 8388608.0f) - 1.0f;
}

static float sigmoidf(float z) {
    if (z > 20.0f) return 1.0f;
    if (z < -20.0f) return 0.0f;
    return 1.0f / (1.0f + expf(-z));
}

static void l2_normalize(const float *in, float *out, int n) {
    float s = 1e-8f;
    for (int i = 0; i < n; i++) s += in[i] * in[i];
    float inv = 1.0f / sqrtf(s);
    for (int i = 0; i < n; i++) out[i] = in[i] * inv;
}

void ff_init(ff_net_t *net, float theta) {
    ffrng = 2026u;
    net->theta = theta;
    for (int h = 0; h < FF_H1; h++) {
        for (int i = 0; i < FF_IN; i++) net->w1[h][i] = ffrand() * 0.6f;
        net->b1[h] = 0.0f;
    }
    for (int h = 0; h < FF_H2; h++) {
        for (int i = 0; i < FF_H1; i++) net->w2[h][i] = ffrand() * 0.5f;
        net->b2[h] = 0.0f;
    }
}

void ff_train_step(ff_net_t *net, const float x[FF_IN], int is_pos, float lr) {
    /* Layer 1 local update (ReLU, zero backprop from layer 2) */
    float h1[FF_H1], h1n[FF_H1];
    float g1 = 0.0f;
    for (int h = 0; h < FF_H1; h++) {
        float s = net->b1[h];
        for (int i = 0; i < FF_IN; i++) s += net->w1[h][i] * x[i];
        h1[h] = s > 0.0f ? s : 0.0f;
        g1 += h1[h] * h1[h];
    }
    float p1 = sigmoidf(g1 - net->theta);
    /* Loss_pos = log(1 + exp(-(g-th))), dL/dg = -(1-p)
     * Loss_neg = log(1 + exp(+(g-th))), dL/dg = +p */
    float d1 = is_pos ? -(1.0f - p1) : p1;
    l2_normalize(h1, h1n, FF_H1); /* detach & normalize before layer 2 */
    for (int h = 0; h < FF_H1; h++) {
        if (h1[h] > 0.0f) {
            float g = 2.0f * d1 * h1[h];
            net->b1[h] -= lr * g;
            for (int i = 0; i < FF_IN; i++) net->w1[h][i] -= lr * g * x[i];
        }
    }

    /* Layer 2 local update on detached normalized h1 */
    float h2[FF_H2], g2 = 0.0f;
    for (int h = 0; h < FF_H2; h++) {
        float s = net->b2[h];
        for (int i = 0; i < FF_H1; i++) s += net->w2[h][i] * h1n[i];
        h2[h] = s > 0.0f ? s : 0.0f;
        g2 += h2[h] * h2[h];
    }
    float p2 = sigmoidf(g2 - net->theta);
    float d2 = is_pos ? -(1.0f - p2) : p2;
    for (int h = 0; h < FF_H2; h++) {
        if (h2[h] > 0.0f) {
            float g = 2.0f * d2 * h2[h];
            net->b2[h] -= lr * g;
            for (int i = 0; i < FF_H1; i++) net->w2[h][i] -= lr * g * h1n[i];
        }
    }
}

float ff_goodness(const ff_net_t *net, const float x[FF_IN]) {
    float h1[FF_H1], h1n[FF_H1], g1 = 0.0f, g2 = 0.0f;
    for (int h = 0; h < FF_H1; h++) {
        float s = net->b1[h];
        for (int i = 0; i < FF_IN; i++) s += net->w1[h][i] * x[i];
        h1[h] = s > 0.0f ? s : 0.0f;
        g1 += h1[h] * h1[h];
    }
    l2_normalize(h1, h1n, FF_H1);
    for (int h = 0; h < FF_H2; h++) {
        float s = net->b2[h];
        for (int i = 0; i < FF_H1; i++) s += net->w2[h][i] * h1n[i];
        float a = s > 0.0f ? s : 0.0f;
        g2 += a * a;
    }
    return g1 + g2;
}

int ff_predict_xor(const ff_net_t *net, float a, float b) {
    float x0[FF_IN] = { a, b, 1.0f, -1.0f };
    float x1[FF_IN] = { a, b, -1.0f, 1.0f };
    return ff_goodness(net, x1) > ff_goodness(net, x0) ? 1 : 0;
}
