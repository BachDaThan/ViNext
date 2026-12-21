#include "soma_interoception.h"
#include "world_sim.h"
#include <stdio.h>
#include <string.h>

static uint16_t clamp_u16(uint32_t x, uint16_t hi) {
    return (uint16_t)(x > hi ? hi : x);
}

void soma_record(soma_vec_t *v, uint32_t tick, uint8_t soph, int16_t temp_centi,
                 uint16_t energy_permille, uint16_t heart_bpm,
                 uint16_t pressure_mmhg, uint8_t frag_permille,
                 uint16_t battery_permille, uint32_t free_energy) {
    if (!v) return;
    v->tick = tick;
    v->soph = (uint8_t)(soph > 3u ? 3u : soph);
    v->temp_centi = temp_centi;
    v->energy_permille = clamp_u16(energy_permille, 999);
    v->heart_bpm = clamp_u16(heart_bpm, 999);
    v->pressure_mmhg = clamp_u16(pressure_mmhg, 999);
    v->frag_permille = frag_permille;
    v->battery_permille = clamp_u16(battery_permille, 999);
    v->free_energy = free_energy;
}

static uint16_t temp_to_ttt(int16_t temp_centi) {
    /* wire resolution is 0.1C: TTT = round(temp_centi/10) + 500 */
    int32_t deci = ((int32_t)temp_centi + (temp_centi >= 0 ? 5 : -5)) / 10;
    int32_t ttt = deci + SOMA_TEMP_OFFSET_C;
    if (ttt < 0) ttt = 0;
    if (ttt > 999) ttt = 999;
    return (uint16_t)ttt;
}

static int16_t ttt_to_temp(uint16_t ttt) {
    return (int16_t)(((int32_t)ttt - SOMA_TEMP_OFFSET_C) * 10);
}

int soma_derive(const soma_vec_t *v, soma_pulse_fields_t *f) {
    if (!v || !f) return -1;
    if (v->soph > 3u) return -1;
    f->s = v->soph;
    f->ttt = temp_to_ttt(v->temp_centi);
    f->eee = v->energy_permille > 999 ? 999 : v->energy_permille;
    f->hhh = v->heart_bpm > 999 ? 999 : v->heart_bpm;
    f->ppp = v->pressure_mmhg > 999 ? 999 : v->pressure_mmhg;
    f->fff = v->frag_permille;
    f->bbb = v->battery_permille > 999 ? 999 : v->battery_permille;

    /* mod-10 checksum over every decimal digit of all seven fields */
    unsigned digits[7] = { f->s, f->ttt, f->eee, f->hhh, f->ppp, f->fff, f->bbb };
    unsigned sum = 0;
    for (int i = 0; i < 7; i++) {
        unsigned d = digits[i];
        do { sum += d % 10u; d /= 10u; } while (d);
    }
    f->checksum = (uint8_t)(sum % 10u);
    return 0;
}

int soma_pulse_encode(const soma_vec_t *v, char *out, size_t cap) {
    soma_pulse_fields_t f;
    if (!v || !out || cap < SOMA_PULSE_MAX) return -1;
    if (soma_derive(v, &f) != 0) return -1;
    int n = snprintf(out, cap, "%u.%03u.%03u.%03u.%03u.%03u.%03u.%u",
                     (unsigned)f.s, (unsigned)f.ttt, (unsigned)f.eee,
                     (unsigned)f.hhh, (unsigned)f.ppp, (unsigned)f.fff,
                     (unsigned)f.bbb, (unsigned)f.checksum);
    if (n < 0 || (size_t)n >= SOMA_PULSE_MAX) return -1;
    return 0;
}

static int parse_u3(const char *p, unsigned *out) {
    for (int i = 0; i < 3; i++) {
        if (p[i] < '0' || p[i] > '9') return -1;
    }
    *out = (unsigned)(p[0] - '0') * 100u + (unsigned)(p[1] - '0') * 10u +
           (unsigned)(p[2] - '0');
    return 0;
}

