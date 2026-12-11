/* Brevia firmware, live sensor version. MQ-3 on AN0 sampled at 100 Hz by the Timer3 interrupt (sampler.c).
 * Screens: warm-up countdown, ready, measuring (live bar, sweeping trace, peak), result (score, band, baseline).
 * Status strip at the bottom is always on: uptime, raw count, millivolts, filtered count, baseline.
 * The baseline is measured once at the end of warm-up. Reset on the ready screen measures it again.
 * Buttons: Start begins a test and confirms a result. Reset cancels during measuring and returns to ready.
 * Dec 9: UART CSV logging (uart_log.c), Rs/R0 ratio and estimated BAC (breath.c), and a recovery lockout
 * (CLEARING screen) that holds the next test until the reading is back near the old baseline.
 * The version before these changes is saved as main_pre_bac.c.txt.
 * The simulated-sensor version is saved as main_ui_sim.c.txt.
 * sampler.c, signal.c, uart_log.c and breath.c must be in the MPLAB project. */
#include <xc.h>
#include <stdio.h>
#include <stdint.h>
#include "tft.h"
#include "buttons.h"
#include "buzzer.h"
#include "sampler.h"
#include "signal.h"
#include "uart_log.h"
#include "breath.h"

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
#define WARMUP_SECONDS   30     /* shortest warm-up, keep clean air */
#define CAL_MS           5000   /* stability window; its average becomes the baseline */
#define STABLE_COUNTS    6      /* warm-up ends when the reading moves no more than this within one window */
#define REF_PEAK_COUNTS  200    /* rise that scores 100, from the Dec 8 vodka towel tests (straight 75, diluted 48, water 5) */
#define BAND_YELLOW      30     /* PLACEHOLDER: score at or above this is yellow */
#define BAND_RED         70     /* PLACEHOLDER: score at or above this is red */
#define MIN_RISE         5      /* Dec 9: water squeezes rose 1 to 4, so 5 or more counts as alcohol */
#define BLOW_MAX_MS      20000  /* measuring ends after this long even if the reading never falls back */
#define BLOW_MIN_MS      14000   /* never end on fall-back before this */
#define TICK_MS          50
#define CLEAR_COUNTS     8      /* FILL IN: next test allowed once FLT is within this many counts of the old baseline */
#define CLEAR_HOLD_MS    3000   /* ... and has stayed there this long */
#define SAT_COUNTS       1000   /* a peak at or above this hit the ADC ceiling: result is a minimum */
#define BAC_YELLOW       20     /* estimated BAC x 1000 (0.020 %) at or above this is yellow, once calibrated */
#define DRUNK_BAC        80     /* 0.08 %, the US driving limit: at or above shows DRUNK */
#define BAC_RED          80     /* 0.080 % at or above this is red, once calibrated */
#define LOG_EVERY_TICKS  2      /* one D line every 100 ms */

/* Layout, portrait 240x320. */
#define BANNER_H   28
#define STRIP_Y    296          /* two status lines at 296 and 308 */
#define PAD        6            /* keep everything this far from the edges: the panel clips the right side */
#define BAR_Y      76
#define BAR_INNER  (TFT_WIDTH - 2 * PAD - 4)
#define TR_Y       140
#define TR_H       120
#define TR_W       (TFT_WIDTH - 2 * PAD)
#define GRAY       0x8410
#define ORANGE     0xFD20
#define DKGREEN    0x03E0
#define TRACE_FULL 40           /* counts above baseline that reach the top of the trace */
#define BLOW_SECS  5
#define DKBLUE     0x0010
#define TAG_A      "WORLD'S LEAST"      /* tagline, 3 lines of up to 19 characters */
#define TAG_B      "PRECISE"
#define TAG_C      "BREATHALYZER"
#define TAG_ONE    "WORLD'S LEAST PRECISE BREATHALYZER"   /* one line, up to 38 characters */
#define WEAK_DIP   3            /* a real blow cools the sensor; less dip than this and no rise = TOO WEAK */
#define MAGENTA    0xF81F
#define FAKE_ODDS  3            /* a confident result fakes the opposite first, 1 time in this many (0 = never) */
#define FAKE_DRUNK 120          /* BAC x1000 at or above this counts as clearly drunk */
static const char *const quips[] = {                 /* rotate on LOADING UP, up to 38 characters */
    "CONSULTING THE BARTENDER",
    "WARMING UP THE SNIFFER",
    "CALIBRATING THE VIBES",
    "COUNTING YOUR SHOTS",
};
#define N_QUIPS (sizeof(quips) / sizeof(quips[0]))

