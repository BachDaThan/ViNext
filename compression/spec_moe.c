#include "spec_moe.h"
#include <math.h>
#include <string.h>

static uint64_t sm_next(uint64_t *s) {
    uint64_t x = (*s += 0x9e3779b97f4a7c15ULL);
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
    return x ^ (x >> 31);
}

static float sm_uf(uint64_t *s) {
    return (float)((int)(sm_next(s) % 2001u) - 1000) / 1000.0f;
}

static void softmax_vec(const float *logits, float *probs, int n) {
    float mx = logits[0];
    for (int i = 1; i < n; i++) if (logits[i] > mx) mx = logits[i];
    float sum = 0.0f;
    for (int i = 0; i < n; i++) {
        float z = logits[i] - mx;
        if (z < -20.0f) z = -20.0f;
        probs[i] = expf(z);
        sum += probs[i];
    }
    if (sum < 1e-12f) sum = 1.0f;
    for (int i = 0; i < n; i++) probs[i] /= sum;
}

/* Compact rank-2 power-iteration factorization of residual matrix R[MOE_OUT x MOE_DIM] */
static void quantize_svd_residual(const float *R, moe_expert_t *ex) {
    double Rd[MOE_MAT_N], approx[MOE_MAT_N];
    for (int i = 0; i < MOE_MAT_N; i++) Rd[i] = (double)R[i];
    (void)svd_lowrank_approx(Rd, MOE_OUT, MOE_DIM, MOE_SVD_RANK, approx);

    /* Extract quantized U (MOE_OUT x 2) and V (2 x MOE_DIM) via 2-step deflated power iteration */
    float cur[MOE_MAT_N];
    for (int i = 0; i < MOE_MAT_N; i++) cur[i] = (float)approx[i];
    float u_f[MOE_SVD_RANK][MOE_OUT];
    float v_f[MOE_SVD_RANK][MOE_DIM];
    float max_abs = 1e-6f;
    for (int r = 0; r < MOE_SVD_RANK; r++) {
        float u[MOE_OUT], v[MOE_DIM];
        for (int i = 0; i < MOE_OUT; i++) u[i] = (i == r) ? 1.0f : 0.1f;
        for (int it = 0; it < 12; it++) {
            float vn = 0.0f;
            for (int c = 0; c < MOE_DIM; c++) {
                float s = 0.0f;
                for (int i = 0; i < MOE_OUT; i++) s += cur[i * MOE_DIM + c] * u[i];
                v[c] = s; vn += s * s;
            }
            vn = sqrtf(vn);
            if (vn < 1e-8f) break;
            for (int c = 0; c < MOE_DIM; c++) v[c] /= vn;
            float un = 0.0f;
            for (int i = 0; i < MOE_OUT; i++) {
                float s = 0.0f;
                for (int c = 0; c < MOE_DIM; c++) s += cur[i * MOE_DIM + c] * v[c];
                u[i] = s; un += s * s;
            }
            un = sqrtf(un);
            if (un < 1e-8f) break;
            for (int i = 0; i < MOE_OUT; i++) u[i] /= un;
        }
        float sigma = 0.0f;
        for (int i = 0; i < MOE_OUT; i++)
            for (int c = 0; c < MOE_DIM; c++) sigma += u[i] * cur[i * MOE_DIM + c] * v[c];
        float ss = sqrtf(fabsf(sigma));
        float sgn = sigma >= 0.0f ? 1.0f : -1.0f;
        for (int i = 0; i < MOE_OUT; i++) {
            u_f[r][i] = u[i] * ss * sgn;
            if (fabsf(u_f[r][i]) > max_abs) max_abs = fabsf(u_f[r][i]);
        }
        for (int c = 0; c < MOE_DIM; c++) {
            v_f[r][c] = v[c] * ss;
            if (fabsf(v_f[r][c]) > max_abs) max_abs = fabsf(v_f[r][c]);
        }
        for (int i = 0; i < MOE_OUT; i++)
            for (int c = 0; c < MOE_DIM; c++) cur[i * MOE_DIM + c] -= u_f[r][i] * v_f[r][c];
    }
    ex->res_scale = max_abs / 127.0f;
    for (int r = 0; r < MOE_SVD_RANK; r++) {
        for (int i = 0; i < MOE_OUT; i++) {
            int q = (int)lrintf(u_f[r][i] / ex->res_scale);
            if (q > 127) q = 127;
            if (q < -127) q = -127;
            ex->res_u[i * MOE_SVD_RANK + r] = (int8_t)q;
        }
        for (int c = 0; c < MOE_DIM; c++) {
            int q = (int)lrintf(v_f[r][c] / ex->res_scale);
            if (q > 127) q = 127;
            if (q < -127) q = -127;
            ex->res_v[r * MOE_DIM + c] = (int8_t)q;
        }
    }
}

