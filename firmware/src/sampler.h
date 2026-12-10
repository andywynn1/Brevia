#ifndef SAMPLER_H
#define SAMPLER_H
#include <stdint.h>

/* MQ-3 on AN0 (RA0, pin 2) through the 10k/10k divider. Timer3 interrupt samples the ADC 100 times a second.
 * Call sampler_init() first in main, before buttons_init() and buzzer_init(): it sets AD1PCFG so only AN0 is analog. */
void sampler_init(void);
uint16_t sampler_raw(void);        /* latest raw count, 0 to 1023 */
uint16_t sampler_filtered(void);   /* average of the last 8 samples (stand-in until the assembly filter is in) */
uint16_t sampler_mv(uint16_t raw); /* millivolts at the PIC pin, assuming a 3.3 V reference */

#endif
