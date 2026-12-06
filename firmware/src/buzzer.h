#ifndef BUZZER_H
#define BUZZER_H
#include <stdint.h>

void buzzer_init(void);          /* RB14 output, Timer1 */
void buzzer_set(uint16_t hz);    /* tone in Hz, 0 = off. Passive buzzer only. */

#endif
