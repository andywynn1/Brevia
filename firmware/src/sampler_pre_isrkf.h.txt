#ifndef SAMPLER_H
#define SAMPLER_H
#include <stdint.h>
#include "brevia_config.h"

/* MQ-3 on AN0 (RA0, pin 2) through the divider. Timer3 interrupt samples the ADC 100 times a second.
 * Call sampler_init() first in main, before buttons_init() and buzzer_init(): it sets AD1PCFG so only AN0 is analog. */
void sampler_init(void);
uint16_t sampler_raw(void);        /* latest raw count, 0 to 1023 */
uint16_t sampler_filtered(void);   /* average of the last 8 samples (stand-in until the assembly filter is in) */
uint16_t sampler_mv(uint16_t raw); /* millivolts at the PIC pin, assuming a 3.3 V reference */

#if BREVIA_KALMAN
/* Lock-free ring buffer, one producer (the Timer3 ISR) and one consumer (the main loop).
 * Each entry is the raw ADC count, the 8-sample average and the Timer4 time at ISR entry (4 us ticks, wraps every 262 ms). */
typedef struct { uint16_t raw; uint16_t flt; uint16_t t_isr; } sample_t;   /* flt: 8-sample average after this sample */
#define SAMPLER_RING 64            /* power of two: 640 ms of samples at 100 Hz */
uint8_t  sampler_pop(sample_t *out);   /* 1 if a sample was taken, 0 if the ring is empty */
uint16_t sampler_dropped(void);        /* samples lost because the ring was full */
uint16_t sampler_now(void);            /* current Timer4 count, 4 us per tick */
#endif

#endif
