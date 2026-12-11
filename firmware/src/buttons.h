#ifndef BUTTONS_H
#define BUTTONS_H
#include <stdint.h>

#define BTN_START 0   /* RB12 */
#define BTN_RESET 1   /* RB13 */

void buttons_init(void);               /* sets up pins, internal pull-ups, and the 1 ms Timer2 tick */
uint8_t button_down(uint8_t id);       /* 1 while the button is held (debounced) */
uint16_t button_presses(uint8_t id);   /* number of debounced presses since boot */
uint16_t buttons_ms(void);             /* free-running millisecond counter, wraps at 65536 */
void delay_ms(uint16_t ms);
void delay_set_hook(void (*fn)(void));  /* run repeatedly while delay_ms() waits (main.c drains the sample ring here) */

#endif
