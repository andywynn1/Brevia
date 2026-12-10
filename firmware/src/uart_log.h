#ifndef UART_LOG_H
#define UART_LOG_H
#include <stdint.h>

/* UART1 at 115200 baud, 8N1, transmit only. U1TX on RP6 (RB6, pin 15) -> CP2102 RXD.
 * Also wire CP2102 GND to PIC GND. RX (RB7, pin 16) is not used.
 * Call after sampler_init(), since sampler_init() sets AD1PCFG. */
void uart_log_init(void);
void uart_log_str(const char *s);   /* blocking, about 87 us per character */

#endif
