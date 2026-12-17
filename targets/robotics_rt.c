#define _POSIX_C_SOURCE 200809L
#include "targets.h"
#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <string.h>
#include <time.h>

void rt_spsc_init(rt_spsc_t *q) {
    memset(q, 0, sizeof(*q));
    atomic_init(&q->head, 0);
    atomic_init(&q->tail, 0);
}

int rt_spsc_push(rt_spsc_t *q, const rt_frame_t *f) {
    uint32_t h = atomic_load_explicit(&q->head, memory_order_relaxed);
    uint32_t next = (h + 1u) & (RT_RING_CAP - 1u);
    if (next == atomic_load_explicit(&q->tail, memory_order_acquire)) return 0; /* full */
    q->slots[h] = *f;
    atomic_store_explicit(&q->head, next, memory_order_release);
    return 1;
}

int rt_spsc_pop(rt_spsc_t *q, rt_frame_t *f) {
    uint32_t t = atomic_load_explicit(&q->tail, memory_order_relaxed);
    if (t == atomic_load_explicit(&q->head, memory_order_acquire)) return 0; /* empty */
    *f = q->slots[t];
    atomic_store_explicit(&q->tail, (t + 1u) & (RT_RING_CAP - 1u), memory_order_release);
    return 1;
}

typedef struct {
    rt_spsc_t *q;
    int        frames;
    double     final_err;
} rt_ctx_t;

static void *planner_thread(void *arg) {
    rt_ctx_t *c = (rt_ctx_t *)arg;
    for (int i = 0; i < c->frames; i++) {
        rt_frame_t f = { (uint64_t)i, 10.0, 0.0 };
        while (!rt_spsc_push(c->q, &f)) { /* wait for slot */ }
    }
    return NULL;
}

static void *reflex_thread(void *arg) {
    rt_ctx_t *c = (rt_ctx_t *)arg;
    double pos = 0.0, vel = 0.0, prev_err = 0.0;
    const double dt = 0.0001; /* 10 kHz control step */
    const double kp = 120.0, kd = 22.0;
    for (int i = 0; i < c->frames; i++) {
        rt_frame_t f;
        while (!rt_spsc_pop(c->q, &f)) { /* spin */ }
        if (f.seq != (uint64_t)i) { c->final_err = 1e9; return NULL; }
        double err = f.setpoint - pos;
        double u = kp * err + kd * (err - prev_err) / dt;
        vel += u * dt;
        pos += vel * dt;
        prev_err = err;
    }
    c->final_err = fabs(10.0 - pos);
    return NULL;
}

int rt_run_benchmark(int frames, double *elapsed_ms_out, double *final_err_out) {
    rt_spsc_t q;
    rt_spsc_init(&q);
    rt_ctx_t ctx = { &q, frames, 1e9 };
    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    pthread_t tp, tr;
    if (pthread_create(&tp, NULL, planner_thread, &ctx) != 0) return -1;
    if (pthread_create(&tr, NULL, reflex_thread, &ctx) != 0) return -1;
    pthread_join(tp, NULL);
    pthread_join(tr, NULL);
    clock_gettime(CLOCK_MONOTONIC, &t1);
    double ms = (double)(t1.tv_sec - t0.tv_sec) * 1000.0 + (double)(t1.tv_nsec - t0.tv_nsec) / 1e6;
    if (elapsed_ms_out) *elapsed_ms_out = ms;
    if (final_err_out) *final_err_out = ctx.final_err;
    return ctx.final_err < 1.0 ? 0 : -1;
}
