/* Brevia firmware, live sensor version. MQ-3 on AN0 sampled at 100 Hz by the Timer3 interrupt (sampler.c).
 * Screens: warm-up countdown, ready, measuring (live bar, sweeping trace, peak), result (score, band, baseline).
 * Status strip at the bottom is always on: uptime, raw count, millivolts, filtered count, baseline.
 * The baseline is measured once at the end of warm-up. Reset on the ready screen measures it again.
 * Buttons: Start begins a test and confirms a result. Reset cancels during measuring and returns to ready.
 * Dec 9: UART CSV logging (uart_log.c), Rs/R0 ratio and estimated BAC (breath.c), and a recovery lockout
 * (CLEARING screen) that holds the next test until the reading is back near the old baseline.
 * The version before these changes is saved as main_pre_bac.c.txt.
 * The simulated-sensor version is saved as main_ui_sim.c.txt.
 * Dec 11: per-blow UART stream for analysis (Kalman builds). From the go beep, every 10 ms sample is sent as an
 * S line; after 12 s a P line (6 s prediction vs real peak) and an L line (latency stats). UART is interrupt driven
 * and the sample ring is also drained during delay_ms(), so beeps and jingles no longer overflow it.
 * Dec 11 (2): the Kalman update moved into the Timer3 ISR, so latency no longer includes TFT drawing; the ring is
 * only a log queue, drained during long draws too and paced by UART room. Before: main_pre_isrkf.c.txt.
 * Screen, LED bar, buzzer and button behavior are unchanged. Version before this: main_pre_uartlog.c.txt.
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
#include "brevia_config.h"
#include "kalman.h"

#define TUNING      (BREVIA_KALMAN && BREVIA_DEBUG)    /* tuning build: full read, all stats on screen */
#define FAST_RESULT (BREVIA_KALMAN && !BREVIA_DEBUG)   /* demo with Kalman: result at the 6 s prediction */
#define READ_END_MS (FAST_RESULT ? PRED_MS : BLOW_MAX_MS)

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
#define CAL_MS           5000   /* stability window; its average becomes the baseline */
#define STABLE_COUNTS    4      /* sensor is ready when FLT moves no more than this within one 5 s window (was 6) */
#define REF_PEAK_COUNTS  200    /* rise that scores 100, from the Dec 8 vodka towel tests (straight 75, diluted 48, water 5) */
#define BAND_YELLOW      30     /* PLACEHOLDER: score at or above this is yellow */
#define BAND_RED         70     /* PLACEHOLDER: score at or above this is red */
#define MIN_RISE         5      /* Dec 9: water squeezes rose 1 to 4, so 5 or more counts as alcohol */
#define BLOW_MAX_MS      12000  /* measuring ends after this long. Dec 10: vodka peaked at 3.7-5.2 s (was 20000) */
#define PEAK_WINDOW_MS   10000   /* only peaks up to here count: vodka peaked by 11-12 s on Dec 9; later creep is drift, not alcohol */
#define BLOW_MIN_MS      8000    /* never end on fall-back before this (was 14000) */
#define TICK_MS          50
#define CLEAR_COUNTS     8      /* FILL IN: next test allowed once FLT is within this many counts of the old baseline */
#define CLEAR_HOLD_MS    3000   /* ... and has stayed there this long */
#define SAT_COUNTS       1000   /* a peak at or above this hit the ADC ceiling: result is a minimum */
#define BAC_YELLOW       20     /* estimated BAC x 1000 (0.020 %) at or above this is yellow, once calibrated */
#define DRUNK_BAC        80     /* 0.08 %, the US driving limit: at or above shows DRUNK */
#define BAC_RED          80     /* 0.080 % at or above this is red, once calibrated */
#define LOG_EVERY_TICKS  2      /* one D line every 100 ms */
#define WARM_DRIFT       4      /* Dec 11: START is refused if FLT rose more than this in the last 3 s (sensor still heating) */
#define DEAD_COUNTS      10     /* START is refused below this: a dead or unplugged sensor (bad one read 3) */
#define PEAK_START_MS    1000   /* Dec 11: peaks in the first 1 s after the go beep do not count (breath during 3-2-1 lifts the start) */
#define SUSTAIN_TICKS    6      /* a new peak must hold for this many ticks (300 ms): single spikes do not count */
#define SKIP_HOLD_MS     3000   /* Dec 11: warm-up and CLEARING only skip on a 3 s button hold, taps are ignored */
#define CLEAR_STABLE_WINS 3     /* CLEARING also ends after this many FLAT windows (range <= FLAT_COUNTS) even if above TARGET */
#define FLAT_COUNTS      2      /* Dec 11: a slow 0.8/s recovery passed the old test and became a 131 baseline */
#define WARM_WINS        2      /* warm-up needs this many stable 5 s windows in a row (was 1) */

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
#define PRED_MS    6000         /* Kalman build: predict the final peak this long after the blow starts */
#if TUNING
#define FAKE_ODDS  0            /* tuning build: no fake-out, every result is real */
#else
#define FAKE_ODDS  3            /* a confident result fakes the opposite first, 1 time in this many (0 = never) */
#endif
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
static uint32_t ready_q4;       /* clean-air average while READY (x16, ~0.8 s): the baseline for the next blow */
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
#if BREVIA_KALMAN
static uint16_t pred_peak, pred_bac, kf_q15_us10, kf_float_us10;
static uint8_t  pred_done;
static uint16_t t_pk;           /* ms after the blow beep when the real peak happened */
#endif
static uint16_t hist[3] = {0xFFFF, 0xFFFF, 0xFFFF};   /* last 3 BAC x1000, newest first; 0xFFFF = none yet */
static uint16_t last_x;
static uint16_t drift_q[6];     /* FLT every 500 ms, last 3 s, kept in every state */
static uint8_t  drift_i;
static uint16_t sus_q[SUSTAIN_TICKS];
static uint8_t  sus_i;
static uint16_t hold_ms;        /* how long the button has been held */
static uint16_t clr_min, clr_max, clr_n;
static uint8_t  clr_wins, clr_flat, warm_wins;
static uint16_t clr_ref, warm_prev_avg;   /* Dec 11: net drift checks, a slow 0.4/s slide passed the per-window test */
static char logbuf[96];