enum { S_WARMUP, S_READY, S_BLOW, S_RESULT, S_CLEAR, S_WEAK };

/* ===== RESULT CATEGORIES: edit this table to change names, cut-offs, colors, flashing and jingles =====
 * min_bac is estimated BAC x 1000 (80 = 0.08 %). Rows must go from lowest to highest.
 * label: big result bar (up to 12 characters). tag: recent-3 bars on READY (up to 8 characters).
 * flash_ms: 0 = solid, else the bar toggles this often. flashes: how many toggles, 255 = until the button.
 * A tune is {Hz, ms} pairs ending in {0, 0}; Hz 1 is a rest. */
static const uint16_t tune_sober[] = { 2093,100, 2637,100, 3136,100, 4186,220, 0,0 };          /* rising happy */
static const uint16_t tune_tipsy[] = { 2637,120, 1,60, 2637,120, 3136,250, 0,0 };
static const uint16_t tune_drunk[] = { 3136,180, 2637,180, 2093,180, 1568,400, 0,0 };          /* falling */
static const uint16_t tune_uber[]  = { 2093,250, 1976,250, 1865,250, 1760,600, 0,0 };          /* sad trombone */
static const uint16_t tune_weak[]  = { 1568,150, 1,80, 1568,300, 0,0 };
typedef struct {
    uint16_t min_bac; const char *label; const char *tag;
    uint16_t color, text; const uint16_t *tune; uint16_t flash_ms; uint8_t flashes;
} cat_t;
static const cat_t cats[] = {
    {   0, "SOBER",        "SOBER", TFT_GREEN,  TFT_BLACK, tune_sober, 0,   0   },
    {  40, "TIPSY",        "TIPSY", TFT_YELLOW, TFT_BLACK, tune_tipsy, 0,   0   },
    {  80, "DRUNK",        "DRUNK", TFT_RED,    TFT_BLACK, tune_drunk, 350, 8   },   /* a few slow flashes */
    { 150, "CALL YO UBER", "UBER",  0x9000,     TFT_WHITE, tune_uber,  120, 255 },   /* dark red, fast, until pressed */
};
#define N_CATS (sizeof(cats) / sizeof(cats[0]))
/* ============================================================================================ */

static uint8_t  state;
static uint16_t base, flt, raw, peak;
static uint16_t blow_t, warm_t;
static uint32_t cal_sum;
static uint16_t cal_n, cal_min, cal_max;
static uint16_t trace_x, bar_w, last_shown;
static uint16_t trial, clear_t;
static uint16_t res_ratio, res_mgl, res_bac;   /* last result, x1000 */
static uint16_t res_rise;
static uint8_t  res_cat, flash_n;
static uint8_t  hist_cat[3];
static uint16_t dip_min, pk_x;
static uint8_t  on = 1, beeps;      /* flash state of the result bar */
static uint16_t flash_t;
static char res_txt[8];
static uint16_t hist[3] = {0xFFFF, 0xFFFF, 0xFFFF};   /* last 3 BAC x1000, newest first; 0xFFFF = none yet */
static uint16_t last_x;
static char logbuf[64];

static uint16_t banner_bg = TFT_BLUE;

/* Text centred between the padded edges. Each character is 6 x scale pixels wide. */
static void text_c(uint16_t y, const char *str, uint8_t scale, uint16_t fg, uint16_t bg) {
    uint16_t n = 0, w, x;
    while (str[n]) n++;
    w = (uint16_t)(n * 6u * scale);
    x = (w + 2 * PAD < TFT_WIDTH) ? (uint16_t)((TFT_WIDTH - w) / 2) : PAD;
    tft_text(x, y, str, scale, fg, bg);
}

