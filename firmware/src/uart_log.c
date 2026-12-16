/* uart_log: transmit-only UART1 for CSV logging to a laptop through the CP2102.
 * Interrupt driven: the main loop fills a ring buffer, the U1TX interrupt empties it into the 4-byte FIFO. */
#include <xc.h>
#include "uart_log.h"

#define TXQ 1024u                             /* power of two; about 90 ms of line time at 115200 */
static char txq[TXQ];
static volatile uint16_t tx_head;             /* written only by the main loop */
static volatile uint16_t tx_tail;             /* written by the ISR, or by the main loop while the ISR is off */
static uint16_t tx_drop;

void uart_log_init(void) {
    __builtin_write_OSCCONL(OSCCON & 0xBF);   /* unlock peripheral pin select */
    RPOR3bits.RP6R = 3;                       /* RP6 = U1TX (function 3) */
    RPINR18bits.U1RXR = 7;                    /* U1RX from RP7, unused but assigned */
    __builtin_write_OSCCONL(OSCCON | 0x40);   /* lock again */

    U1MODE = 0;
    U1MODEbits.BRGH = 1;                      /* 4 clocks per bit */
    U1BRG = 34;                               /* 16 MHz / (4 x 35) = 114286 baud, 0.8 % off 115200 */
    U1STA = 0;                                /* UTXISEL = 00: interrupt each time a byte moves to the shift register */
    IEC0bits.U1TXIE = 0;
    IPC3bits.U1TXIP = 1;                      /* lowest priority: the sampler ISR always wins */
    U1MODEbits.UARTEN = 1;
    U1STAbits.UTXEN = 1;
    IFS0bits.U1TXIF = 0;
}

/* Move bytes from the ring into the hardware FIFO until one is full or the other is empty. */
static void fill_fifo(void) {
    uint16_t t = tx_tail;
    while (t != tx_head && !U1STAbits.UTXBF) {
        U1TXREG = (uint8_t)txq[t];
        t = (uint16_t)((t + 1) & (TXQ - 1));
    }
    tx_tail = t;
}

void __attribute__((interrupt, no_auto_psv)) _U1TXInterrupt(void) {
    IFS0bits.U1TXIF = 0;
    fill_fifo();
    if (tx_tail == tx_head) IEC0bits.U1TXIE = 0;   /* nothing left: the next uart_log_str() restarts it */
}

uint8_t uart_log_str(const char *s) {
    uint16_t n = 0, h, room;
    while (s[n]) n++;
    room = (uint16_t)((tx_tail - tx_head - 1) & (TXQ - 1));
    if (n > room) { tx_drop++; return 0; }    /* never wait: drop the whole line */
    h = tx_head;
    while (*s) { txq[h] = *s++; h = (uint16_t)((h + 1) & (TXQ - 1)); }
    IEC0bits.U1TXIE = 0;                      /* ISR off while the main loop touches tx_tail */
    tx_head = h;
    fill_fifo();                              /* kick: bytes into the FIFO now, so the interrupt flag fires as they go out */
    if (tx_tail != tx_head) IEC0bits.U1TXIE = 1;
    return 1;
}

uint16_t uart_log_dropped(void) { return tx_drop; }
uint16_t uart_log_room(void) { return (uint16_t)((tx_tail - tx_head - 1) & (TXQ - 1)); }