#if BREVIA_KALMAN
/* ---- per-blow UART stream ----
 * S,trial,n,raw,flt,kf,pred,lat_us,dt_us   one per 10 ms sample, n = 0 at the go beep, for LOG_SAMPLES samples
 * P,trial,base,pred_peak,pred_rise,pred_bac,real_peak,real_rise,real_bac,t_peak_ms,screen,shown_bac,complete
 * L,trial,n,p50_us,p99_us,max_us,cpu_avg_us10,cpu_max_us10,ring_dropped,uart_dropped
 * real_peak: highest 8-sample average held 300 ms, from 1 s to PEAK_WINDOW_MS after the go beep (base if none higher). screen: R result, W too weak, X cancelled. */
#define LOG_SAMPLES 1200        /* 12 s of S lines, about 3.5 KB/s, a third of what 115200 baud carries */
static uint8_t  lg_on, lg_done;
static uint16_t lg_n, lg_trial, lg_base, lg_peak, lg_tpk, lg_prev_t, lg_drop0, lg_udrop0;
static char     lg_out = 'X';
static char     slbuf[48];
static uint16_t lg_sus[30];     /* last 300 ms of FLT: real peak uses the same held-300-ms rule as the screen */

static char *put_u(char *p, uint16_t v) {      /* faster than sprintf, this runs 100 times a second */
    char t[5];
    uint8_t n = 0;
    do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (n) *p++ = t[--n];
    *p++ = ',';
    return p;
}

static uint8_t log_sample(const sample_t *s) {   /* 1 = used, 0 = UART full, keep it queued */
    char *p = slbuf;
    uint16_t dt;
    if (!lg_on) return 1;                      /* not logging: just drop it from the queue */
    if (uart_log_room() < sizeof(slbuf)) return 0;
    dt = (uint16_t)(lg_n ? (uint16_t)(s->t_isr - lg_prev_t) * 4u : 0);   /* sample period, us: shows the 100 Hz timing holds */
    lg_prev_t = s->t_isr;
    lg_sus[lg_n % 30] = s->flt;
    if (lg_n >= PEAK_START_MS / 10 && lg_n < PEAK_WINDOW_MS / 10) {   /* same rule as the screen: 1 s to 10 s, held 300 ms */
        uint16_t m = lg_sus[0];
        uint8_t k;
        for (k = 1; k < 30; k++) if (lg_sus[k] < m) m = lg_sus[k];
        if (m > lg_peak) { lg_peak = m; lg_tpk = (uint16_t)(lg_n * 10u); }
    }
    *p++ = 'S'; *p++ = ',';
    p = put_u(p, lg_trial); p = put_u(p, lg_n); p = put_u(p, s->raw); p = put_u(p, s->flt);
    p = put_u(p, s->lvl); p = put_u(p, s->pred); p = put_u(p, s->lat_us); p = put_u(p, dt);
    p[-1] = '\r'; *p++ = '\n'; *p = 0;
    uart_log_str(slbuf);
    if (++lg_n >= LOG_SAMPLES) { lg_on = 0; lg_done = 1; }
    return 1;
}

