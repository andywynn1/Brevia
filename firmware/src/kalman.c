/* kalman.c: Q15 two-state Kalman filter, early peak prediction, latency histogram. Built only with BREVIA_KALMAN. */
#include <xc.h>
#include "kalman.h"
#if BREVIA_KALMAN
#include "sampler.h"

/* Model, per 10 ms sample: level += rate x dt, rate is a random walk (constant-velocity model).
 * R = (1.5 counts)^2: the raw-sample noise seen in the Dec 9 water tests (rise 1 to 4 counts).
 * Q from a rate change of about 0.02 counts/s per sample (sigma_a = 2e-4 counts/sample^2).
 * Iterating the Riccati equation to steady state gives K = [0.0162, 0.000132 per sample]
 * = [0.0162, 0.0132 per second]. In Q15: */
#define K_LEVEL   531      /* 0.0162 x 32768 */
#define K_RATE    433      /* 0.0132 x 32768, rate kept in counts per second */
#define DT_Q15    328      /* 0.01 s x 32768 */
#define TAU_MS    1500     /* Dec 10: vodka peaked at 3.7-5.2 s and 3500 overshot (26 vs 17); was 3500 */

/* State in counts x 256 (Q8) so small rates keep their precision. */
static int32_t x_q8, v_q8;

static void step(uint16_t z) {
    int32_t xp = x_q8 + ((v_q8 * DT_Q15) >> 15);
    int32_t r  = ((int32_t)z << 8) - xp;
    x_q8 = xp + ((r * K_LEVEL) >> 15);
    v_q8 = v_q8 + ((r * K_RATE) >> 15);
}

void kf_reset(uint16_t counts) { x_q8 = (int32_t)counts << 8; v_q8 = 0; }
uint16_t kf_level(void) { return x_q8 < 0 ? 0 : (uint16_t)(x_q8 >> 8); }
int16_t kf_rate_x10(void) { return (int16_t)((v_q8 * 10) >> 8); }

uint16_t kf_predict_peak(void) {
    int32_t p = x_q8 + (v_q8 > 0 ? (v_q8 * TAU_MS) / 1000 : 0);   /* a falling rate predicts no further rise */
    p >>= 8;
    return p > 1023 ? 1023 : (p < 0 ? 0 : (uint16_t)p);
}

/* ---- latency and compute-time statistics ---- */
#define LAT_BIN   64       /* Timer4 ticks per bin = 256 us */
#define LAT_BINS  128      /* covers 32 ms, the last bin collects everything longer */
static uint16_t lat_hist[LAT_BINS];
static uint32_t n_samples, cpu_sum;
static uint16_t lat_max, cpu_max;
static kf_hook_t hook;

void kf_set_hook(kf_hook_t fn) { hook = fn; }

void kf_service(void) {
    sample_t s;
    while (sampler_pop(&s)) {
        uint16_t t1 = sampler_now(), t2, lat, cpu, b;
        step(s.raw);
        t2 = sampler_now();
        lat = (uint16_t)(t2 - s.t_isr);          /* wraps safely: 16-bit subtraction */
        cpu = (uint16_t)(t2 - t1);
        b = lat / LAT_BIN;
        if (b >= LAT_BINS) b = LAT_BINS - 1;
        if (lat_hist[b] < 0xFFFF) lat_hist[b]++;
        if (lat > lat_max) lat_max = lat;
        if (cpu > cpu_max) cpu_max = cpu;
        cpu_sum += cpu;
        n_samples++;
        if (hook) hook(&s, (uint16_t)(lat > 16383 ? 65535 : lat * 4));
    }
}

static uint16_t pct(uint32_t total, uint8_t p) {
    uint32_t want = (total * p + 99) / 100, acc = 0;
    uint8_t b;
    for (b = 0; b < LAT_BINS; b++) {
        acc += lat_hist[b];
        if (acc >= want) return (uint16_t)((b + 1) * LAT_BIN * 4);   /* bin upper edge, us */
    }
    return (uint16_t)(LAT_BINS * LAT_BIN * 4);
}

void kf_stats(kf_stats_t *o) {
    uint32_t total = 0;
    uint8_t b;
    for (b = 0; b < LAT_BINS; b++) total += lat_hist[b];
    o->n = n_samples;
    o->lat_p50_us = total ? pct(total, 50) : 0;
    o->lat_p99_us = total ? pct(total, 99) : 0;
    o->lat_max_us = (uint16_t)(lat_max > 16383 ? 65535 : lat_max * 4);
    o->cpu_avg_us10 = n_samples ? (uint16_t)(cpu_sum * 40 / n_samples) : 0;   /* ticks x 4 us x 10 */
    o->cpu_max_us10 = (uint16_t)(cpu_max * 40);
    o->dropped = sampler_dropped();
}

void kf_stats_clear(void) {
    uint8_t b;
    for (b = 0; b < LAT_BINS; b++) lat_hist[b] = 0;
    n_samples = 0; cpu_sum = 0; lat_max = 0; cpu_max = 0;
}

/* ---- float version, for the one-time speed comparison only ---- */
static float fx, fv;
static void step_float(uint16_t z) {
    float xp = fx + fv * 0.01f;
    float r = (float)z - xp;
    fx = xp + 0.0162f * r;
    fv = fv + 0.0132f * r;
}

#define BENCH_N 256
void kf_bench(uint16_t *q15_us10, uint16_t *float_us10) {
    uint16_t i, t0;
    int32_t sx = x_q8, sv = v_q8;
    volatile uint16_t z = 300;
    t0 = sampler_now();
    for (i = 0; i < BENCH_N; i++) step((uint16_t)(z + (i & 7)));
    *q15_us10 = (uint16_t)((uint32_t)(uint16_t)(sampler_now() - t0) * 40 / BENCH_N);
    fx = 300.0f; fv = 0.0f;
    t0 = sampler_now();
    for (i = 0; i < BENCH_N; i++) step_float((uint16_t)(z + (i & 7)));
    *float_us10 = (uint16_t)((uint32_t)(uint16_t)(sampler_now() - t0) * 40 / BENCH_N);
    x_q8 = sx; v_q8 = sv;
}
#endif
