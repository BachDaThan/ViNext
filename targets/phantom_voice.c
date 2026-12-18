#include "phantom_reality.h"
#include <math.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static const vn_voice_seed_t VOICE_SEEDS[VN_VOICE_PERSONA_COUNT] = {
    { "narrator",  0x564e0001u, 138.0f, 1.00f, 0.80f, 1.00f, 0.020f, 0.30f, 0.12f, 105, 260, 35, (uint16_t)sizeof(vn_voice_seed_t) },
    { "companion", 0x564e0002u, 164.0f, 1.02f, 0.82f, 1.045f, 0.045f, 0.48f, 0.18f, 115, 275, 45, (uint16_t)sizeof(vn_voice_seed_t) },
    { "coach",     0x564e0003u, 151.0f, 1.08f, 0.86f, 0.965f, 0.012f, 0.62f, 0.20f,  85, 220, 25, (uint16_t)sizeof(vn_voice_seed_t) },
    { "announcer", 0x564e0004u, 132.0f, 1.04f, 0.90f, 0.925f, 0.008f, 0.38f, 0.10f,  75, 205, 15, (uint16_t)sizeof(vn_voice_seed_t) }
};

typedef struct {
    double rms;
    double zcr;
    double clip_ratio;
    double spectral_tilt;
    double pitch_hz;
    double metamorphic_error;
} vn_pcm_features_t;