int spec_moe_build_demo(spec_moe_t *m, uint64_t seed) {
    if (!m) return -1;
    memset(m, 0, sizeof(*m));
    uint64_t s = seed ? seed : 0x60e0e60ULL;
    m->num_codes = MOE_VQ_CODES;

    /* Shared structured backbone + per-expert low-rank specialization (so Little draft agrees often) */
    float backbone[MOE_MAT_N];
    for (int i = 0; i < MOE_OUT; i++) {
        for (int c = 0; c < MOE_DIM; c++) {
            backbone[i * MOE_DIM + c] = (i == c ? 1.4f : 0.0f) + 0.35f * sm_uf(&s);
        }
    }

    float all_w[MOE_NUM_EXPERTS][MOE_MAT_N];
    float flat[MOE_NUM_EXPERTS * MOE_MAT_N];
    for (int e = 0; e < MOE_NUM_EXPERTS; e++) {
        float pnorm = 0.0f;
        for (int c = 0; c < MOE_DIM; c++) {
            float v = ((c % MOE_NUM_EXPERTS) == e ? 1.0f : 0.0f) + 0.15f * sm_uf(&s);
            m->experts[e].gate_proto[c] = v;
            pnorm += v * v;
        }
        pnorm = sqrtf(pnorm);
        if (pnorm > 1e-6f) for (int c = 0; c < MOE_DIM; c++) m->experts[e].gate_proto[c] /= pnorm;

        /* Expert weight = backbone + small rank-2 specialization */
        float u0[MOE_OUT], v0[MOE_DIM];
        for (int i = 0; i < MOE_OUT; i++) u0[i] = sm_uf(&s) * 0.45f;
        for (int c = 0; c < MOE_DIM; c++) v0[c] = sm_uf(&s) * 0.45f;
        for (int i = 0; i < MOE_OUT; i++) {
            for (int c = 0; c < MOE_DIM; c++) {
                float w = backbone[i * MOE_DIM + c] + u0[i] * v0[c];
                all_w[e][i * MOE_DIM + c] = w;
                flat[e * MOE_MAT_N + i * MOE_DIM + c] = w;
            }
        }
    }

    /* Compress all 8 experts jointly via Sub-1-bit VQ (0.50 bpw) */
    uint8_t all_idx[MOE_NUM_EXPERTS * MOE_VQ_BLOCKS];
    size_t nb = vq_compress_sub1bit(flat, MOE_NUM_EXPERTS * MOE_MAT_N, all_idx,
                                    m->codebook, m->num_codes, 12);
    if (nb != MOE_NUM_EXPERTS * MOE_VQ_BLOCKS) return -2;

    for (int e = 0; e < MOE_NUM_EXPERTS; e++) {
        memcpy(m->experts[e].vq_idx, all_idx + e * MOE_VQ_BLOCKS, MOE_VQ_BLOCKS);
        float vq_rec[MOE_MAT_N], resid[MOE_MAT_N];
        vq_decompress_sub1bit(m->experts[e].vq_idx, MOE_VQ_BLOCKS, m->codebook, vq_rec);
        for (int i = 0; i < MOE_MAT_N; i++) resid[i] = all_w[e][i] - vq_rec[i];
        quantize_svd_residual(resid, &m->experts[e]);

        float full_rec[MOE_MAT_N];
        spec_moe_decompress_expert(m, e, full_rec);
        double mse = 0.0;
        for (int i = 0; i < MOE_MAT_N; i++) {
            double d = (double)all_w[e][i] - (double)full_rec[i];
            mse += d * d;
        }
        m->experts[e].mse_vs_fp32 = (float)(mse / (double)MOE_MAT_N);
    }

    /* Quantize resident Little draft brain to BitNet 1.58-bit (1.60 bpw) */
    bitnet_quantize(backbone, MOE_OUT, MOE_DIM, m->draft_packed, &m->draft_mat);
    return 0;
}

void spec_moe_route(const spec_moe_t *m, const float x[MOE_DIM],
                    int top_idx[MOE_TOP_K], float top_w[MOE_TOP_K]) {
    float scores[MOE_NUM_EXPERTS];
    float xnorm = 0.0f;
    for (int c = 0; c < MOE_DIM; c++) xnorm += x[c] * x[c];
    xnorm = sqrtf(xnorm);
    if (xnorm < 1e-6f) xnorm = 1.0f;
    for (int e = 0; e < MOE_NUM_EXPERTS; e++) {
        float dot = 0.0f;
        for (int c = 0; c < MOE_DIM; c++) dot += x[c] * m->experts[e].gate_proto[c];
        scores[e] = dot / xnorm;
    }
    int b0 = 0, b1 = 1;
    if (scores[b1] > scores[b0]) { b0 = 1; b1 = 0; }
    for (int e = 2; e < MOE_NUM_EXPERTS; e++) {
        if (scores[e] > scores[b0]) { b1 = b0; b0 = e; }
        else if (scores[e] > scores[b1]) { b1 = e; }
    }
    top_idx[0] = b0; top_idx[1] = b1;
    float mx = scores[b0];
    float w0 = expf((scores[b0] - mx) * 3.0f);
    float w1 = expf((scores[b1] - mx) * 3.0f);
    top_w[0] = w0 / (w0 + w1);
    top_w[1] = w1 / (w0 + w1);
}

