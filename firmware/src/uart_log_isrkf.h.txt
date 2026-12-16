#ifndef UART_LOG_H
#define UART_LOG_H
#include <stdint.h>

/* UART1 at 115200 baud, 8N1, transmit only. U1TX on RP6 (RB6, pin 15) -> CP2102 RXD.
 * Also wire CP2102 GND to PIC GND. RX (RB7, pin 16) is not used.
 * Dec 11: non-blocking. uart_log_str() copies the line into a 1 KB RAM ring and returns at once;
 * the U1TX interrupt (priority 1, below the Timer3 sampler at 5 and the 1 ms tick at 4) sends it.
 * A line that does not fit is dropped whole and counted, so logging never stalls the main loop
 * and never delays a sample. Old blocking version: uart_log_pre_irq.c.txt.
 * Call after sampler_init(), since sampler_init() sets AD1PCFG. */
void     uart_log_init(void);
uint8_t  uart_log_str(const char *s);   /* 1 if queued, 0 if dropped (buffer full) */
uint16_t uart_log_dropped(void);        /* lines dropped since boot */
uint16_t uart_log_room(void);           /* free bytes in the buffer right now */

#endif
