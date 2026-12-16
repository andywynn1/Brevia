/* kalman.c: Q15 two-state Kalman filter, early peak prediction, latency histogram. Built only with BREVIA_KALMAN.
 * Dec 11: the update runs in the Timer3 ISR (kf_isr_sample). Before that it ran in the main loop, where the
 * bit-banged TFT held samples for 15-65 ms. Old version: kalman_pre_isrkf.c.txt. */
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

/* State in counts x 256 (Q8) so small rates keep their precision.
 * Dec 11: updated inside the Timer3 ISR. Main-loop readers take a copy with the Timer3 interrupt held off. */
static int32_t x_q8, v_q8;

#define T3_HOLD()    uint8_t ie_ = IEC0bits.T3IE; IEC0bits.T3IE = 0
#define T3_RELEASE() IEC0bits.T3IE = ie_

static void step(uint16_t z) {
    int32_t xp = x_q8 + ((v_q8 * DT_Q15) >> 15);
    int32_t r  = ((int32_t)z << 8) - xp;
    x_q8 = xp + ((r * K_LEVEL) >> 15);
    v_q8 = v_q8 + ((r * K_RATE) >> 15);
}

static uint16_t level_of(int32_t x) { return x < 0 ? 0 : (uint16_t)(x >> 8); }
static uint16_t pred_of(int32_t x, int32_t v) {
#if TAU_MS == 1500
    int32_t p = x + (v > 0 ? v + (v >> 1) : 0);          /* x 1.5 by shift: no 32-bit divide in the ISR */
#else
    int32_t p = x + (v > 0 ? (v * TAU_MS) / 1000 : 0);   /* a falling rate predicts no further rise */
#endif
    p >>= 8;
    return p > 1023 ? 1023 : (p < 0 ? 0 : (uint16_t)p);
}

void kf_reset(uint16_t counts) { T3_HOLD(); x_q8 = (int32_t)counts << 8; v_q8 = 0; T3_RELEASE(); }
uint16_t kf_level(void) { int32_t x; T3_HOLD(); x = x_q8; T3_RELEASE(); return level_of(x); }
int16_t kf_rate_x10(void) { int32_t v; T3_HOLD(); v = v_q8; T3_RELEASE(); return (int16_t)((v * 10) >> 8); }
uint16_t kf_predict_peak(void) { int32_t x, v; T3_HOLD(); x = x_q8; v = v_q8; T3_RELEASE(); return pred_of(x, v); }

/* ---- latency and compute-time statistics (written in the ISR) ---- */
#define LAT_BIN   2        /* Timer4 ticks per bin = 8 us */
#define LAT_BINS  128      /* covers 1 ms, the last bin collects everything longer */
static uint16_t lat_hist[LAT_BINS];
static uint32_t n_samples, cpu_sum;
static uint16_t lat_max, cpu_max;
static kf_hook_t hook;

void kf_set_hook(kf_hook_t fn) { hook = fn; }

/* Timer3 ISR only. e->t_isr is the Timer4 time at ISR entry. */
void kf_isr_sample(sample_t *e) {
    uint16_t t1 = sampler_now(), t2, lat, cpu, b;
    step(e->raw);
    e->lvl = level_of(x_q8);
    e->pred = pred_of(x_q8, v_q8);
    t2 = sampler_now();
    lat = (uint16_t)(t2 - e->t_isr);             /* wraps safely: 16-bit subtraction */
    cpu = (uint16_t)(t2 - t1);
    b = lat / LAT_BIN;
    if (b >= LAT_BINS) b = LAT_BINS - 1;
    if (lat_hist[b] < 0xFFFF) lat_hist[b]++;
    if (lat > lat_max) lat_max = lat;
    if (cpu > cpu_max) cpu_max = cpu;
    cpu_sum += cpu;
    n_samples++;
    e->lat_us = (uint16_t)(lat > 16383 ? 65535 : lat * 4);
}

void kf_service(void) {
    sample_t s;
    while (sampler_peek(&s)) {
        if (hook && !hook(&s)) break;            /* hook busy (UART full): try again on the next call */
        sampler_skip();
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
    uint32_t total = 0, n, cs;
    uint16_t lm, cm;
    uint8_t b;
    {
        T3_HOLD();
        n = n_samples; cs = cpu_sum; lm = lat_max; cm = cpu_max;
        T3_RELEASE();
    }
    for (b = 0; b < LAT_BINS; b++) total += lat_hist[b];    /* 16-bit reads are atomic */
    o->n = n;
    o->lat_p50_us = total ? pct(total, 50) : 0;
    o->lat_p99_us = total ? pct(total, 99) : 0;
    o->lat_max_us = (uint16_t)(lm > 16383 ? 65535 : lm * 4);
    if (o->lat_p50_us > o->lat_max_us) o->lat_p50_us = o->lat_max_us;   /* percentiles are bin edges: never report above max */
    if (o->lat_p99_us > o->lat_max_us) o->lat_p99_us = o->lat_max_us;
    o->cpu_avg_us10 = n ? (uint16_t)(cs * 40 / n) : 0;      /* ticks x 4 us x 10 */
    o->cpu_max_us10 = (uint16_t)(cm * 40);
    o->dropped = sampler_dropped();
}

void kf_stats_clear(void) {
    uint8_t b;
    T3_HOLD();
    for (b = 0; b < LAT_BINS; b++) lat_hist[b] = 0;
    n_samples = 0; cpu_sum = 0; lat_max = 0; cpu_max = 0;
    T3_RELEASE();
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
    int32_t sx, sv;
    volatile uint16_t z = 300;
    T3_HOLD();                                   /* the ISR uses the same state: hold it off for these ~12 ms */
    sx = x_q8; sv = v_q8;
    t0 = sampler_now();
    for (i = 0; i < BENCH_N; i++) step((uint16_t)(z + (i & 7)));
    *q15_us10 = (uint16_t)((uint32_t)(uint16_t)(sampler_now() - t0) * 40 / BENCH_N);
    fx = 300.0f; fv = 0.0f;
    t0 = sampler_now();
    for (i = 0; i < BENCH_N; i++) step_float((uint16_t)(z + (i & 7)));
    *float_us10 = (uint16_t)((uint32_t)(uint16_t)(sampler_now() - t0) * 40 / BENCH_N);
    x_q8 = sx; v_q8 = sv;
    T3_RELEASE();
}
#endif
