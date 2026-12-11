/* uart_log: transmit-only UART1 for CSV logging to a laptop through the CP2102. */
#include <xc.h>
#include "uart_log.h"

void uart_log_init(void) {
    __builtin_write_OSCCONL(OSCCON & 0xBF);   /* unlock peripheral pin select */
    RPOR3bits.RP6R = 3;                       /* RP6 = U1TX (function 3) */
    RPINR18bits.U1RXR = 7;                    /* U1RX from RP7, unused but assigned */
    __builtin_write_OSCCONL(OSCCON | 0x40);   /* lock again */

    U1MODE = 0;
    U1MODEbits.BRGH = 1;                      /* 4 clocks per bit */
    U1BRG = 34;                               /* 16 MHz / (4 x 35) = 114286 baud, 0.8 % off 115200 */
    U1STA = 0;
    U1MODEbits.UARTEN = 1;
    U1STAbits.UTXEN = 1;
}

void uart_log_str(const char *s) {
    while (*s) {
        while (U1STAbits.UTXBF);              /* wait for room in the 4-byte FIFO */
        U1TXREG = (uint8_t)*s++;
    }
}