static void draw_banner(const char *text, uint16_t bg) {
    banner_bg = bg;
    tft_rect(0, 0, TFT_WIDTH, BANNER_H, bg);
    text_c(6, text, 2, TFT_WHITE, bg);
}

/* Big SOBER / DRUNK bar. on = 0 draws it dark (used for the flash). */
static void draw_verdict(uint8_t on) {
    const cat_t *c = &cats[res_cat];
    uint16_t bg = on ? c->color : TFT_BLACK;
    uint16_t fg = on ? c->text : (c->color == 0x9000 ? TFT_RED : c->color);
    uint8_t n = 0;
    while (c->label[n]) n++;
    tft_rect(PAD, 170, TFT_WIDTH - 2 * PAD, 56, bg);
    text_c(n <= 9 ? 184 : 188, c->label, n <= 9 ? 4 : 3, fg, bg);
}

static void play(const uint16_t *t) {
    for (; t[0]; t += 2) { buzzer_set(t[0] > 1 ? t[0] : 0); delay_ms(t[1]); }
    buzzer_set(0);
}

static uint8_t cat_of(uint16_t bac) {
    uint8_t k = 0;
    while (k + 1 < N_CATS && bac >= cats[k + 1].min_bac) k++;
    return k;
}

static void bac_text(char *dst, uint16_t bac) {
    if (bac >= 200) sprintf(dst, "0.20+");                             /* beyond the strongest calibration point */
    else sprintf(dst, "%u.%02u", bac / 1000, (bac % 1000 + 5) / 10);
}

static void draw_strip(uint16_t uptime_s) {
    char tmp[44], line[44];
    if (state == S_RESULT)       /* result details live in the bottom bar */
        sprintf(tmp, "RISE %u  RATIO %u.%03u  BASE %u", res_rise, res_ratio / 1000, res_ratio % 1000, base);
    else
        sprintf(tmp, "UP %uS  BASE %u", uptime_s, base);
    sprintf(line, "%-38.38s", tmp);                                    /* 38 x 6 px fits inside the padding */
    tft_text(PAD, STRIP_Y, line, 1, TFT_CYAN, TFT_BLACK);
    sprintf(tmp, "RAW %u  %uMV  FLT %u", raw, sampler_mv(raw), flt);
    sprintf(line, "%-38.38s", tmp);
    tft_text(PAD, STRIP_Y + 12, line, 1, GRAY, TFT_BLACK);
}

