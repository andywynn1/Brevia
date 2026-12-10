#include "signal.h"

static uint16_t base_q4;     /* baseline in counts x 16, for fractional steps */

void signal_init(uint16_t first) { base_q4 = (uint16_t)(first << 4); }

void signal_idle_update(uint16_t flt) {
    int16_t target = (int16_t)(flt << 4);
    base_q4 = (uint16_t)((int16_t)base_q4 + ((target - (int16_t)base_q4) >> 5));
}

uint16_t signal_baseline(void) { return (uint16_t)(base_q4 >> 4); }

uint16_t signal_above(uint16_t v, uint16_t base) { return v > base ? (uint16_t)(v - base) : 0; }

uint16_t signal_score(uint16_t peak, uint16_t base, uint16_t ref) {
    uint32_t s = (uint32_t)signal_above(peak, base) * 100UL / ref;
    return s > 100 ? 100 : (uint16_t)s;
}
