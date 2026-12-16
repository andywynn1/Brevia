#include <xc.h>
#include "buttons.h"
#include "buzzer.h"

#define DEBOUNCE_MS 20

static volatile uint16_t ms_count;
static volatile uint8_t  down[2];
static volatile uint16_t presses[2];
static uint8_t stable[2] = {1, 1};   /* 1 = released, the pull-up holds the pin high */
static uint8_t counter[2];

void buttons_init(void) {
    /* Call adc_init() first so RB12 and RB13 are digital. */
    TRISBbits.TRISB12 = 1;
    TRISBbits.TRISB13 = 1;
    CNPU1bits.CN14PUE = 1;   /* internal pull-up on RB12 (CN14) */
    CNPU1bits.CN13PUE = 1;   /* internal pull-up on RB13 (CN13) */

    T2CON = 0;               /* prescale 1:1, FCY = 16 MHz */
    TMR2 = 0;
    PR2 = 15999;             /* 16000 cycles = 1 ms */
    IPC1bits.T2IP = 4;
    IFS0bits.T2IF = 0;
    IEC0bits.T2IE = 1;
    T2CONbits.TON = 1;
}

/* Called from the 1 ms interrupt, so the buzzer answers a press right away even while the main loop is busy with I2C. */
static void update_buzzer(void) {
    if (down[BTN_START])      buzzer_set(2000);
    else if (down[BTN_RESET]) buzzer_set(1000);
    else                      buzzer_set(0);
}

void __attribute__((interrupt, no_auto_psv)) _T2Interrupt(void) {
    uint8_t level[2];
    uint8_t i;

    IFS0bits.T2IF = 0;
    ms_count++;

    level[0] = PORTBbits.RB12;
    level[1] = PORTBbits.RB13;
    for (i = 0; i < 2; i++) {
        if (level[i] == stable[i]) {
            counter[i] = 0;
        } else if (++counter[i] >= DEBOUNCE_MS) {
            stable[i] = level[i];
            counter[i] = 0;
            down[i] = !level[i];
            if (down[i]) presses[i]++;
            update_buzzer();
        }
    }
}

uint8_t button_down(uint8_t id)       { return down[id]; }
uint16_t button_presses(uint8_t id)   { return presses[id]; }
uint16_t buttons_ms(void)             { return ms_count; }

static void (*delay_hook)(void);
void delay_set_hook(void (*fn)(void)) { delay_hook = fn; }

void delay_ms(uint16_t ms) {
    uint16_t start = ms_count;
    while ((uint16_t)(ms_count - start) < ms) {
        if (delay_hook) delay_hook();     /* timing still comes from ms_count, so delays stay the same length */
    }
}