static void enter_state(uint8_t s) {
    char line[24];
    state = s;
    tft_rect(0, BANNER_H, TFT_WIDTH, STRIP_Y - BANNER_H, TFT_BLACK);   /* clear content area only */
    switch (s) {
    case S_WARMUP:
        draw_banner("LOADING UP", TFT_BLUE);
        text_c(72, "BREVIA", 6, TFT_WHITE, TFT_BLACK);              /* 36 x 48 px per letter */
        text_c(134, TAG_A, 2, ORANGE, TFT_BLACK);
        text_c(154, TAG_B, 2, ORANGE, TFT_BLACK);
        text_c(174, TAG_C, 2, ORANGE, TFT_BLACK);
        warm_t = 0;
        cal_sum = 0;
        cal_n = 0;
        cal_min = 0xFFFF;
        cal_max = 0;
        text_c(270, "PRESS BUTTON TO SKIP", 1, GRAY, TFT_BLACK);
        last_shown = 0xFFFF;
        break;
    case S_READY:
        draw_banner("READY", DKGREEN);
        text_c(38, "BREVIA", 4, TFT_WHITE, TFT_BLACK);
        text_c(74, TAG_ONE, 1, ORANGE, TFT_BLACK);
        text_c(108, "PRESS START", 3, TFT_GREEN, TFT_BLACK);
        text_c(146, "BLOW 5 SECONDS", 2, TFT_WHITE, TFT_BLACK);
        text_c(166, "AT THE BEEP", 2, TFT_WHITE, TFT_BLACK);
        if (hist[0] != 0xFFFF) {                                       /* last 3 results: colored bar + BAC, newest on top */
            uint8_t k;
            tft_text(PAD + 4, 200, "LAST 3", 1, GRAY, TFT_BLACK);
            for (k = 0; k < 3 && hist[k] != 0xFFFF; k++) {
                uint16_t y = (uint16_t)(214 + 26 * k);
                const cat_t *c = &cats[hist_cat[k]];
                tft_rect(PAD + 4, y, 110, 20, c->color);
                tft_text(PAD + 10, y + 3, c->tag, 2, c->text, c->color);
                bac_text(line, hist[k]);
                tft_text(PAD + 126, y + 3, line, 2, c->color, TFT_BLACK);
            }
        }
        buzzer_set(2700); delay_ms(250); buzzer_set(0); delay_ms(120);
        buzzer_set(2700); delay_ms(250); buzzer_set(0);                /* ready: double beep */
        break;
    case S_BLOW:
        draw_banner("GET READY", ORANGE);
        text_c(70, "DON'T BLOW YET", 2, TFT_YELLOW, TFT_BLACK);
        {
            uint32_t sum = 0;
            uint8_t sec, i;
            for (sec = 3; sec > 0; sec--) {                            /* 3 2 1: average clean air into the baseline */
                sprintf(line, "%u", sec);
                text_c(120, line, 12, TFT_WHITE, TFT_BLACK);
                for (i = 0; i < 10; i++) {
                    if (i == 0) buzzer_set(2700);                       /* tick on each count */
                    delay_ms(100);
                    if (i == 0) buzzer_set(0);
                    sum += sampler_filtered();
                }
            }
            signal_init((uint16_t)(sum / 30));
            base = signal_baseline();
        }
        tft_rect(0, BANNER_H, TFT_WIDTH, STRIP_Y - BANNER_H, TFT_BLACK);
        draw_banner("BLOW NOW", TFT_RED);
        tft_rect(PAD, BAR_Y, TFT_WIDTH - 2 * PAD, 24, TFT_WHITE);      /* bar outline */
        tft_rect(PAD + 2, BAR_Y + 2, BAR_INNER, 20, TFT_BLACK);
        tft_rect(PAD, TR_Y + TR_H, TR_W, 1, GRAY);                     /* trace baseline */
        tft_rect(PAD, TR_Y, (uint16_t)((uint32_t)TR_W * (BLOW_SECS * 1000u) / BLOW_MAX_MS), TR_H, DKBLUE);   /* blow window shaded */
        text_c(TR_Y + TR_H + 6, "BLOW      READ", 1, GRAY, TFT_BLACK);
        last_x = 0;
        pk_x = 0xFFFF;
        peak = sampler_filtered();
        dip_min = base;
        blow_t = 0;
        trial++;
        sprintf(logbuf, "B,%u,%u\r\n", trial, base);
        uart_log_str(logbuf);
        trace_x = 0;
        buzzer_set(2700); delay_ms(400); buzzer_set(0);              /* go: long beep */
        bar_w = 0;
        last_shown = 0xFFFF;
        break;
    case S_RESULT: {
        uint16_t sc = signal_score(peak, base, REF_PEAK_COUNTS);
        uint16_t rise = signal_above(peak, base);
        uint8_t  cal = breath_calibrated();
        uint8_t  lvl;                                                  /* 0 low, 1 medium, 2 high */
        uint16_t col;
        const char *name;
        res_ratio = breath_ratio_x1000(peak, base);
        res_mgl = (rise >= MIN_RISE) ? breath_mgl_x1000(res_ratio) : 0;
        res_bac = breath_bac_x1000(res_mgl);
        res_cat = cal ? cat_of(res_bac) : (sc >= BAND_RED ? 2 : 0);
        lvl = res_cat;
        col = cats[res_cat].color;
        if (cal && FAKE_ODDS && ((buttons_ms() ^ raw ^ trial) % FAKE_ODDS) == 0 &&
            ((res_bac == 0 && rise < MIN_RISE) || res_bac >= FAKE_DRUNK)) {   /* clearly sober or clearly drunk */
            uint8_t real = res_cat;
            res_cat = (real == 0) ? (uint8_t)(N_CATS - 1) : 0;         /* the opposite extreme */
            draw_banner("RESULT", res_cat ? TFT_RED : DKGREEN);
            text_c(58, res_cat ? "0.24" : "0.00", 9, TFT_WHITE, TFT_BLACK);
            draw_verdict(1);
            play(cats[res_cat].tune);
            delay_ms(700);
            tft_rect(PAD, 170, TFT_WIDTH - 2 * PAD, 56, MAGENTA);
            text_c(184, "JK LOL", 4, TFT_WHITE, MAGENTA);
            buzzer_set(1500); delay_ms(120); buzzer_set(2500); delay_ms(120); buzzer_set(0);
            delay_ms(900);
            tft_rect(0, BANNER_H, TFT_WIDTH, STRIP_Y - BANNER_H, TFT_BLACK);
            res_cat = real;
        }
        res_rise = rise;
        (void)name;
        (void)lvl; (void)col;
        draw_banner(peak >= SAT_COUNTS ? "RESULT: MAXED OUT" : "RESULT", res_cat ? TFT_RED : DKGREEN);
        if (cal) {
            bac_text(res_txt, res_bac);
            text_c(58, res_txt, 9, TFT_WHITE, TFT_BLACK);
            text_c(135, "EST BAC %  DEMO ONLY", 1, GRAY, TFT_BLACK);
        } else {
            sprintf(line, "%u", sc);
            text_c(58, line, 9, TFT_WHITE, TFT_BLACK);
            text_c(135, "RELATIVE LEVEL", 1, GRAY, TFT_BLACK);
        }
        draw_verdict(1);
        text_c(250, "PRESS BUTTON", 2, TFT_WHITE, TFT_BLACK);
        flash_n = cats[res_cat].flash_ms ? cats[res_cat].flashes : 0;
        on = 1; beeps = 0;
        hist[2] = hist[1]; hist[1] = hist[0]; hist[0] = cal ? res_bac : sc;
        hist_cat[2] = hist_cat[1]; hist_cat[1] = hist_cat[0]; hist_cat[0] = res_cat;
        flash_t = 0;
        sprintf(logbuf, "R,%u,%u,%u,%u,%u,%u,%u\r\n", trial, base, peak, rise, res_ratio, res_mgl, res_bac);
        uart_log_str(logbuf);
        play(cats[res_cat].tune);                                      /* each category has its own jingle */
        break; }
    case S_WEAK:
        draw_banner("TOO WEAK", ORANGE);
        text_c(90, "BLOW AGAIN", 3, ORANGE, TFT_BLACK);
        text_c(140, "LONGER AND CLOSER", 2, TFT_WHITE, TFT_BLACK);
        text_c(160, "TO THE TUBE", 2, TFT_WHITE, TFT_BLACK);
        text_c(250, "PRESS BUTTON", 2, TFT_WHITE, TFT_BLACK);
        play(tune_weak);
        break;
    case S_CLEAR:
        draw_banner("CLEARING", ORANGE);
        text_c(90, "AIRING OUT", 3, ORANGE, TFT_BLACK);
        text_c(130, "SENSOR", 2, TFT_WHITE, TFT_BLACK);
        sprintf(line, "TARGET %u", base + CLEAR_COUNTS);
        text_c(175, line, 2, GRAY, TFT_BLACK);
        text_c(270, "PRESS BUTTON TO SKIP", 1, GRAY, TFT_BLACK);
        clear_t = 0;
        last_shown = 0xFFFF;
        break;
    }
}

