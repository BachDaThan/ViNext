#ifndef VINEXT_SOMA_INTEROCEPTION_H
#define VINEXT_SOMA_INTEROCEPTION_H

#include <stddef.h>
#include <stdint.h>

/*
 * ViNext v9.0 OMNI-SYNTHESIS — Pillar 5a: SOMA interoception.
 *
 * A 10 kHz bodily-state vector (thermal / energetic / allocentric channels)
 * plus the SOMA-PULSE wire format:
 *
 *     S.TTT.EEE.HHH.PPP.FFF.BBB.D
 *
 *   S   SOPH dominant drive digit      0..3   (energy/integrity/surprise/curiosity)
 *   TTT temperature, degC * 10 + 500  0..999  (-50.0C .. +44.9C, 0.1C steps)
 *   EEE energy reserve permille       0..999
 *   HHH heart rate bpm                0..999
 *   PPP systolic pressure mmHg        0..999
 *   FFF memory fragmentation permille 0..999  (from core/mem_defrag.c)
 *   BBB battery permille              0..999
 *   D   mod-10 checksum digit = (sum of ALL digits above) % 10
 *
 * Every field is decimal and 1-3 digits so a pulse decodes with a few
 * integer ops — the same cost class as the NUM-3 codec (Pillar 2).
 * Free-energy error arrives from core/world_sim.c via
 * soma_free_energy_from_ws() and is reported alongside the pulse.
 */

#define SOMA_HZ              10000u   /* interoception sampling rate */
#define SOMA_PULSE_MAX       32       /* "S.TTT.EEE.HHH.PPP.FFF.BBB.D" = 28 */
#define SOMA_TEMP_OFFSET_C   500      /* TTT = temp_c + 500, temp in centi-C */

typedef struct {
    uint32_t tick;             /* 10 kHz tick counter */
    uint8_t  soph;             /* dominant SOPH drive 0..3 */
    int16_t  temp_centi;       /* body temperature, degC * 100 */
    uint16_t energy_permille;  /* energy reserve 0..999 */
    uint16_t heart_bpm;        /* heart rate 0..999 */
    uint16_t pressure_mmhg;    /* systolic pressure 0..999 */
    uint8_t  frag_permille;    /* allocator fragmentation 0..999 (x10 of pct) */
    uint16_t battery_permille; /* battery 0..999 */
    uint32_t free_energy;      /* world_sim free-energy error (popcount sum) */
} soma_vec_t;

/* Snapshot one interoception sample; inputs are clamped into wire range
 * (fail-closed: out-of-range values saturate, never wrap). */
void soma_record(soma_vec_t *v, uint32_t tick, uint8_t soph, int16_t temp_centi,
                 uint16_t energy_permille, uint16_t heart_bpm,
                 uint16_t pressure_mmhg, uint8_t frag_permille,
                 uint16_t battery_permille, uint32_t free_energy);

/* Derive the normalized pulse field tuple (post-clamp, ready to encode). */
typedef struct {
    uint8_t  s;
    uint16_t ttt, eee, hhh, ppp, fff, bbb;
    uint8_t  checksum;         /* mod-10 digit */
} soma_pulse_fields_t;

int soma_derive(const soma_vec_t *v, soma_pulse_fields_t *f);

/* Encode to "S.TTT.EEE.HHH.PPP.FFF.BBB.D". Returns 0, or -1 on bad input. */
int soma_pulse_encode(const soma_vec_t *v, char *out, size_t cap);

/* Decode + verify the mod-10 checksum. Returns 0 on success, -1 on any
 * malformed field, out-of-range digit, or checksum mismatch (fail closed). */
int soma_pulse_decode(const char *wire, soma_vec_t *v);

/* Graded free-energy error of `ops` against the world_sim reference program
 * generated from `id` (core/world_sim.c): 0 means zero prediction error.
 * Returns UINT32_MAX on invalid input (fail closed). */
uint32_t soma_free_energy_from_ws(uint64_t id, const uint8_t *ops, unsigned n);

/* One-line JSON summary. Returns bytes written (excluding NUL). */
size_t soma_to_json(const soma_vec_t *v, char *out, size_t cap);

#endif
