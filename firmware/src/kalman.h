#ifndef KALMAN_H
#define KALMAN_H
#include <stdint.h>
#include "brevia_config.h"

#if BREVIA_KALMAN
#include "sampler.h"
/* Two-state Kalman filter (level, rise rate) on the raw 100 Hz MQ-3 samples, in fixed point.
 * Gains are Q15 and are the steady-state Kalman gains for the model below, worked out offline from
 * Q and R (see kalman.c). The filter predicts where the slow sensor will settle, so the result can be
 * estimated about 6 s after the blow starts instead of waiting up to 20 s for the real peak. */

void     kf_reset(uint16_t counts);       /* start at this level, rate 0 */
void     kf_isr_sample(sample_t *e);      /* Timer3 ISR only: filter update, fills e->lvl, e->pred, e->lat_us */
void     kf_service(void);                /* call often from the main loop: hands queued samples to the hook (logging) */
uint16_t kf_level(void);                  /* filtered level, counts */
int16_t  kf_rate_x10(void);               /* rise rate, counts per second x 10 */
uint16_t kf_predict_peak(void);           /* level + rate x TAU: where a first-order sensor will settle, counts */

/* Latency: Timer4 time at ISR entry to the end of the filter update for that sample (ADC conversion + filter + prediction).
 * Compute: the filter update and prediction alone. Stats are kept on chip, ready to send over UART later. */
typedef struct {
    uint32_t n;            /* samples processed */
    uint16_t lat_p50_us, lat_p99_us, lat_max_us;
    uint16_t cpu_avg_us10, cpu_max_us10;  /* filter update time, tenths of a microsecond */
    uint16_t dropped;      /* samples lost to a full ring */
} kf_stats_t;
void kf_stats(kf_stats_t *out);

/* Called by kf_service() for each queued sample, oldest first. Return 1 when the sample was used,
 * 0 to leave it queued and stop for now (UART buffer full). Runs in the main loop, not the ISR. */
typedef uint8_t (*kf_hook_t)(const sample_t *s);
void kf_set_hook(kf_hook_t fn);
void kf_stats_clear(void);

/* One-time speed comparison of the Q15 update against the same filter in float.
 * Results in tenths of a microsecond per update. Takes about 10 ms; call before sampling matters. */
void kf_bench(uint16_t *q15_us10, uint16_t *float_us10);
#endif

#endif