int main(void) {
    uint32_t tick = 0;
    uint16_t last = 0, ps = 0, pr = 0;
    uint8_t start_edge, reset_edge;
    char line[24];

    CLKDIVbits.RCDIV = 0;       /* FCY = 16 MHz */
    sampler_init();             /* first: AN0 analog, everything else digital, Timer3 sampling at 100 Hz */
    buttons_init();
    buzzer_init();
    uart_log_init();
    uart_log_str("\r\n# BREVIA LOG. D,ms,state,raw,flt,base,ratio_x1000 / B,trial,base / R,trial,base,peak,rise,ratio_x1000,mgl_x1000,bac_x1000\r\n");
    buzzer_set(2000); delay_ms(150); buzzer_set(0);

    flt = sampler_filtered();
    signal_init(flt);
    base = signal_baseline();

    tft_init();
    tft_fill(TFT_BLACK);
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

        raw = sampler_raw();
        flt = sampler_filtered();
        if ((tick % 5) == 0) draw_strip((uint16_t)(tick / 20));
        if ((tick % LOG_EVERY_TICKS) == 0) {
            sprintf(logbuf, "D,%lu,%u,%u,%u,%u,%u\r\n", tick * TICK_MS, state, raw, flt, base, breath_ratio_x1000(flt, base));
            uart_log_str(logbuf);
        }

        uint8_t before = state;
        switch (state) {
        case S_WARMUP: {
            uint16_t left;
            if (warm_t < 60000u) warm_t += TICK_MS;
            left = (warm_t >= WARMUP_SECONDS * 1000u) ? 0 : (uint16_t)(WARMUP_SECONDS - warm_t / 1000u);
            if (left != last_shown) {
                last_shown = left;
                if (left) sprintf(line, "READY IN %2u S", left);
                else      sprintf(line, " SETTLING... ");
                text_c(222, line, 2, TFT_WHITE, TFT_BLACK);
            }
            if (warm_t % 3000u == TICK_MS) {                            /* a new quip every 3 s */
                char q[40];
                sprintf(q, "%-30.30s", quips[(warm_t / 3000u) % N_QUIPS]);
                text_c(250, q, 1, GRAY, TFT_BLACK);
            }
            cal_sum += flt;
            cal_n++;
            if (flt < cal_min) cal_min = flt;
            if (flt > cal_max) cal_max = flt;
            if (cal_n >= CAL_MS / TICK_MS || start_edge) {
                if (start_edge || (warm_t >= WARMUP_SECONDS * 1000u && cal_max - cal_min <= STABLE_COUNTS)) {
                    signal_init((uint16_t)(cal_sum / cal_n));          /* fixed until the next calibration */
                    base = signal_baseline();
                    enter_state(S_READY);
                } else {
                    cal_sum = 0; cal_n = 0; cal_min = 0xFFFF; cal_max = 0;
                }
            }
            break; }
        case S_READY:
            if (start_edge) enter_state(S_BLOW);
            else if (reset_edge) enter_state(S_WARMUP);                /* recalibrate */
            break;
        case S_BLOW: {
            uint16_t a, sc, h, w, rise;
            blow_t += TICK_MS;
            if (flt < dip_min) dip_min = flt;
            if (flt > peak) { peak = flt; if (signal_above(peak, base) >= 2) pk_x = 0xFFFE; }   /* new peak: move marker below */
            a = signal_above(flt, base);
            sc = (blow_t < 5000u) ? (uint16_t)(5 - blow_t / 1000u) : 0;   /* seconds of blowing left */
            if (sc != last_shown) {
                last_shown = sc;
                if (sc) sprintf(line, "  BLOW %u  ", sc);              /* same width as READING... so it overwrites */
                else    sprintf(line, "READING...");
                text_c(40, line, 3, sc ? TFT_WHITE : TFT_YELLOW, TFT_BLACK);
                if (!sc) { buzzer_set(2700); delay_ms(150); buzzer_set(0); }   /* stop blowing */
            }
            /* Progress bar: fills green over the 5 s blow, then refills yellow while it keeps reading. */
            if (blow_t <= BLOW_SECS * 1000u) w = (uint16_t)((uint32_t)blow_t * BAR_INNER / (BLOW_SECS * 1000u));
            else w = (uint16_t)((uint32_t)(blow_t - BLOW_SECS * 1000u) * BAR_INNER / (BLOW_MAX_MS - BLOW_SECS * 1000u));
            if (w > BAR_INNER) w = BAR_INNER;
            if (blow_t > BLOW_SECS * 1000u && blow_t - TICK_MS <= BLOW_SECS * 1000u) bar_w = 0;   /* start the yellow pass */
            if (w > bar_w) tft_rect(PAD + 2 + bar_w, BAR_Y + 2, w - bar_w, 20, blow_t <= BLOW_SECS * 1000u ? TFT_GREEN : TFT_YELLOW);
            bar_w = w;
            if (blow_t > BLOW_SECS * 1000u) {                           /* drumroll that speeds up while it reads */
                uint16_t since = (uint16_t)(blow_t - BLOW_SECS * 1000u);
                uint16_t per = since < 4000u ? 400 : (since < 8000u ? 250 : (since < 11000u ? 150 : 100));
                if ((since % per) < TICK_MS) { buzzer_set(2200); delay_ms(15); buzzer_set(0); }
            }
            /* Trace: x is time across the whole window, drawn over the shaded blow window. */
            h = (uint16_t)(((uint32_t)a * (TR_H - 2)) / TRACE_FULL);
            if (h > TR_H - 2) h = TR_H - 2;
            trace_x = (uint16_t)((uint32_t)blow_t * (TR_W - 2) / BLOW_MAX_MS);
            while (last_x <= trace_x) {                                 /* fill every column, no gaps */
                tft_rect(PAD + last_x, TR_Y + TR_H - 2 - h, 2, 2, TFT_CYAN);
                last_x++;
            }
            if (pk_x == 0xFFFE) {                                       /* peak marker: red tick above the trace + value */
                static uint16_t old_x = 0xFFFF;
                if (blow_t <= TICK_MS) old_x = 0xFFFF;
                if (old_x != 0xFFFF) tft_rect(PAD + old_x, TR_Y - 10, 3, 8, TFT_BLACK);
                tft_rect(PAD + trace_x, TR_Y - 10, 3, 8, TFT_RED);
                old_x = trace_x;
                pk_x = trace_x;
                sprintf(line, "PEAK +%-3u", signal_above(peak, base));
                tft_text(PAD, TR_Y - 24, line, 1, TFT_RED, TFT_BLACK);
            }
            rise = signal_above(peak, base);
            if (reset_edge) enter_state(S_READY);
            else if (blow_t >= BLOW_MIN_MS && rise >= MIN_RISE && flt <= base + rise / 2) enter_state(S_RESULT);   /* breath peaked and fell back by half */
            else if (blow_t >= BLOW_MAX_MS)
                enter_state(rise < MIN_RISE && (dip_min >= base || base - dip_min < WEAK_DIP) ? S_WEAK : S_RESULT);
            break; }
        case S_RESULT:
            if (flash_n) {                                              /* flashing categories, speed from the table */
                flash_t += TICK_MS;
                if (flash_t >= cats[res_cat].flash_ms) {
                    flash_t = 0;
                    if (flash_n != 255) flash_n--;
                    on = (flash_n == 0) ? 1 : (uint8_t)!on;            /* always ends lit */
                    draw_verdict(on);
                    if (on && ++beeps <= 6) { buzzer_set(2700); delay_ms(60); buzzer_set(0); }
                }
            }
            if (start_edge || reset_edge) enter_state(S_CLEAR);
            break;
        case S_WEAK:
            if (start_edge) enter_state(S_BLOW);                        /* straight to 3 2 1, no airing out needed */
            break;
        case S_CLEAR:
            if (flt <= base + CLEAR_COUNTS) clear_t += TICK_MS; else clear_t = 0;
            if (flt != last_shown) {
                last_shown = flt;
                sprintf(line, " NOW %-4u ", flt);
                text_c(200, line, 2, TFT_WHITE, TFT_BLACK);
            }
            if (start_edge || reset_edge || clear_t >= CLEAR_HOLD_MS) enter_state(S_READY);   /* one button: Start skips the wait */
            break;
        }
        if (state != before) last = buttons_ms();   /* screen redraws are slow: do not replay missed ticks */
    }
    return 0;
}