void spec_moe_decompress_expert(const spec_moe_t *m, int expert_id, float out_w[MOE_MAT_N]) {
    const moe_expert_t *ex = &m->experts[expert_id];
    vq_decompress_sub1bit(ex->vq_idx, MOE_VQ_BLOCKS, m->codebook, out_w);
    float sc2 = ex->res_scale * ex->res_scale;
    for (int i = 0; i < MOE_OUT; i++) {
        for (int c = 0; c < MOE_DIM; c++) {
            float acc = 0.0f;
            for (int r = 0; r < MOE_SVD_RANK; r++) {
                acc += (float)ex->res_u[i * MOE_SVD_RANK + r] * (float)ex->res_v[r * MOE_DIM + c];
            }
            out_w[i * MOE_DIM + c] += acc * sc2;
        }
    }
}

int spec_moe_step(spec_moe_t *m, const float x[MOE_DIM], float rng_u01,
                  spec_moe_scratch_t *scratch, spec_step_result_t *res) {
    if (!m || !x || !scratch || !res) return -1;
    memset(res, 0, sizeof(*res));

    /* 1. Resident Little draft proposal (mul-free BitNet 1.58-bit) */
    bitnet_gemv(&m->draft_mat, x, res->draft_logits);
    float p_draft[MOE_OUT];
    softmax_vec(res->draft_logits, p_draft, MOE_OUT);
    int dt = 0;
    for (int i = 1; i < MOE_OUT; i++) if (p_draft[i] > p_draft[dt]) dt = i;
    res->draft_token = dt;

    /* 2. Route to strictly Top-2 experts & materialize into zero-alloc scratch */
    spec_moe_route(m, x, res->top_experts, res->top_weights);
    for (int k = 0; k < MOE_TOP_K; k++) {
        spec_moe_decompress_expert(m, res->top_experts[k], scratch->active_w[k]);
        m->experts_loaded++;
        for (int i = 0; i < MOE_OUT; i++) {
            float s = 0.0f;
            const float *row = scratch->active_w[k] + i * MOE_DIM;
            for (int c = 0; c < MOE_DIM; c++) s += row[c] * x[c];
            scratch->expert_out[k][i] = s;
        }
    }
    for (int i = 0; i < MOE_OUT; i++) {
        res->big_logits[i] = res->top_weights[0] * scratch->expert_out[0][i] +
                             res->top_weights[1] * scratch->expert_out[1][i];
    }
    float p_big[MOE_OUT];
    softmax_vec(res->big_logits, p_big, MOE_OUT);

    /* 3. Leviathan-style speculative acceptance test: min(1, p_big(dt) / p_draft(dt)) */
    float ratio = p_big[dt] / (p_draft[dt] > 1e-6f ? p_draft[dt] : 1e-6f);
    if (ratio > 1.0f) ratio = 1.0f;
    res->accept_prob = ratio;
    m->draft_proposals++;
    if (rng_u01 <= ratio) {
        res->accepted = 1;
        res->final_token = dt;
        m->draft_accepted++;
    } else {
        /* Fallback to argmax of normalized residual max(0, p_big - p_draft) */
        int best = 0;
        float bd = -1.0f;
        for (int i = 0; i < MOE_OUT; i++) {
            float d = p_big[i] - p_draft[i];
            if (d > bd) { bd = d; best = i; }
        }
        res->accepted = 0;
        res->final_token = best;
    }
    return 0;
}

double spec_moe_vq_bpw(void) {
    /* 1 byte (8 bits) per VQ_BLOCK (16) floats = 0.50 bpw */
    return 8.0 / (double)VQ_BLOCK;
}

size_t spec_moe_cold_bytes(void) {
    /* Per expert: VQ indices (16 B) + int8 SVD U (32 B) + int8 SVD V (32 B) + scale (4 B) */
    return (size_t)MOE_NUM_EXPERTS * (MOE_VQ_BLOCKS + MOE_OUT * MOE_SVD_RANK + MOE_SVD_RANK * MOE_DIM + sizeof(float));
}

size_t spec_moe_fp32_bytes(void) {
    return (size_t)MOE_NUM_EXPERTS * MOE_MAT_N * sizeof(float);
}