static void log_finish(uint8_t complete) {
    uint16_t rr = signal_above(lg_peak, lg_base), pr = signal_above(pred_peak, lg_base);
    uint16_t rbac = (rr >= MIN_RISE) ? breath_bac_x1000(breath_mgl_x1000(breath_ratio_x1000(lg_peak, lg_base))) : 0;
    kf_stats_t st;
    lg_on = 0; lg_done = 0;
    sprintf(logbuf, "P,%u,%u,%u,%u,%u,%u,%u,%u,%u,%c,%u,%u\r\n", lg_trial, lg_base, pred_peak, pr, pred_bac,
            lg_peak, rr, rbac, lg_tpk, lg_out, lg_out == 'R' ? res_bac : 0, complete);
    uart_log_str(logbuf);
    kf_stats(&st);
    sprintf(logbuf, "L,%u,%lu,%u,%u,%u,%u,%u,%u,%u\r\n", lg_trial, st.n, st.lat_p50_us, st.lat_p99_us, st.lat_max_us,
            st.cpu_avg_us10, st.cpu_max_us10, (uint16_t)(st.dropped - lg_drop0), (uint16_t)(uart_log_dropped() - lg_udrop0));
    uart_log_str(logbuf);
}
#endif

/* ---- live time-to-ready estimate (warm-up and CLEARING) ----
 * Dec 11: computed from the data, not a timer. Once a second: 1 s average of FLT, slope smoothed with an EMA.
 * The MQ-3 settles roughly exponentially, so its slope also decays exponentially:
 *   stability: tau = 3 s / ln(slope 3 s ago / slope now), time until |slope| < STABLE_COUNTS per 5 s = tau x ln(|slope| / thr)
 *   CLEARING:  tau = gap / |slope| (gap = FLT - base), time until gap < CLEAR_COUNTS = tau x ln(gap / CLEAR_COUNTS)
 * Then + 5 s for the stability window itself. The displayed number is smoothed and counts down between updates.
 * Only a guess: the screen still changes only when the real stability test passes. */
static float   eta_acc, eta_prev, eta_s, eta_hist[4], eta_shown;
static uint8_t eta_n, eta_k, eta_secs, eta_bad;

static float ln_f(float x) {                    /* natural log for x >= 1, no libm needed */
    float r = 0, y, y2;
    while (x > 2.7182818f) { x /= 2.7182818f; r += 1.0f; }
    y = (x - 1.0f) / (x + 1.0f); y2 = y * y;
    return r + 2.0f * y * (1.0f + y2 / 3.0f + y2 * y2 / 5.0f + y2 * y2 * y2 / 7.0f);
}
static float abs_f(float x) { return x < 0 ? -x : x; }

static void eta_reset(void) { eta_acc = 0; eta_n = 0; eta_secs = 0; eta_bad = 0; eta_shown = -1; }

/* Call every tick. clearing = 1 adds the back-to-baseline estimate. Updates eta_shown once a second:
 * -1 = no estimate yet ("--"), else seconds. Returns 1 on the ticks where it changed. */
