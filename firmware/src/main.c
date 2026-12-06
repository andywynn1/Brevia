/* Brevia hardware bring-up test.
 *   1. MQ-3 on AN0: OLED A shows sensor status, raw counts, millivolts, peak.
 *   2. Two OLEDs: A (0x3C) and B (0x3D) show different text.
 *   3. Buttons: OLED B shows press counts and UP/DOWN for Start (RB12) and Reset (RB13).
 *   4. Buzzer on RB14: short beep at boot, 2 kHz while Start is held, 1 kHz while Reset is held.
 * Reset also clears the peak value on OLED A.
 */
#include <xc.h>
#include <stdint.h>
#include "i2c.h"
#include "ssd1306.h"
#include "buttons.h"
#include "buzzer.h"

#pragma config POSCMOD = NONE
#pragma config I2C1SEL = PRI        /* Use SCL1/SDA1 on RB8/RB9 */
#pragma config IOL1WAY = OFF
#pragma config OSCIOFNC = ON
#pragma config FCKSM = CSECME
#pragma config FNOSC = FRCPLL       /* 8 MHz FRC x4 PLL = 32 MHz, FCY = 16 MHz */
#pragma config WDTPS = PS32768
#pragma config FWPSA = PR128
#pragma config WINDIS = ON
#pragma config FWDTEN = OFF
#pragma config ICS = PGx1
#pragma config GWRP = OFF
#pragma config GCP = OFF
#pragma config JTAGEN = OFF

#define SENSOR_MISSING_MAX    10    /* raw below this: AO unplugged or shorted */
#define SENSOR_SATURATED_MIN  740   /* raw above this: divider max is about 775 */
#define REFRESH_MS            200

volatile uint16_t raw;   /* watch this in the MPLAB debugger */

static void adc_init(void) {
    AD1PCFG = 0xFFFE;    /* AN0 analog, every other pin digital (this also frees RB12-RB14) */
    AD1CON1 = 0x00E0;    /* SSRC = 111: conversion starts automatically after sampling */
    AD1CON2 = 0;         /* reference = AVDD/AVSS, one sample per conversion */
    AD1CON3 = 0x1F02;    /* sample time 31 TAD, TAD = 3 Tcy */
    AD1CHS  = 0;         /* input = AN0 */
    AD1CSSL = 0;         /* no scanning */
    AD1CON1bits.ADON = 1;
}

static uint16_t adc_read(void) {
    AD1CON1bits.SAMP = 1;           /* start sampling */
    while (!AD1CON1bits.DONE);      /* wait for the conversion */
    return ADC1BUF0;
}

/* Builds "label" + right-aligned number in `width` columns + "tail". */
static void num_line(char *out, const char *label, uint16_t v, uint8_t width, const char *tail) {
    uint8_t n = 0;
    uint8_t i;
    while (*label) out[n++] = *label++;
    for (i = 0; i < width; i++) out[n + i] = ' ';
    for (i = width; i > 0; i--) {
        out[n + i - 1] = '0' + (v % 10);
        v /= 10;
        if (v == 0) break;
    }
    n += width;
    while (*tail) out[n++] = *tail++;
    out[n] = 0;
}

int main(void) {
    char line[24];
    uint16_t sum, peak = 0, mv, last_refresh, prev_reset;
    uint8_t i, has_b;

    CLKDIVbits.RCDIV = 0;           /* FCY = 16 MHz */
    adc_init();                     /* first, so the button and buzzer pins are digital */
    buttons_init();
    buzzer_init();
    i2c_init();

    ssd1306_init(OLED_A);
    ssd1306_clear(OLED_A);
    ssd1306_print(OLED_A, 0, 0, "BREVIA  OLED A");

    has_b = ssd1306_present(OLED_B);
    if (has_b) {
        ssd1306_init(OLED_B);
        ssd1306_clear(OLED_B);
        ssd1306_print(OLED_B, 0, 0, "BREVIA  OLED B");
        ssd1306_print(OLED_B, 0, 5, "HOLD START: 2KHZ");
        ssd1306_print(OLED_B, 0, 6, "HOLD RESET: 1KHZ");
    } else {
        ssd1306_print(OLED_A, 0, 7, "NO OLED B AT 0X3D");
    }

    buzzer_set(2000);               /* boot beep */
    delay_ms(150);
    buzzer_set(0);

    prev_reset = button_presses(BTN_RESET);
    last_refresh = buttons_ms();

    while (1) {
        /* The buzzer follows the buttons on every pass. */
        if (button_down(BTN_START))      buzzer_set(2000);
        else if (button_down(BTN_RESET)) buzzer_set(1000);
        else                             buzzer_set(0);

        sum = 0;
        for (i = 0; i < 8; i++) sum += adc_read();
        raw = sum >> 3;             /* average of 8 reads */

        if (button_presses(BTN_RESET) != prev_reset) {
            prev_reset = button_presses(BTN_RESET);
            peak = 0;
        }
        if (raw > peak) peak = raw;

        if ((uint16_t)(buttons_ms() - last_refresh) >= REFRESH_MS) {
            last_refresh = buttons_ms();
            mv = (uint16_t)(((uint32_t)raw * 3300UL) / 1023UL);   /* voltage at the PIC pin, after the divider */

            if (raw < SENSOR_MISSING_MAX)         ssd1306_print(OLED_A, 0, 2, "NO SENSOR ");
            else if (raw > SENSOR_SATURATED_MIN)  ssd1306_print(OLED_A, 0, 2, "TOO HIGH  ");
            else                                  ssd1306_print(OLED_A, 0, 2, "SENSOR OK ");
            num_line(line, "RAW:", raw, 5, "");      ssd1306_print(OLED_A, 0, 3, line);
            num_line(line, "AN0 MV:", mv, 5, "");    ssd1306_print(OLED_A, 0, 4, line);
            num_line(line, "PEAK:", peak, 5, "");    ssd1306_print(OLED_A, 0, 5, line);

            if (has_b) {
                num_line(line, "START:", button_presses(BTN_START), 4, button_down(BTN_START) ? " DOWN" : " UP  ");
                ssd1306_print(OLED_B, 0, 2, line);
                num_line(line, "RESET:", button_presses(BTN_RESET), 4, button_down(BTN_RESET) ? " DOWN" : " UP  ");
                ssd1306_print(OLED_B, 0, 3, line);
            }
        }
    }
    return 0;
}
