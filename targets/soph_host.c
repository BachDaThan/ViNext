#include "../core/soph_snapshot.h"
#include "../ai_train/hdc_memory.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>

static int parse(const char *arg, long lo, long hi, long *out) {
    char *end;
    errno = 0;
    long value = strtol(arg, &end, 10);
    if (errno || end == arg || *end || value < lo || value > hi) return 0;
    *out = value;
    return 1;
}

int main(int argc, char **argv) {
    long energy, integrity;
    int16_t sensors[SOPH_CHANNELS];
    if (argc != 4 + SOPH_CHANNELS || !parse(argv[2], 0, SOPH_Q, &energy) ||
        !parse(argv[3], 0, SOPH_Q, &integrity)) return 2;
    for (unsigned i = 0; i < SOPH_CHANNELS; ++i) {
        long value;
        if (!parse(argv[i + 4], -SOPH_Q, SOPH_Q, &value)) return 2;
        sensors[i] = (int16_t)value;
    }
    uint8_t packet[256];
    soph_active_t state;
    soph_active_init(&state);
    FILE *in = fopen(argv[1], "rb");
    if (in) {
        size_t n = fread(packet, 1, sizeof packet, in);
        int bad = ferror(in) || n == sizeof packet;
        if (fclose(in) || bad || soph_rehydrate(&state, packet, n)) return 3;
    } else if (errno != ENOENT) return 3;
    soph_action_t action;
    if (soph_active_step(&state, sensors, (uint16_t)energy, (uint16_t)integrity, 64, &action)) return 3;
    size_t n = soph_dehydrate(&state, packet, sizeof packet);
    if (!n || hdcmem_snapshot_save(argv[1], packet, n)) return 3;
    printf("{\"ticks\":%u,\"energy\":%ld,\"integrity\":%ld,\"free_energy\":%u,"
           "\"compute\":%u,\"adapt\":%u,\"explore\":%u}\n",
           state.ticks, energy, integrity, action.free_energy, action.compute, action.adapt, action.explore);
    return ferror(stdout) ? 3 : 0;
}
