#include <xc.h>
#include "buzzer.h"

static uint16_t current_hz;

void buzzer_init(void) {
    TRISBbits.TRISB14 = 0;
    LATBbits.LATB14 = 0;
    T1CON = 0;               /* prescale 1:1, FCY = 16 MHz */
    IPC0bits.T1IP = 4;
    IFS0bits.T1IF = 0;
    IEC0bits.T1IE = 1;
}

void buzzer_set(uint16_t hz) {
    if (hz == current_hz) return;
    current_hz = hz;
    T1CONbits.TON = 0;
    LATBbits.LATB14 = 0;
    if (hz) {
        /* The ISR toggles the pin, so it must fire at 2x the tone frequency: FCY / (2 x hz) = 8 MHz / hz.
         * (Dec 9 fix: this used to be 16 MHz / hz, which played every tone at half the requested pitch.) */
        PR1 = (uint16_t)(8000000UL / hz) - 1;
        TMR1 = 0;
        T1CONbits.TON = 1;
    }
}

void __attribute__((interrupt, no_auto_psv)) _T1Interrupt(void) {
    IFS0bits.T1IF = 0;
    LATBbits.LATB14 ^= 1;
}
