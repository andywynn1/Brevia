#ifndef SIGNAL_H
#define SIGNAL_H
#include <stdint.h>

/* Baseline and score. The baseline is a slow running average of clean air, updated while idle and frozen during a blow. */
void signal_init(uint16_t first);          /* start the baseline at the first reading */
void signal_idle_update(uint16_t flt);     /* call about every 50 ms while idle. Time constant is about 1.6 s. */
uint16_t signal_baseline(void);
uint16_t signal_above(uint16_t v, uint16_t base);                       /* v minus base, never below 0 */
uint16_t signal_score(uint16_t peak, uint16_t base, uint16_t ref);      /* 0 to 100, 100 = ref counts above base */

#endif
