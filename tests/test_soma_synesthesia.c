/*
 * ViNext v9.0 OMNI-SYNTHESIS — Pillar 5 test:
 *   core/soma_interoception.c  (10 kHz vector + SOMA-PULSE wire)
 *   ai_train/synesthesia_hdc.c (SDF vision / 32-band audio / TSDF+IMU touch
 *                               + SNN LIF+STDP cross-sense binding)
 */
#include "../core/soma_interoception.h"
#include "../core/world_sim.h"
#include "../ai_train/synesthesia_hdc.h"
#include "../targets/transcendent_hw.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static int passed = 0;
static void ok(const char *label) {
    passed++;
    printf("  [PASS %02d] %s\n", passed, label);
}

static int nonzero(const hdc_vec_t *v) {
    int c = 0;
    for (int i = 0; i < HDC_WORDS; i++) c += __builtin_popcountll(v->w[i]);
    return c;
}

int main(void) {
    printf("=== ViNext v9.0 — Pillar 5: SOMA + SYNESTHESIA ===\n");

    /* --- SOMA-PULSE wire roundtrip --- */
    soma_vec_t s, r;
    soma_record(&s, 12345, 2, 3650, 800, 72, 118, 42, 910, 55);
    char pulse[SOMA_PULSE_MAX];
    assert(soma_pulse_encode(&s, pulse, sizeof(pulse)) == 0);
    printf("  [info] pulse = %s\n", pulse);
    assert(strlen(pulse) == 27); /* S.TTT.EEE.HHH.PPP.FFF.BBB.D */
    assert(soma_pulse_decode(pulse, &r) == 0);
    assert(r.temp_centi == 3650 && r.heart_bpm == 72 && r.soph == 2);
    assert(r.energy_permille == 800 && r.pressure_mmhg == 118);
    assert(r.frag_permille == 42 && r.battery_permille == 910);
    ok("SOMA-PULSE encode/decode roundtrip (27-byte wire, all 7 fields)");

    /* negative temperature roundtrip (0.1C resolution) */
    soma_record(&s, 1, 0, -1230, 100, 60, 100, 0, 500, 0);
    assert(soma_pulse_encode(&s, pulse, sizeof(pulse)) == 0);
    assert(soma_pulse_decode(pulse, &r) == 0);
    assert(r.temp_centi == -1230);
    ok("negative temperature (-12.3C) roundtrips through the +500 offset");

    /* tamper: flip one digit -> checksum must reject */
    soma_record(&s, 7, 1, 3700, 900, 80, 120, 10, 950, 3);
    assert(soma_pulse_encode(&s, pulse, sizeof(pulse)) == 0);
    char tampered[SOMA_PULSE_MAX];
    memcpy(tampered, pulse, sizeof(tampered));
    tampered[13] = (tampered[13] == '9') ? '8' : '9'; /* heart digit */
    assert(soma_pulse_decode(tampered, &r) != 0);
    tampered[13] = pulse[13];
    tampered[26] = (tampered[26] == '9') ? '8' : '9'; /* checksum digit */
    assert(soma_pulse_decode(tampered, &r) != 0);
    assert(soma_pulse_decode("1.370.900.080.120.010.950.0", &r) != 0); /* bad ck */
    assert(soma_pulse_decode("9.370.900.080.120.010.950.5", &r) != 0); /* S>3 */
    assert(soma_pulse_decode("1x370.900.080.120.010.950.5", &r) != 0); /* fmt */
    ok("SOMA-PULSE mod-10 checksum + range/format checks fail closed");

    /* clamping: absurd inputs saturate, never wrap */
    soma_record(&s, 9, 3, 32767, 65535, 65535, 65535, 255, 65535, 7);
    assert(s.energy_permille == 999 && s.heart_bpm == 999 &&
           s.pressure_mmhg == 999 && s.battery_permille == 999);
    assert(s.soph == 3);
    ok("interoception inputs clamp into wire range (fail closed)");

    /* free-energy from world_sim: 0 for the reference program, graded
     * otherwise, UINT32_MAX for invalid input */
    uint64_t id = 0x1234;
    uint8_t ref[WS_CODEC_MAX];
    unsigned rlen = ws_codec_generate(id, ref);
    assert(rlen >= 3 && rlen <= WS_CODEC_MAX);
    assert(soma_free_energy_from_ws(id, ref, rlen) == 0);
    uint8_t wrong[WS_CODEC_MAX];
    memcpy(wrong, ref, sizeof(wrong));
    wrong[0] = (uint8_t)((wrong[0] + 1u) % WS_CODEC_OPS);
    assert(soma_free_energy_from_ws(id, wrong, rlen) > 0);
    assert(soma_free_energy_from_ws(id, ref, WS_CODEC_MAX + 1u) == UINT32_MAX);
    assert(soma_free_energy_from_ws(id, ref, 0) == UINT32_MAX);
    ok("soma_free_energy_from_ws: 0 at reference, graded, invalid -> UINT32_MAX");

    char js[512];
    size_t jn = soma_to_json(&s, js, sizeof(js));
    assert(jn > 20 && strstr(js, "\"pulse\":") != NULL);
    ok("soma_to_json exposes tick + pulse + channels");

    /* --- synesthesia: vision (SDF) --- */
    hdc_vec_t v1, v2, v3;
    syn_vision_hdc(4.0f, 3.0f, 5.0f, &v1);
    syn_vision_hdc(4.0f, 3.0f, 5.0f, &v2);
    assert(hdc_hamming(&v1, &v2) == 0);
    assert(nonzero(&v1) > 400); /* dense 2048-bit code */
    syn_vision_hdc(-4.0f, 3.0f, 5.0f, &v3);
    /* mirrored viewpoint: retina identical on planar geometry, so the
     * egocentric pose features must separate them (>= 1 slab = 16 bits;
     * measured ~98 with three pose slabs) */
    assert(hdc_hamming(&v1, &v3) > 60);
    ok("vision: sphere-traced SDF -> deterministic, viewpoint-sensitive HDC");

    /* --- synesthesia: audition (32-band PCM) --- */
    int16_t pcm[4096];
    for (int i = 0; i < 4096; i++) {
        pcm[i] = (int16_t)(8000.0 * sin(2.0 * 3.14159265358979 * 440.0 * i / 16000.0));
    }
    hdc_vec_t a1, a2, nz;
    syn_audio_hdc(pcm, 4096, 16000, &a1);
    syn_audio_hdc(pcm, 4096, 16000, &a2);
    assert(hdc_hamming(&a1, &a2) == 0);
    uint32_t rs = 0x12345;
    for (int i = 0; i < 4096; i++) {
        rs = rs * 1664525u + 1013904223u;
        pcm[i] = (int16_t)((int)(rs >> 16) % 20000 - 10000);
    }
    syn_audio_hdc(pcm, 4096, 16000, &nz);
    assert(hdc_hamming(&a1, &nz) > 500); /* tone vs noise far apart */
    int16_t silence[64];
    memset(silence, 0, sizeof(silence));
    hdc_vec_t sil;
    syn_audio_hdc(silence, 64, 16000, &sil);
    assert(hdc_hamming(&a1, &sil) > 500);
    ok("audio: 32 Goertzel bands separate tone/noise/silence, deterministic");

    /* --- synesthesia: touch (IMU + 24^3 TSDF) --- */
    evla_tsdf_t tsdf;
    evla_pose_t pose;
    evla_tsdf_init(&tsdf, (vec3_t){ -1.0f, -1.0f, -1.0f }, 0.1f, 0.5f);
    evla_pose_init(&pose);
    hdc_vec_t t1, t2;
    syn_touch_hdc(&tsdf, &pose, 1.4f, 0.0f, 0.0f, &t1);
    syn_touch_hdc(&tsdf, &pose, 1.4f, 0.0f, 0.0f, &t2);
    assert(hdc_hamming(&t1, &t2) == 0);
    for (int r2 = 0; r2 < 10; r2++) {
        float a = (float)(r2 - 5) * 0.05f;
        evla_tsdf_integrate_ray(&tsdf, (vec3_t){ 0.0f, a, 0.0f },
                                (vec3_t){ 1.0f, 0.0f, 0.0f }, 1.5f);
    }
    assert(tsdf.rays_integrated == 10);
    syn_touch_hdc(&tsdf, &pose, 1.4f, 0.0f, 0.0f, &t2);
    assert(hdc_hamming(&t1, &t2) > 100); /* fused surface changed the touch code */
    /* IMU update changes the tilt features */
    evla_imu_update(&pose, (vec3_t){ 1.0f, 0.0f, 0.0f },
                    (vec3_t){ 0.0f, 0.0f, 9.81f }, 0.1f);
    hdc_vec_t t3;
    syn_touch_hdc(&tsdf, &pose, 1.4f, 0.0f, 0.0f, &t3);
    assert(hdc_hamming(&t2, &t3) > 0);
    ok("touch: 24^3 TSDF fusion + IMU quaternion tilt both move the code");

    /* --- SNN LIF+STDP binding --- */
    hdc_vec_t b1, b2, b3;
    syn_bind(&v1, &a1, &b1);
    syn_bind(&v1, &a1, &b2);
    assert(hdc_hamming(&b1, &b2) == 0);
    assert(nonzero(&b1) > 400);
    syn_bind(&v1, &nz, &b3);
    assert(hdc_hamming(&b1, &b3) > 100);      /* sense B changed the bond */
    assert(hdc_hamming(&b1, &v1) > 500);      /* bond != sense A */
    assert(hdc_hamming(&b1, &a1) > 500);      /* bond != sense B */
    syn_snn_t snn;
    syn_bind_snn(&v1, &a1, NULL, &snn);
    assert(snn.steps == 24);
    assert((snn.spikes_a | snn.spikes_b) != 0);          /* neurons fired */
    assert(snn.spikes_a != snn.spikes_b);                /* both senses drove */
    float wsum = 0.0f;
    for (int i = 0; i < 32; i++) wsum += snn.w_a[i] + snn.w_b[i];
    assert(wsum > 16.0f && wsum < 64.0f);               /* weights in [0,1] */
    printf("  [info] SNN: spikes_a=%u spikes_b=%u weight_sum=%.2f\n",
           snn.spikes_a, snn.spikes_b, (double)wsum);
    ok("SNN LIF+STDP: fires, learns, binds deterministically (bond != inputs)");

    /* --- wetware AER bridge carries the bound vector losslessly --- */
    thw_aer_spike_t spikes[4096];
    size_t nsp = thw_hdc_to_aer(&b1, 12.5f, 2000, spikes, 4096);
    assert(nsp > 0 && nsp <= 4096);
    hdc_vec_t rt;
    thw_aer_to_hdc(spikes, nsp, &rt);
    assert(hdc_hamming(&b1, &rt) == 0);
    thw_wetware_report_t rep;
    char wjs[2048];
    assert(thw_wetware_sim_hdc(&b1, wjs, sizeof(wjs), &rep) == 0);
    assert(rep.safety_ok == 1);
    printf("  [info] AER: %zu spikes, roundtrip hamming=0, safety_ok=1\n", nsp);
    ok("wetware bridge: synesthesia HDC -> AER -> HDC lossless (hamming 0)");

    printf("=== PILLAR 5 SOMA+SYNESTHESIA: %d PASS ===\n", passed);
    return 0;
}