static float clampf_local(float v, float lo, float hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

static double clampd_local(double v, double lo, double hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

size_t vn_voice_seed_count(void) {
    return VN_VOICE_PERSONA_COUNT;
}

const vn_voice_seed_t *vn_voice_seed_get(size_t index, size_t *seed_bytes_out) {
    if (index >= VN_VOICE_PERSONA_COUNT) {
        if (seed_bytes_out) *seed_bytes_out = 0;
        return NULL;
    }
    if (seed_bytes_out) *seed_bytes_out = VOICE_SEEDS[index].payload_bytes;
    return &VOICE_SEEDS[index];
}

void vn_voice_adaptation_init(vn_voice_adaptation_t *adaptation, size_t persona) {
    if (!adaptation) return;
    memset(adaptation, 0, sizeof(*adaptation));
    if (persona >= VN_VOICE_PERSONA_COUNT) return;
    adaptation->canonical_id = VOICE_SEEDS[persona].canonical_id;
    adaptation->f0_scale = 1.0f;
    adaptation->speed_scale = 1.0f;
    adaptation->volume_scale = 1.0f;
    adaptation->pause_scale = 1.0f;
}

static float adaptation_scale(float value) {
    return isfinite(value) && value > 0.05f ? value : 1.0f;
}

static uint16_t scaled_pause(uint16_t base, float scale) {
    float v = (float)base * scale;
    if (v < 20.0f) v = 20.0f;
    if (v > 1200.0f) v = 1200.0f;
    return (uint16_t)lrintf(v);
}

size_t vn_voice_synthesize_stream(size_t persona, vn_media_context_t context,
                                  vn_emotion_t emotion,
                                  const vn_voice_adaptation_t *adaptation,
                                  const char *utf8_text, tts_pcm_cb on_pcm, void *ctx) {
    if (persona >= VN_VOICE_PERSONA_COUNT || !utf8_text ||
        context < VN_MEDIA_GAME || context > VN_MEDIA_CALL ||
        emotion < VN_EMOTION_NEUTRAL || emotion > VN_EMOTION_SAD) return 0;
    const vn_voice_seed_t *seed = &VOICE_SEEDS[persona];
    if (adaptation && adaptation->canonical_id != 0 &&
        adaptation->canonical_id != seed->canonical_id) return 0;

    tts_cfg_t cfg;
    tts_default_cfg(&cfg);
    cfg.sample_rate = 16000;
    cfg.base_f0_hz = seed->base_f0_hz;
    cfg.speed = seed->speed;
    cfg.volume = seed->volume;
    cfg.formant_scale = seed->formant_scale;
    cfg.breathiness = seed->breathiness;
    cfg.pause_comma_ms = seed->pause_comma_ms;
    cfg.pause_sentence_ms = seed->pause_sentence_ms;
    cfg.breath_pause_ms = seed->breath_pause_ms;

    if (context == VN_MEDIA_GAME) {
        cfg.speed *= 1.08f;
        cfg.volume *= 0.88f;
        cfg.pause_sentence_ms = scaled_pause(cfg.pause_sentence_ms, 0.82f);
    } else if (context == VN_MEDIA_VIDEO) {
        cfg.speed *= 0.98f;
        cfg.volume *= 0.94f;
    } else {
        cfg.speed *= 1.02f;
        cfg.volume *= 1.02f;
        cfg.pause_comma_ms = scaled_pause(cfg.pause_comma_ms, 0.90f);
    }

    static const float EMOTION_CONTOUR[5] = { 0.0f, 0.32f, 0.82f, -0.28f, -0.58f };
    float expression = EMOTION_CONTOUR[(unsigned)emotion] * seed->emotion_intensity;
    float f0_scale = 1.0f, speed_scale = 1.0f, volume_scale = 1.0f, pause_scale = 1.0f;
    float breath_delta = 0.0f, emotion_delta = 0.0f;
    if (adaptation) {
        f0_scale = adaptation_scale(adaptation->f0_scale);
        speed_scale = adaptation_scale(adaptation->speed_scale);
        volume_scale = adaptation_scale(adaptation->volume_scale);
        pause_scale = adaptation_scale(adaptation->pause_scale);
        breath_delta = isfinite(adaptation->breath_delta) ? adaptation->breath_delta : 0.0f;
        emotion_delta = isfinite(adaptation->emotion_delta) ? adaptation->emotion_delta : 0.0f;
    }
    cfg.base_f0_hz *= f0_scale * (1.0f + seed->pitch_variance * expression * 0.035f);
    cfg.speed *= speed_scale;
    cfg.volume *= volume_scale;
    cfg.formant_scale = clampf_local(cfg.formant_scale, 0.90f, 1.10f);
    cfg.breathiness = clampf_local(cfg.breathiness + breath_delta, 0.0f, 0.15f);
    cfg.emotion_contour = clampf_local(expression + emotion_delta, -1.0f, 1.0f);
    cfg.pause_comma_ms = scaled_pause(cfg.pause_comma_ms, pause_scale);
    cfg.pause_sentence_ms = scaled_pause(cfg.pause_sentence_ms, pause_scale);
    cfg.breath_pause_ms = scaled_pause(cfg.breath_pause_ms, pause_scale);
    return tts_synthesize_stream(utf8_text, &cfg, on_pcm, ctx);
}

static double estimate_pitch_hz(const int16_t *pcm, size_t samples, uint32_t sample_rate) {
    size_t frame = samples < 4096u ? samples : 4096u;
    if (frame < 512u) return 0.0;
    double mean = 0.0;
    for (size_t i = 0; i < frame; i++) mean += (double)pcm[i];
    mean /= (double)frame;

    int min_lag = (int)(sample_rate / 500u);
    int max_lag = (int)(sample_rate / 55u);
    if (min_lag < 16) min_lag = 16;
    if (max_lag > (int)(frame / 2u)) max_lag = (int)(frame / 2u);
    if (max_lag <= min_lag) return 0.0;

    double best_corr = -1.0;
    int best_lag = 0;
    size_t stride = frame > 2048u ? 2u : 1u;
    for (int lag = min_lag; lag <= max_lag; lag++) {
        double cross = 0.0, e0 = 0.0, e1 = 0.0;
        size_t end = frame - (size_t)lag;
        for (size_t i = 0; i < end; i += stride) {
            double a = (double)pcm[i] - mean;
            double b = (double)pcm[i + (size_t)lag] - mean;
            cross += a * b;
            e0 += a * a;
            e1 += b * b;
        }
        double denom = sqrt(e0 * e1);
        double corr = denom > 1.0 ? cross / denom : 0.0;
        if (corr > best_corr) { best_corr = corr; best_lag = lag; }
    }
    if (best_lag == 0 || best_corr < 0.18) return 0.0;
    return (double)sample_rate / (double)best_lag;
}

static int analyze_pcm(const int16_t *pcm, size_t samples, uint32_t sample_rate,
                       vn_pcm_features_t *features) {
    if (!pcm || !features || sample_rate < 8000u || sample_rate > 48000u ||
        samples < 64u || samples > (size_t)sample_rate * 120u) return -1;
    double sum_sq = 0.0, diff_sq = 0.0;
    size_t zc = 0, clipped = 0;
    for (size_t i = 0; i < samples; i++) {
        double x = (double)pcm[i] / 32768.0;
        sum_sq += x * x;
        int32_t a = pcm[i];
        if (a < 0) a = -a;
        if (a >= 32760) clipped++;
        if (i > 0) {
            int32_t p = pcm[i - 1];
            if ((p < 0 && pcm[i] >= 0) || (p >= 0 && pcm[i] < 0)) zc++;
            double d = ((double)pcm[i] - (double)pcm[i - 1]) / 32768.0;
            diff_sq += d * d;
        }
    }
    double rms = sqrt(sum_sq / (double)samples);
    double zcr = (double)zc / (double)(samples - 1u);
    double diff_rms = sqrt(diff_sq / (double)(samples - 1u));
    double tilt = diff_rms / (2.0 * rms + 1.0e-9);
    double rev_sum_sq = 0.0;
    size_t rev_zc = 0;
    for (size_t i = 0; i < samples; i++) {
        double x = (double)pcm[samples - 1u - i] / 32768.0;
        rev_sum_sq += x * x;
        if (i > 0) {
            int16_t a = pcm[samples - i];
            int16_t b = pcm[samples - 1u - i];
            if ((a < 0 && b >= 0) || (a >= 0 && b < 0)) rev_zc++;
        }
    }
    double rev_rms = sqrt(rev_sum_sq / (double)samples);
    double rev_zcr = (double)rev_zc / (double)(samples - 1u);
    features->rms = rms;
    features->zcr = zcr;
    features->clip_ratio = (double)clipped / (double)samples;
    features->spectral_tilt = clampd_local(tilt, 0.0, 1.5);
    features->pitch_hz = estimate_pitch_hz(pcm, samples, sample_rate);
    features->metamorphic_error = fabs(rms - rev_rms) + fabs(zcr - rev_zcr);
    return 0;
}

int vn_voice_metamorphic_gate(size_t persona, const int16_t *pcm, size_t samples,
                              uint32_t sample_rate, vn_voice_gate_report_t *report) {
    if (report) memset(report, 0, sizeof(*report));
    if (persona >= VN_VOICE_PERSONA_COUNT || !report) return 0;
    report->checks_total = 6;
    vn_pcm_features_t f;
    memset(&f, 0, sizeof(f));
    if (analyze_pcm(pcm, samples, sample_rate, &f) != 0) return 0;
    report->rms = (float)f.rms;
    report->zero_crossing_rate = (float)f.zcr;
    report->pitch_hz = (float)f.pitch_hz;
    report->spectral_tilt = (float)f.spectral_tilt;
    report->metamorphic_error = (float)f.metamorphic_error;

    uint32_t passed = 0;
    if (pcm && samples >= 64u && sample_rate >= 8000u && sample_rate <= 48000u) passed++;
    if (f.rms >= 0.003 && f.rms <= 0.95) passed++;
    if (f.zcr >= 0.001 && f.zcr <= 0.80) passed++;
    if (f.clip_ratio <= 0.02) passed++;
    if (f.pitch_hz >= 55.0 && f.pitch_hz <= 500.0) passed++;
    if (f.metamorphic_error <= 1.0e-6) passed++;
    report->checks_passed = passed;
    report->passed = (uint8_t)(passed == report->checks_total);
    return report->passed ? 1 : 0;
}

static void make_seal_features(const vn_pcm_features_t *f, size_t persona,
                               int quality_class, float out[SEAL_IN]) {
    for (int i = 0; i < SEAL_IN; i++) out[i] = 0.0f;
    out[0] = clampf_local((float)(f->rms * 2.5), 0.0f, 1.0f);
    out[1] = clampf_local((float)(f->zcr * 2.0), 0.0f, 1.0f);
    out[2] = clampf_local((float)(f->pitch_hz / 500.0), 0.0f, 1.0f);
    out[3] = clampf_local((float)(f->spectral_tilt / 1.5), 0.0f, 1.0f);
    out[4] = clampf_local((float)quality_class / (float)(SEAL_OUT - 1), 0.0f, 1.0f);
    out[5] = (float)persona / (float)(VN_VOICE_PERSONA_COUNT - 1u);
    out[6] = clampf_local((float)f->clip_ratio * 20.0f, 0.0f, 1.0f);
    out[7] = clampf_local((float)(f->metamorphic_error * 10000.0), 0.0f, 1.0f);
    out[8] = 1.0f - out[0];
    out[9] = 1.0f - out[1];
    out[10] = 1.0f - out[2];
    out[11] = 1.0f - out[3];
    out[12] = (quality_class & 1) ? 1.0f : -1.0f;
    out[13] = ((quality_class >> 1) & 1) ? 1.0f : -1.0f;
    out[14] = 0.5f - out[5];
    out[15] = 1.0f;
}

int vn_voice_evolve(seal_net_t *net, size_t persona, const int16_t *reference_pcm,
                    size_t samples, int quality_class,
                    vn_voice_adaptation_t *adaptation,
                    vn_voice_evolution_report_t *report) {
    if (report) memset(report, 0, sizeof(*report));
    if (!net || !adaptation || !report || persona >= VN_VOICE_PERSONA_COUNT ||
        quality_class < 0 || quality_class >= SEAL_OUT) return -1;
    const vn_voice_seed_t *seed = &VOICE_SEEDS[persona];
    if (adaptation->canonical_id != 0 && adaptation->canonical_id != seed->canonical_id) {
        report->canonical_preserved = 0;
        return -2;
    }

    vn_pcm_features_t f;
    memset(&f, 0, sizeof(f));
    if (analyze_pcm(reference_pcm, samples, 16000u, &f) != 0) return -1;
    vn_voice_metamorphic_gate(persona, reference_pcm, samples, 16000u, &report->acoustic_gate);
    if (!report->acoustic_gate.passed) {
        report->canonical_preserved = 1;
        return 0;
    }

    vn_voice_adaptation_t next = *adaptation;
    if (next.canonical_id == 0) vn_voice_adaptation_init(&next, persona);
    next.f0_scale = clampf_local(adaptation_scale(next.f0_scale), 0.92f, 1.08f);
    next.speed_scale = clampf_local(adaptation_scale(next.speed_scale), 0.90f, 1.10f);
    next.volume_scale = clampf_local(adaptation_scale(next.volume_scale), 0.85f, 1.15f);
    next.pause_scale = clampf_local(adaptation_scale(next.pause_scale), 0.80f, 1.20f);
    if (!isfinite(next.breath_delta)) next.breath_delta = 0.0f;
    if (!isfinite(next.emotion_delta)) next.emotion_delta = 0.0f;

    seal_sample_t batch[4];
    float base[SEAL_IN];
    make_seal_features(&f, persona, quality_class, base);
    for (size_t s = 0; s < 4u; s++) {
        for (int j = 0; j < SEAL_IN; j++) {
            float jitter = s == 0 ? 0.0f : (float)(((int)((s * 17u + (size_t)j * 11u) % 9u) - 4)) * 0.0025f;
            batch[s].x[j] = clampf_local(base[j] + jitter, -1.0f, 1.0f);
        }
        batch[s].target = quality_class;
        batch[s].weight = s == 0 ? 1.5f : 1.0f;
    }
    seal_edit_report_t edit;
    memset(&edit, 0, sizeof(edit));
    if (seal_apply_self_edit(net, batch, 4u, 6, 2, 0.025f, 0.04f, &edit) != 0) return -3;
    report->loss_before = edit.loss_before;
    report->loss_after = edit.loss_after;
    float probs[SEAL_OUT];
    (void)seal_forward(net, batch[0].x, NULL, probs);
    report->confidence = probs[quality_class];
    report->canonical_preserved = (uint8_t)(next.canonical_id == seed->canonical_id);

    if (edit.accepted && report->canonical_preserved) {
        float target_f0 = seed->base_f0_hz;
        if (f.pitch_hz > 1.0) {
            float ratio = target_f0 / (float)f.pitch_hz;
            next.f0_scale = clampf_local(next.f0_scale + 0.015f * (ratio - 1.0f), 0.92f, 1.08f);
        }
        next.volume_scale = clampf_local(next.volume_scale + 0.015f * (0.18f - (float)f.rms), 0.85f, 1.15f);
        next.breath_delta = clampf_local(next.breath_delta + 0.008f * (0.38f - (float)f.spectral_tilt), -0.03f, 0.03f);
        next.emotion_delta = clampf_local(next.emotion_delta + ((float)quality_class - 4.5f) * 0.002f, -0.05f, 0.05f);
        next.accepted_edits++;
        *adaptation = next;
        report->accepted_edits = next.accepted_edits;
        report->accepted = 1;
    } else {
        report->accepted_edits = adaptation->accepted_edits;
        report->accepted = 0;
    }
    return 0;
}
