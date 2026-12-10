/* Brevia display UI demo. The sensor is simulated, so the layout can be judged before the ADC code exists.
 * Screens: warm-up countdown, ready, measuring (live bar, sweeping trace, peak), result (score, band, baseline).
 * Status strip at the bottom is always on. Hold Start and Reset together to show the demo fault banner.
 * Buttons: Start begins a test and confirms a result. Reset cancels during measuring and returns to ready.
 * The previous button and buzzer test is saved as main_tft_buttons3.c.txt.
 * Replace sim_raw() and the filter line with the real ADC and filters later. Layout, score and bands stay. */
#include <xc.h>
#include <stdio.h>
#include <stdint.h>
#include "tft.h"
#include "buttons.h"
#include "buzzer.h"

#pragma config POSCMOD = NONE
#pragma config I2C1SEL = PRI
#pragma config IOL1WAY = OFF
#pragma config OSCIOFNC = ON
#pragma config FCKSM = CSECME
#pragma config FNOSC = FRCPLL
#pragma config WDTPS = PS32768
#pragma config FWPSA = PR128
#pragma config WINDIS = ON
#pragma config FWDTEN = OFF
#pragma config ICS = PGx1
#pragma config GWRP = OFF
#pragma config GCP = OFF
#pragma config JTAGEN = OFF

/* Tunable values. */
#define WARMUP_SECONDS   5      /* sensor warm-up countdown */
#define REF_PEAK_COUNTS  400    /* PLACEHOLDER: peak above baseline of the reference beer swab = score 100. Set from the swab trials. */
#define BAND_YELLOW      30     /* PLACEHOLDER: score at or above this is yellow */
#define BAND_RED         70     /* PLACEHOLDER: score at or above this is red */
#define SIM_BASE         120    /* simulated clean-air count */
#define BLOW_MS          4000   /* simulated measuring time */
#define TICK_MS          50

/* Layout, portrait 240x320. */
#define BANNER_H   28
#define STRIP_Y    308
#define BAR_Y      76
#define BAR_INNER  236
#define TR_Y       140
#define TR_H       120
#define GRAY       0x8410

enum { S_WARMUP, S_READY, S_BLOW, S_RESULT };

static uint8_t  state;
static uint8_t  fault;
static uint16_t base, flt, raw, peak;
static uint16_t blow_t, warm_t, run;
static uint16_t trace_x, bar_w, last_shown;
static const char *banner_text;
static const uint16_t sim_peaks[3] = { SIM_BASE + 80, SIM_BASE + 250, SIM_BASE + 520 };   /* green, yellow, red demo runs */

static void draw_banner(const char *text, uint16_t fg, uint16_t bg) {
    char line[24];
    sprintf(line, "%-19.19s", text);
    tft_rect(0, 0, TFT_WIDTH, BANNER_H, bg);
    tft_text(8, 6, line, 2, fg, bg);
}

static void show_banner(void) {
    if (fault) draw_banner("FAULT: NO SENSOR", TFT_WHITE, TFT_RED);
    else       draw_banner(banner_text, TFT_WHITE, TFT_BLUE);
}

static uint16_t above(uint16_t v) { return v > base ? (uint16_t)(v - base) : 0; }

static uint16_t score_of(uint16_t pk) {
    uint32_t s = (uint32_t)above(pk) * 100UL / REF_PEAK_COUNTS;
    return s > 100 ? 100 : (uint16_t)s;
}

static void draw_strip(void) {
    char tmp[44], line[44];
    sprintf(tmp, "RAW %u FLT %u BASE %u", raw, flt, base);
    sprintf(line, "%-40.40s", tmp);
    tft_text(0, STRIP_Y, line, 1, TFT_GREEN, TFT_BLACK);
}

/* Simulated sensor: flat clean air, or a breath bump during measuring. */
static uint16_t sim_raw(void) {
    uint16_t pk = sim_peaks[run % 3];
    uint32_t d;
    if (state != S_BLOW) return SIM_BASE + (warm_t & 3);
    if (blow_t < 1500) d = (uint32_t)(pk - SIM_BASE) * blow_t / 1500UL;
    else               d = (uint32_t)(pk - SIM_BASE) * (BLOW_MS - blow_t) / 2500UL;
    return SIM_BASE + (uint16_t)d;
}