int soma_pulse_decode(const char *wire, soma_vec_t *v) {
    if (!wire || !v) return -1;
    /* exact layout: 1 + 1 + 3*5 + 1 separators, 7 fields of digits + 1 ck */
    unsigned vals[7];
    const char *p = wire;
    if (p[0] < '0' || p[0] > '9' || p[1] != '.') return -1;
    vals[0] = (unsigned)(p[0] - '0');
    p += 2;
    for (int i = 1; i < 7; i++) {
        if (parse_u3(p, &vals[i]) != 0) return -1;
        p += 3;
        if (i < 6) {
            if (*p != '.') return -1;
            p++;
        } else if (*p != '.') {
            return -1;
        }
    }
    p++; /* skip last '.' */
    if (p[0] < '0' || p[0] > '9' || p[1] != '\0') return -1;
    unsigned ck = (unsigned)(p[0] - '0');
    if (vals[0] > 3u) return -1;

    unsigned sum = 0;
    for (int i = 0; i < 7; i++) {
        unsigned d = vals[i];
        do { sum += d % 10u; d /= 10u; } while (d);
    }
    if (ck != sum % 10u) return -1; /* tamper / corruption: fail closed */

    memset(v, 0, sizeof(*v));
    v->soph = (uint8_t)vals[0];
    v->temp_centi = ttt_to_temp((uint16_t)vals[1]);
    v->energy_permille = (uint16_t)vals[2];
    v->heart_bpm = (uint16_t)vals[3];
    v->pressure_mmhg = (uint16_t)vals[4];
    v->frag_permille = (uint8_t)vals[5];
    v->battery_permille = (uint16_t)vals[6];
    return 0;
}

uint32_t soma_free_energy_from_ws(uint64_t id, const uint8_t *ops, unsigned n) {
    if (!ops || n == 0 || n > WS_CODEC_MAX) return UINT32_MAX;
    uint8_t ref[WS_CODEC_MAX];
    unsigned len = ws_codec_generate(id, ref);
    if (len == 0) return UINT32_MAX;
    for (unsigned i = 0; i < n; i++) {
        if (ops[i] >= WS_CODEC_OPS) return UINT32_MAX;
    }
    /* Graded prediction error over the input domain: sum of Hamming
     * distances between observed and reference codec outputs. 0 == the
     * observed program behaves exactly like the world_sim reference. */
    uint32_t fe = 0;
    for (unsigned x = 0; x < 16; x++) {
        for (unsigned y = 0; y < 4; y++) {
            uint16_t a = ws_dynamic_eval(WS_DYN_CODEC, ops, n, (uint8_t)x, (uint8_t)y);
            uint16_t b = ws_dynamic_eval(WS_DYN_CODEC, ref, len, (uint8_t)x, (uint8_t)y);
            fe += (uint32_t)__builtin_popcount((unsigned)(a ^ b));
        }
    }
    return fe;
}

size_t soma_to_json(const soma_vec_t *v, char *out, size_t cap) {
    if (!v || !out || cap == 0) return 0;
    char pulse[SOMA_PULSE_MAX];
    if (soma_pulse_encode(v, pulse, sizeof(pulse)) != 0) {
        snprintf(out, cap, "{\"error\":\"bad-state\"}");
        return strlen(out);
    }
    int n = snprintf(out, cap,
                     "{\"tick\":%u,\"pulse\":\"%s\",\"temp_c\":%.2f,"
                     "\"energy_permille\":%u,\"heart_bpm\":%u,\"pressure_mmhg\":%u,"
                     "\"frag_permille\":%u,\"battery_permille\":%u,"
                     "\"free_energy\":%u,\"soph\":%u}",
                     (unsigned)v->tick, pulse,
                     (double)v->temp_centi / 100.0,
                     (unsigned)v->energy_permille, (unsigned)v->heart_bpm,
                     (unsigned)v->pressure_mmhg, (unsigned)v->frag_permille,
                     (unsigned)v->battery_permille, (unsigned)v->free_energy,
                     (unsigned)v->soph);
    if (n < 0) return 0;
    return (size_t)n >= cap ? cap - 1 : (size_t)n;
}