static uint8_t eta_tick(uint16_t f, uint8_t clearing, uint16_t win_left_ms) {   /* win_left_ms: rest of the current 5 s window */
    uint8_t flat = 0;
    float avg, a, old, t = -1, thr = (float)STABLE_COUNTS / (CAL_MS / 1000.0f);
    eta_acc += f;
    if (++eta_n < 1000 / TICK_MS) return 0;
    avg = eta_acc / eta_n; eta_acc = 0; eta_n = 0;
    if (eta_secs) eta_s = (eta_secs == 1) ? avg - eta_prev : 0.7f * eta_s + 0.3f * (avg - eta_prev);
    eta_prev = avg;
    if (eta_secs < 250) eta_secs++;
    eta_hist[eta_k] = eta_s; eta_k = (uint8_t)((eta_k + 1) & 3);    /* eta_hist[eta_k] is now the slope 3 s ago */
    if (eta_secs < 5) return 0;                                      /* not enough data yet */
    a = abs_f(eta_s); old = eta_hist[eta_k];
    if (a <= thr) { t = win_left_ms / 1000.0f; flat = 1; }           /* already flat: just the rest of this window */
    else if (old * eta_s > 0 && abs_f(old) > a * 1.05f) {            /* slope shrinking: exponential settle */
        float tau = 3.0f / ln_f(abs_f(old) / a);
        if (tau > 120.0f) tau = 120.0f;
        t = tau * ln_f(a / thr) + CAL_MS / 1000.0f;
    }
    if (clearing) {
        float gap = avg - (float)base;
        if (gap > CLEAR_COUNTS) {
            if (eta_s < -0.05f) {
                float tg = (gap / -eta_s) * ln_f(gap / CLEAR_COUNTS) + CAL_MS / 1000.0f;
                if (t < tg) t = tg;
            } else t = -1;                                           /* not falling toward the baseline */
        }
    }
    if (t > 300.0f) t = -1;
    if (t < 0) {
        if (eta_shown > 1.0f) eta_shown -= 1.0f;                     /* brief glitch: keep counting down */
        if (++eta_bad >= 3) eta_shown = -1;
    } else {
        eta_bad = 0;
        if (flat && !(clearing && avg - (float)base > CLEAR_COUNTS)) eta_shown = t;   /* flat: show the window time as is */
        else eta_shown = (eta_shown < 0) ? t : 0.6f * (eta_shown - 1.0f) + 0.4f * t;   /* smooth so it does not jump */
        if (eta_shown < 0) eta_shown = 0;
    }
    return 1;
}

static void eta_text(char *dst) {
    if (eta_secs < 5)            sprintf(dst, " CHECKING... ");
    else if (eta_shown < 0)      sprintf(dst, "READY IN ~-- ");
    else if (eta_shown < 1.0f)   sprintf(dst, "ALMOST READY ");
    else                         sprintf(dst, "READY IN ~%-3u", (uint16_t)(eta_shown + 0.5f));
}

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
#if TUNING
    if (state == S_RESULT) {     /* predicted (at 6 s) vs real result */
        char a[8], b[8];
        bac_text(a, pred_bac); bac_text(b, res_bac);
        sprintf(tmp, "PRED %s @%uS  REAL %s @%u.%uS", a, PRED_MS / 1000, b, t_pk / 1000, (t_pk % 1000) / 100);
        sprintf(line, "%-38.38s", tmp);
        tft_text(PAD, STRIP_Y, line, 1, MAGENTA, TFT_BLACK);
        sprintf(tmp, "RISE %u PRED %u BASE %u R %u.%03u", res_rise, signal_above(pred_peak, base), base,
                res_ratio / 1000, res_ratio % 1000);
    } else {                     /* latency: ISR entry to filter done; filter cost Q15 vs float */
        kf_stats_t st;
        kf_stats(&st);
        sprintf(tmp, "LAT P50 %u P99 %u MAX %uUS", st.lat_p50_us, st.lat_p99_us, st.lat_max_us);
        sprintf(line, "%-38.38s", tmp);
        tft_text(PAD, STRIP_Y, line, 1, TFT_CYAN, TFT_BLACK);
        sprintf(tmp, "KF Q15 %u.%uUS FLOAT %u.%uUS DROP %u", kf_q15_us10 / 10, kf_q15_us10 % 10,
                kf_float_us10 / 10, kf_float_us10 % 10, st.dropped);
    }
    (void)uptime_s;
    sprintf(line, "%-38.38s", tmp);
    tft_text(PAD, STRIP_Y + 12, line, 1, GRAY, TFT_BLACK);
#else
    if (state == S_RESULT)       /* result details live in the bottom bar */
        sprintf(tmp, "RISE %u  RATIO %u.%03u  BASE %u", res_rise, res_ratio / 1000, res_ratio % 1000, base);
    else
        sprintf(tmp, "UP %uS  BASE %u", uptime_s, base);
    sprintf(line, "%-38.38s", tmp);                                    /* 38 x 6 px fits inside the padding */
    tft_text(PAD, STRIP_Y, line, 1, TFT_CYAN, TFT_BLACK);
    sprintf(tmp, "RAW %u  %uMV  FLT %u", raw, sampler_mv(raw), flt);
    sprintf(line, "%-38.38s", tmp);
    tft_text(PAD, STRIP_Y + 12, line, 1, GRAY, TFT_BLACK);
#endif
}