static void enter_state(uint8_t s) {
    char line[24];
    state = s;
    tft_rect(0, BANNER_H, TFT_WIDTH, STRIP_Y - BANNER_H, TFT_BLACK);   /* clear content area only */
    switch (s) {
    case S_WARMUP:
        banner_text = "WARM UP";
        tft_text(36, 70, "SENSOR HEATING", 2, TFT_YELLOW, TFT_BLACK);
        tft_text(78, 220, "SECONDS", 2, TFT_WHITE, TFT_BLACK);
        warm_t = 0;
        last_shown = 0xFFFF;
        break;
    case S_READY:
        banner_text = "READY";
        tft_text(21, 130, "PRESS START", 3, TFT_GREEN, TFT_BLACK);
        tft_text(12, 180, "THEN BLOW STEADILY", 2, TFT_WHITE, TFT_BLACK);
        break;
    case S_BLOW:
        banner_text = "MEASURING";
        tft_rect(0, BAR_Y, TFT_WIDTH, 24, TFT_WHITE);                  /* bar outline */
        tft_rect(2, BAR_Y + 2, BAR_INNER, 20, TFT_BLACK);
        tft_rect(0, TR_Y + TR_H, TFT_WIDTH, 1, GRAY);                  /* trace baseline */
        tft_text(12, 270, "RESET CANCELS THE TEST", 1, TFT_WHITE, TFT_BLACK);
        base = flt;                                                     /* re-learn baseline from the last clean-air reading */
        peak = flt;
        blow_t = 0;
        trace_x = 0;
        bar_w = 0;
        last_shown = 0xFFFF;
        break;
    case S_RESULT: {
        uint16_t sc = score_of(peak);
        uint16_t col = sc >= BAND_RED ? TFT_RED : (sc >= BAND_YELLOW ? TFT_YELLOW : TFT_GREEN);
        const char *name = sc >= BAND_RED ? "HIGH" : (sc >= BAND_YELLOW ? "MEDIUM" : "LOW");
        banner_text = "RESULT";
        sprintf(line, "%3u", sc);
        tft_text(30, 50, line, 10, TFT_WHITE, TFT_BLACK);
        tft_text(36, 140, "RELATIVE LEVEL", 2, TFT_WHITE, TFT_BLACK);
        tft_rect(0, 170, TFT_WIDTH, 50, col);
        sprintf(line, "%s", name);
        tft_text((uint16_t)((TFT_WIDTH - 24u * (sc >= BAND_RED ? 4 : (sc >= BAND_YELLOW ? 6 : 3))) / 2), 183, line, 4, TFT_BLACK, col);
        sprintf(line, "BASELINE %u", base);
        tft_text(12, 240, line, 2, TFT_CYAN, TFT_BLACK);
        tft_text(24, 275, "PRESS ANY BUTTON", 2, TFT_WHITE, TFT_BLACK);
        buzzer_set(1500); delay_ms(150); buzzer_set(0);
        break; }
    }
    show_banner();
}

int main(void) {
    uint16_t last = 0, tick = 0, ps = 0, pr = 0;
    uint8_t start_edge, reset_edge, f;
    char line[24];

    CLKDIVbits.RCDIV = 0;       /* FCY = 16 MHz */
    AD1PCFG = 0xFFFF;           /* every pin digital */
    buttons_init();
    buzzer_init();
    buzzer_set(2000); delay_ms(150); buzzer_set(0);

    tft_init();
    tft_fill(TFT_BLACK);
    flt = SIM_BASE;
    base = SIM_BASE;
    enter_state(S_WARMUP);

    while (1) {
        uint16_t t = buttons_ms();
        if ((uint16_t)(t - last) < TICK_MS) continue;
        last += TICK_MS;
        tick++;

        start_edge = (button_presses(BTN_START) != ps);
        reset_edge = (button_presses(BTN_RESET) != pr);
        ps = button_presses(BTN_START);
        pr = button_presses(BTN_RESET);

        f = button_down(BTN_START) && button_down(BTN_RESET);          /* demo fault trigger */
        if (f != fault) { fault = f; show_banner(); }
        if (fault) start_edge = reset_edge = 0;

        raw = sim_raw();
        flt = (uint16_t)(flt + ((int16_t)raw - (int16_t)flt) / 4);     /* stand-in for the moving average and Kalman filter */
        if ((tick % 5) == 0) draw_strip();

        switch (state) {
        case S_WARMUP: {
            uint16_t left;
            warm_t += TICK_MS;
            left = (warm_t >= WARMUP_SECONDS * 1000u) ? 0 : (uint16_t)(WARMUP_SECONDS - warm_t / 1000u);
            if (left != last_shown) {
                last_shown = left;
                sprintf(line, "%2u", left);
                tft_text(60, 120, line, 10, TFT_WHITE, TFT_BLACK);
            }
            if (warm_t >= WARMUP_SECONDS * 1000u) enter_state(S_READY);
            break; }
        case S_READY:
            if (start_edge) enter_state(S_BLOW);
            break;
        case S_BLOW: {
            uint16_t a = above(flt), sc, h, w;
            blow_t += TICK_MS;
            if (flt > peak) peak = flt;
            sc = score_of(peak);
            if (sc != last_shown) {
                last_shown = sc;
                sprintf(line, "PEAK %-3u", sc);
                tft_text(48, 40, line, 3, TFT_WHITE, TFT_BLACK);
            }
            w = (uint16_t)(((uint32_t)a * BAR_INNER) / REF_PEAK_COUNTS);
            if (w > BAR_INNER) w = BAR_INNER;
            if (w > bar_w)      tft_rect(2 + bar_w, BAR_Y + 2, w - bar_w, 20, TFT_GREEN);
            else if (w < bar_w) tft_rect(2 + w, BAR_Y + 2, bar_w - w, 20, TFT_BLACK);
            bar_w = w;
            h = (uint16_t)(((uint32_t)a * (TR_H - 2)) / REF_PEAK_COUNTS);
            if (h > TR_H - 2) h = TR_H - 2;
            tft_rect(trace_x, TR_Y, 3, TR_H, TFT_BLACK);               /* wipe a gap ahead of the sweep */
            tft_rect(trace_x, TR_Y + TR_H - 2 - h, 1, 2, TFT_CYAN);
            if (++trace_x >= TFT_WIDTH) trace_x = 0;
            if (reset_edge) enter_state(S_READY);
            else if (blow_t >= BLOW_MS) { run++; enter_state(S_RESULT); }
            break; }
        case S_RESULT:
            if (start_edge || reset_edge) enter_state(S_READY);
            break;
        }
    }
    return 0;
}