static void enter_state(uint8_t s) {
    char line[24];
    state = s;
    tft_rect(0, STRIP_Y, TFT_WIDTH, TFT_HEIGHT - STRIP_Y, TFT_BLACK);  /* repaint the strip area too, so every pixel is redrawn */
    tft_rect(0, BANNER_H, TFT_WIDTH, STRIP_Y - BANNER_H, TFT_BLACK);   /* clear content area only */
    switch (s) {
    case S_WARMUP:
        draw_banner("LOADING UP", TFT_BLUE);
        text_c(72, "BREVIA", 6, TFT_WHITE, TFT_BLACK);              /* 36 x 48 px per letter */
        text_c(134, TAG_A, 2, ORANGE, TFT_BLACK);
        text_c(154, TAG_B, 2, ORANGE, TFT_BLACK);
        text_c(174, TAG_C, 2, ORANGE, TFT_BLACK);
        warm_t = 0;
        warm_wins = 0;
        cal_sum = 0;
        cal_n = 0;
        cal_min = 0xFFFF;
        cal_max = 0;
        text_c(270, "HOLD BUTTON 3 S TO SKIP", 1, GRAY, TFT_BLACK);
        last_shown = 0xFFFF;
        eta_reset();
        break;
    case S_READY:
        ready_q4 = (uint32_t)flt << 4;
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
            uint8_t sec, i;
            signal_init((uint16_t)(ready_q4 >> 4));                    /* baseline = clean air just before the press */
            base = signal_baseline();
            for (sec = 3; sec > 0; sec--) {                            /* 3 2 1: get the mouth or bottle in place, no blowing */
                sprintf(line, "%u", sec);
                text_c(120, line, 12, TFT_WHITE, TFT_BLACK);
                for (i = 0; i < 10; i++) {
                    if (i == 0) buzzer_set(2700);                       /* tick on each count */
                    delay_ms(100);
                    if (i == 0) buzzer_set(0);
                }
            }
        }
        tft_rect(0, BANNER_H, TFT_WIDTH, STRIP_Y - BANNER_H, TFT_BLACK);
        draw_banner("BLOW NOW", TFT_RED);
        tft_rect(PAD, BAR_Y, TFT_WIDTH - 2 * PAD, 24, TFT_WHITE);      /* bar outline */
        tft_rect(PAD + 2, BAR_Y + 2, BAR_INNER, 20, TFT_BLACK);
        tft_rect(PAD, TR_Y + TR_H, TR_W, 1, GRAY);                     /* trace baseline */
        tft_rect(PAD, TR_Y, (uint16_t)((uint32_t)TR_W * (BLOW_SECS * 1000u) / READ_END_MS), TR_H, DKBLUE);   /* blow window shaded */
        text_c(TR_Y + TR_H + 6, "BLOW      READ", 1, GRAY, TFT_BLACK);
        last_x = 0;
        pk_x = 0xFFFF;
#if BREVIA_KALMAN
        kf_service();                                                  /* countdown samples go to the old run */
        if (lg_on || lg_done) log_finish(lg_done);
        kf_reset(base);
        kf_stats_clear();                                              /* latency stats per blow */
        sampler_flush();                                               /* log starts with the first post-reset sample */
        pred_done = 0; pred_peak = base; pred_bac = 0; t_pk = 0;
#endif
        peak = base;                                                   /* was sampler_filtered(): a high start became the peak */
        for (sus_i = 0; sus_i < SUSTAIN_TICKS; sus_i++) sus_q[sus_i] = base;
        sus_i = 0;
        dip_min = base;
        blow_t = 0;
        trial++;
        sprintf(logbuf, "B,%u,%u\r\n", trial, base);
        uart_log_str(logbuf);
#if BREVIA_KALMAN
        lg_trial = trial; lg_base = base; lg_n = 0; lg_peak = base; lg_tpk = 0; lg_out = 'X';
        lg_drop0 = sampler_dropped(); lg_udrop0 = uart_log_dropped();  /* L line reports drops for this blow only */
        lg_on = 1;                                                     /* S lines from here (n = 0 at the go beep) */
#endif
        trace_x = 0;
        buzzer_set(2700); delay_ms(400); buzzer_set(0);              /* go: long beep */
        bar_w = 0;
        last_shown = 0xFFFF;
        break;
    case S_RESULT: {
#if BREVIA_KALMAN
        lg_out = 'R';
#endif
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
        if (cal && FAKE_ODDS && ((buttons_ms() ^ raw ^ trial) % (FAKE_ODDS ? FAKE_ODDS : 1)) == 0 &&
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
#if BREVIA_KALMAN
        lg_out = 'W';
#endif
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
        text_c(270, "HOLD BUTTON 3 S TO SKIP", 1, GRAY, TFT_BLACK);
        clear_t = 0;
        clr_min = 0xFFFF; clr_max = 0; clr_n = 0; clr_wins = 0; clr_flat = 0;
        last_shown = 0xFFFF;
        eta_reset();
        text_c(230, " CHECKING... ", 2, TFT_WHITE, TFT_BLACK);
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
#if BREVIA_KALMAN
    kf_bench(&kf_q15_us10, &kf_float_us10);                            /* one-time Q15 vs float timing */
    kf_reset(sampler_filtered());
#endif
    uart_log_init();
    uart_log_str("\r\n# BREVIA LOG. D,ms,state,raw,flt,base,ratio_x1000 / B,trial,base / R,trial,base,peak,rise,ratio_x1000,mgl_x1000,bac_x1000\r\n");
#if BREVIA_KALMAN
    uart_log_str("# S,trial,n,raw,flt,kf,pred,lat_us,dt_us / P,trial,base,pred_peak,pred_rise,pred_bac,real_peak,real_rise,real_bac,t_peak_ms,screen,shown_bac,complete\r\n");
    uart_log_str("# L,trial,n,p50_us,p99_us,max_us,cpu_avg_us10,cpu_max_us10,ring_dropped,uart_dropped / K,q15_us10,float_us10\r\n");
    sprintf(logbuf, "K,%u,%u\r\n", kf_q15_us10, kf_float_us10);
    uart_log_str(logbuf);
    kf_set_hook(log_sample);                                           /* S lines come from the sample stream itself */
    delay_set_hook(kf_service);                                        /* keep the log moving during beeps and jingles */
    tft_set_idle_hook(kf_service);                                     /* ... and during long screen draws */
#endif
    buzzer_set(2000); delay_ms(150); buzzer_set(0);

    flt = sampler_filtered();
    for (drift_i = 0; drift_i < 6; drift_i++) drift_q[drift_i] = 0;   /* 0 = unknown: the first 3 s count as drifting */
    drift_i = 0;
    signal_init(flt);
    base = signal_baseline();

    tft_init();
    tft_fill(TFT_BLACK);
    enter_state(S_WARMUP);
    last = buttons_ms();        /* start the tick clock now: setup took a few seconds, do not replay them */

    while (1) {
        uint16_t t;
#if BREVIA_KALMAN
        kf_service();                                                   /* drain the ISR ring every pass, not every tick */
        if (lg_done) log_finish(1);                                     /* 12 s after the go beep: P and L lines */
#endif
        t = buttons_ms();
        if ((uint16_t)(t - last) < TICK_MS) continue;
        last += TICK_MS;
        tick++;

        start_edge = (button_presses(BTN_START) != ps);
        if (button_down(BTN_START)) { if (hold_ms < 60000u) hold_ms += TICK_MS; } else hold_ms = 0;
        reset_edge = (button_presses(BTN_RESET) != pr);
        ps = button_presses(BTN_START);
        pr = button_presses(BTN_RESET);

        raw = sampler_raw();
        flt = sampler_filtered();
        if ((tick % 10) == 0) { drift_q[drift_i] = flt; drift_i = (uint8_t)((drift_i + 1) % 6); }   /* drift_q[drift_i] is now 3 s old */
        if ((tick % 5) == 0) draw_strip((uint16_t)(tick / 20));
        if ((tick % LOG_EVERY_TICKS) == 0) {
            sprintf(logbuf, "D,%lu,%u,%u,%u,%u,%u\r\n", tick * TICK_MS, state, raw, flt, base, breath_ratio_x1000(flt, base));
            uart_log_str(logbuf);
        }

        uint8_t before = state;
        switch (state) {
        case S_WARMUP: {
            /* No fixed timer: ready once FLT moves no more than STABLE_COUNTS within one CAL_MS window.
             * READY IN ~X is a live estimate from how fast FLT is settling (eta_tick). */
            if (warm_t < 60000u) warm_t += TICK_MS;
            if (eta_tick(flt, 0, (uint16_t)((CAL_MS / TICK_MS - cal_n) * TICK_MS)) || last_shown == 0xFFFF) {
                last_shown = 0;
                eta_text(line);
                text_c(222, line, 2, TFT_WHITE, TFT_BLACK);
            }
            if (warm_t % 3000u == TICK_MS) {                            /* a new quip every 3 s */
                tft_rect(PAD, 250, TFT_WIDTH - 2 * PAD, 8, TFT_BLACK);   /* clear the old quip, then centre the new one */
                text_c(250, quips[(warm_t / 3000u) % N_QUIPS], 1, GRAY, TFT_BLACK);
            }
            cal_sum += flt;
            cal_n++;
            if (flt < cal_min) cal_min = flt;
            if (flt > cal_max) cal_max = flt;
            if (cal_n >= CAL_MS / TICK_MS || hold_ms >= SKIP_HOLD_MS) {
                uint16_t d = cal_max - cal_min;                         /* how much it moved this window */
                uint16_t avg = (uint16_t)(cal_sum / cal_n);
                uint16_t net = avg > warm_prev_avg ? avg - warm_prev_avg : warm_prev_avg - avg;   /* change since the last window */
                if (d <= STABLE_COUNTS && (warm_wins == 0 || net <= FLAT_COUNTS)) { if (warm_wins < 255) warm_wins++; } else warm_wins = (d <= STABLE_COUNTS) ? 1 : 0;
                warm_prev_avg = avg;
                if (hold_ms >= SKIP_HOLD_MS || warm_wins >= WARM_WINS) {   /* no tap skip: only a 3 s hold */
                    signal_init((uint16_t)(cal_sum / cal_n));          /* fixed until the next calibration */
                    base = signal_baseline();
                    enter_state(S_READY);
                } else {
                    cal_sum = 0; cal_n = 0; cal_min = 0xFFFF; cal_max = 0;
                }
            }
            break; }
        case S_READY:
            ready_q4 = ready_q4 - (ready_q4 >> 4) + flt;
            if (start_edge) {
                uint16_t old = drift_q[drift_i];
                const char *why = 0;
                if (flt < DEAD_COUNTS)                 why = " SENSOR ERROR: CHECK WIRING ";
                else if (old == 0 || flt > old + WARM_DRIFT) why = "SENSOR WARMING, WAIT A FEW SEC";
                if (why) {                                             /* refuse START: a drifting or dead sensor gives false results */
                    text_c(186, why, 1, ORANGE, TFT_BLACK);
                    buzzer_set(1000); delay_ms(200); buzzer_set(0);
                } else {
                    enter_state(S_BLOW);
                }
            }
            else if (reset_edge) enter_state(S_WARMUP);                /* recalibrate */
            break;
        case S_BLOW: {
            uint16_t a, sc, h, w, rise;
            blow_t += TICK_MS;
            if (flt < dip_min) dip_min = flt;
            {   /* sustained level: the lowest FLT of the last 300 ms */
                uint8_t k;
                uint16_t sus;
                sus_q[sus_i] = flt; sus_i = (uint8_t)((sus_i + 1) % SUSTAIN_TICKS);
                sus = sus_q[0];
                for (k = 1; k < SUSTAIN_TICKS; k++) if (sus_q[k] < sus) sus = sus_q[k];
            if (sus > peak && blow_t >= PEAK_START_MS && blow_t <= PEAK_WINDOW_MS) {
#if BREVIA_KALMAN
                t_pk = blow_t;
#endif
                peak = sus; if (signal_above(peak, base) >= 2) pk_x = 0xFFFE; }   /* new peak: move marker below */
            }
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
            else w = (uint16_t)((uint32_t)(blow_t - BLOW_SECS * 1000u) * BAR_INNER / (READ_END_MS - BLOW_SECS * 1000u));
            if (w > BAR_INNER) w = BAR_INNER;
            if (blow_t > BLOW_SECS * 1000u && blow_t - TICK_MS <= BLOW_SECS * 1000u) bar_w = 0;   /* start the yellow pass */
            if (w > bar_w) tft_rect(PAD + 2 + bar_w, BAR_Y + 2, w - bar_w, 20, blow_t <= BLOW_SECS * 1000u ? TFT_GREEN : TFT_YELLOW);
            bar_w = w;
            if (blow_t > BLOW_SECS * 1000u) {                           /* drumroll that speeds up while it reads */
                uint16_t since = (uint16_t)(blow_t - BLOW_SECS * 1000u);
                uint16_t per = since < 2500u ? 400 : (since < 4500u ? 250 : (since < 6000u ? 150 : 100));
                if ((since % per) < TICK_MS) { buzzer_set(2200); delay_ms(15); buzzer_set(0); }
            }
            /* Trace: x is time across the whole window, drawn over the shaded blow window. */
            h = (uint16_t)(((uint32_t)a * (TR_H - 2)) / TRACE_FULL);
            if (h > TR_H - 2) h = TR_H - 2;
            trace_x = (uint16_t)((uint32_t)blow_t * (TR_W - 2) / READ_END_MS);
            while (last_x <= trace_x) {                                 /* fill every column, no gaps */
                tft_rect(PAD + last_x, TR_Y + TR_H - 2 - h, 2, 2, TFT_CYAN);
#if TUNING
                {   /* Kalman level on top of the raw trace, in yellow */
                    uint16_t kh = (uint16_t)(((uint32_t)signal_above(kf_level(), base) * (TR_H - 2)) / TRACE_FULL);
                    if (kh > TR_H - 2) kh = TR_H - 2;
                    tft_rect(PAD + last_x, TR_Y + TR_H - 2 - kh, 1, 1, TFT_YELLOW);
                }
#endif
                last_x++;
            }
#if BREVIA_KALMAN
            if (!pred_done && blow_t >= PRED_MS) {                      /* early prediction of the final peak */
                uint16_t ph, pr;
                char pb[8];
                pred_done = 1;
                pred_peak = kf_predict_peak();
                if (pred_peak < peak) pred_peak = peak;                 /* the peak already seen is the floor */
#if FAST_RESULT
                peak = pred_peak;                                       /* demo: the prediction is the result */
#endif
                pr = signal_above(pred_peak, base);
                pred_bac = (pr >= MIN_RISE) ? breath_bac_x1000(breath_mgl_x1000(breath_ratio_x1000(pred_peak, base))) : 0;
#if TUNING
                ph = (uint16_t)(((uint32_t)pr * (TR_H - 2)) / TRACE_FULL);
                if (ph > TR_H - 2) ph = TR_H - 2;
                tft_rect(PAD + trace_x, TR_Y + TR_H - 2 - ph, TR_W - trace_x, 1, MAGENTA);   /* predicted level from here on */
                bac_text(pb, pred_bac);
                sprintf(line, "PREDICT %s", pb);
                tft_text(TFT_WIDTH - PAD - 78, TR_Y - 24, line, 1, MAGENTA, TFT_BLACK);
#else
                (void)ph; (void)pb;
#endif
            }
#endif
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
            else if (blow_t >= READ_END_MS)
                enter_state(!TUNING && rise < MIN_RISE && (dip_min >= base || base - dip_min < WEAK_DIP) ? S_WEAK : S_RESULT);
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
            /* Same test as warm-up: ready once FLT moves no more than STABLE_COUNTS in a 5 s window, and is back near
             * the old baseline. If it settles flat above TARGET for CLEAR_STABLE_WINS windows, that is the new clean air. */
            if (eta_tick(flt, 1, (uint16_t)((CAL_MS / TICK_MS - clr_n) * TICK_MS))) { eta_text(line); text_c(230, line, 2, TFT_WHITE, TFT_BLACK); }
            if (flt < clr_min) clr_min = flt;
            if (flt > clr_max) clr_max = flt;
            if (++clr_n >= CAL_MS / TICK_MS) {
                if (clr_max - clr_min <= STABLE_COUNTS) { if (clr_wins < 255) clr_wins++; } else clr_wins = 0;
                if (clr_max - clr_min <= FLAT_COUNTS)   { if (clr_flat == 0) clr_ref = flt; if (clr_flat < 255) clr_flat++; } else clr_flat = 0;
                if (clr_flat && (flt > clr_ref + FLAT_COUNTS || flt + FLAT_COUNTS < clr_ref)) { clr_flat = 1; clr_ref = flt; }   /* still sliding: restart */
                clr_min = 0xFFFF; clr_max = 0; clr_n = 0;
            }
            if (flt != last_shown) {
                last_shown = flt;
                sprintf(line, " NOW %-4u ", flt);
                text_c(200, line, 2, TFT_WHITE, TFT_BLACK);
            }
            if (hold_ms >= SKIP_HOLD_MS ||
                (clr_wins >= 1 && flt <= base + CLEAR_COUNTS) || clr_flat >= CLEAR_STABLE_WINS) enter_state(S_READY);
            break;
        }
        if (state != before) last = buttons_ms();   /* screen redraws are slow: do not replay missed ticks */
    }
    return 0;
}
