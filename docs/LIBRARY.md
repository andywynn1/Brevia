# Brevia library documentation

EE 2361 Intro to Microcontrollers, final project. Andrew Nguyen, Jack Jones, Hamud Mohamed. December 16, 2026.

## 1. Introduction

The Brevia library is a set of small C modules for the PIC24FJ64GA002. Together they read an MQ-3 alcohol gas sensor, filter the signal, predict where the slow sensor will settle, convert the reading to an estimated blood alcohol content (BAC), draw results on an ILI9341 color display, and log data to a laptop over UART.

Each module has one header and can be used on its own:

| Module | Header | What it does |
|---|---|---|
| Sampler | `sampler.h` | Samples the ADC at 100 Hz from a Timer3 interrupt, keeps an 8-sample moving average, runs the Kalman update in the same interrupt, and passes each timestamped sample to the main loop through a lock-free ring buffer |
| Kalman filter | `kalman.h` | Two-state (level, rise rate) fixed-point Kalman filter that runs inside the sampling interrupt. Predicts the sensor's final peak 6 s into a reading instead of waiting up to 20 s. Keeps latency statistics |
| Breath conversion | `breath.h` | Converts ADC counts to the sensor resistance ratio Rs/R0, then to breath alcohol (mg/L) through a calibration table, then to estimated BAC |
| Baseline | `signal.h` | Slow running average of clean air, and helpers for "rise above baseline" |
| Display | `tft.h` | ILI9341 240x320 TFT driver over bit-banged SPI: fill, rectangles and scaled text |
| UART log | `uart_log.h` | Interrupt-driven, non-blocking serial output at 115200 baud |
| Buttons | `buttons.h` | Debounced buttons, a 1 ms system tick, and `delay_ms()` |
| Buzzer | `buzzer.h` | Square-wave tones on a passive buzzer |

Build switches live in `brevia_config.h`:

| Switch | Value | Effect |
|---|---|---|
| `BREVIA_KALMAN` | 1 | Ring buffer and Kalman filter are built. The result comes at the 6 s prediction |
| `BREVIA_KALMAN` | 0 | Fallback: no filter, result after the full read (up to 12 s) |
| `BREVIA_DEBUG` | 1 | Tuning build: full read, predicted vs real peak and latency on screen |

Brevia gives a relative estimate for a class demo. It is not a legal or safety BAC measurement.

## 2. Hardware description

| Part | Part number | Role | Link |
|---|---|---|---|
| Microcontroller | Microchip PIC24FJ64GA002, 28-pin DIP | 16 MHz (FRC + PLL), 10-bit ADC, timers, UART | https://www.microchip.com/en-us/product/PIC24FJ64GA002 |
| Alcohol gas sensor | Winsen MQ-3 on a breakout module | Tin-oxide element with a 5 V heater. Its resistance falls as alcohol vapor rises, so the module's analog output voltage rises | https://www.winsen-sensor.com/sensors/alcohol-sensor/mq3.html |
| Display | ILI9341 2.4 in SPI TFT, 240x320 | Shows state, live trace and result | https://cdn-shop.adafruit.com/datasheets/ILI9341.pdf |
| USB to UART | Silicon Labs CP2102 module | Powers the board from USB (5 V and 3.3 V) and carries the UART log to a laptop | https://www.silabs.com/interface/usb-bridges/classic/device.cp2102 |
| Buzzer | Passive piezo buzzer | Tones and result jingles | |
| Button | Momentary push button | Start, confirm, 3 s hold to skip | |
| Programmer | MPLAB Snap | Attached only while programming | |

### Pin map

| PIC pin | Signal | Connects to |
|---|---|---|
| 1 | MCLR | 10 kΩ pull-up to 3.3 V, Snap pin 1 |
| 2 | RA0 / AN0 | MQ-3 AO through an equal-value divider, 100 nF to ground |
| 4, 5 | PGED1, PGEC1 | Snap pins 4 and 5 |
| 6 | RB2 | TFT SCK |
| 7 | RB3 | TFT SDI (MOSI) |
| 11 | RB4 | TFT CS |
| 12 | RA4 | TFT RESET |
| 14 | RB5 | TFT DC |
| 15 | RB6 / U1TX (RP6) | CP2102 RXD |
| 23 | RB12 | Button to ground (internal pull-up) |
| 25 | RB14 | Passive buzzer |
| 13, 28 | VDD, AVDD | 3.3 V, 0.1 µF each |
| 20 | VCAP | 10 µF to ground |
| 8, 19, 27 | VSS, AVSS | Ground |

### Power

The 3.3 V rail (PIC, TFT logic) comes from the CP2102's 3V3 pin. The MQ-3 heater and TFT backlight run from USB 5 V. An LM 3.3 V regulator was used first but burned out during bring-up. The divider keeps the MQ-3 output (up to 5 V) below 3.3 V at the ADC pin.

### Peripherals used

| Peripheral | Used by | Setting |
|---|---|---|
| Timer3 + ADC | Sampler | 100 Hz, interrupt priority 5 (highest) |
| Timer4 | Sampler, Kalman | Free-running, 4 µs per tick, for timestamps |
| Timer2 | Buttons | 1 ms tick, priority 4 |
| Timer1 | Buzzer | Toggles RB14 at 2x the tone frequency |
| UART1 | UART log | 115200 baud 8N1, TX interrupt priority 1 (lowest) |

## 3. Program flow

```
        +-------------------+      Timer3 ISR, every 10 ms (priority 5)
        |  MQ-3 -> AN0 ADC  |----> read ADC, update 8-sample average,
        +-------------------+      kf_isr_sample(): Kalman update + prediction + latency,
                                   push {raw, avg, level, pred, time, latency} into ring
                                              |
                                              v
   main loop  -------------------------------------------------------------
   |  kf_service(): hand queued samples to the UART logging hook
   |  every 50 ms: state machine tick
   |
   |   WARM-UP --stable 2 x 5 s--> READY --button--> BLOW --6 s--> RESULT
   |      ^                          ^   (baseline)   |  3-2-1, 5 s blow  |
   |      |                          |                v                   v
   |      |                          +--- CLEARING <--+---- button -------+
   |      |                          |   (wait for sensor to recover)
   |      |                          +--- TOO WEAK (no rise, no dip) -> BLOW
   |
   |  at 6 s: peak = max(highest seen, kf_predict_peak())
   |          rise -> breath_ratio_x1000() -> breath_mgl_x1000() -> breath_bac_x1000()
   |          -> category (SOBER, TIPSY, DRUNK, CALL YO UBER) -> tft_*() + buzzer tune
   |  every 100 ms and per sample: uart_log_str() -> UART TX ISR -> CP2102 -> laptop
   ------------------------------------------------------------------------
```

## 4. Full documentation

All functions are C, use `<stdint.h>` types, and never block unless the description says so. Counts are 10-bit ADC counts (0 to 1023) at the PIC pin.

### 4.1 Sampler: `sampler.h`

Call `sampler_init()` first in `main`, before `buttons_init()` and `buzzer_init()`, because it sets `AD1PCFG` so that only AN0 is analog.

| Function | Arguments | Returns | Description |
|---|---|---|---|
| `void sampler_init(void)` | none | nothing | Configures the ADC on AN0, primes the moving average with one reading, starts Timer3 at 100 Hz (priority 5). With `BREVIA_KALMAN`, also starts Timer4 for timestamps |
| `uint16_t sampler_raw(void)` | none | latest raw count, 0 to 1023 | Most recent ADC reading |
| `uint16_t sampler_filtered(void)` | none | average of the last 8 samples, 0 to 1023 | Moving average updated in the ISR |
| `uint16_t sampler_mv(uint16_t raw)` | `raw`: ADC count | millivolts at the pin | Assumes a 3.3 V reference: `raw x 3300 / 1023` |
| `uint8_t sampler_pop(sample_t *out)` | `out`: where to copy the oldest sample | 1 if a sample was copied, 0 if the ring is empty | Main-loop side of the ring buffer. Kalman builds only |
| `uint8_t sampler_peek(sample_t *out)` | `out`: where to copy the oldest sample | 1 if copied, 0 if empty | Like `sampler_pop()` but leaves the sample in the ring |
| `void sampler_skip(void)` | none | nothing | Removes the oldest sample, after a peek |
| `void sampler_flush(void)` | none | nothing | Empties the ring, for example at the start of a blow |
| `uint16_t sampler_dropped(void)` | none | samples lost because the ring was full | Should stay 0 |
| `uint16_t sampler_now(void)` | none | current Timer4 count | 4 µs per tick, wraps every 262 ms. Use 16-bit subtraction for differences |

Data structure:

```c
typedef struct {
    uint16_t raw;     /* ADC count */
    uint16_t flt;     /* 8-sample average after this sample */
    uint16_t lvl;     /* Kalman level after this sample */
    uint16_t pred;    /* Kalman predicted peak after this sample */
    uint16_t t_isr;   /* Timer4 count at ISR entry, 4 us ticks */
    uint16_t lat_us;  /* ISR entry to filter update done, us */
} sample_t;
#define SAMPLER_RING 128  /* power of two: 1.28 s of samples at 100 Hz */
```

The ring buffer is lock-free: the ISR writes only the head index and the main loop writes only the tail index, so neither side disables interrupts. When the ring is full the ISR drops the newest sample and counts it instead of waiting.

### 4.2 Kalman filter: `kalman.h`

Requires `BREVIA_KALMAN 1` and the sampler. The filter update runs inside the Timer3 interrupt, so a slow main loop (screen drawing, logging) can delay the log but never the filter. The state is level (counts) and rise rate (counts per second), stored in Q8 fixed point. The gains are the steady-state Kalman gains (K level 0.0162, K rate 0.0132 per second), stored as Q15 constants, because the PIC24 has no floating-point unit.

| Function | Arguments | Returns | Description |
|---|---|---|---|
| `void kf_reset(uint16_t counts)` | `counts`: starting level, usually the baseline | nothing | Sets level to `counts` and rate to 0 |
| `void kf_isr_sample(sample_t *e)` | `e`: the sample being built in the ISR (`raw`, `t_isr` set) | nothing; fills `e->lvl`, `e->pred`, `e->lat_us` | Called by the Timer3 ISR only. One filter update, prediction and latency record |
| `void kf_service(void)` | none | nothing | Main-loop side: hands each queued sample, oldest first, to the hook set with `kf_set_hook()`. Call often (and from `delay_set_hook()` during delays) |
| `uint16_t kf_level(void)` | none | filtered level, counts | Smoothed sensor value |
| `int16_t kf_rate_x10(void)` | none | rise rate, counts per second x 10 | Positive while the reading climbs |
| `uint16_t kf_predict_peak(void)` | none | predicted settled value, counts, 0 to 1023 | `level + rate x TAU` with TAU = 1.5 s, treating the sensor as first order. A falling rate predicts no further rise |
| `void kf_stats(kf_stats_t *out)` | `out`: struct to fill | nothing | Latency p50, p99 and max, filter compute time, dropped samples |
| `void kf_stats_clear(void)` | none | nothing | Resets the statistics, for example at the start of each blow |
| `void kf_set_hook(kf_hook_t fn)` | `fn`: called by `kf_service()` for each queued sample, or NULL | nothing | Used for per-sample UART logging. The hook returns 1 when it used the sample, or 0 to leave it queued (for example when the UART buffer is full) |
| `void kf_bench(uint16_t *q15_us10, uint16_t *float_us10)` | two output pointers | nothing | One-time timing of the Q15 update against a float version, in tenths of a µs. Takes about 10 ms |

```c
typedef struct {
    uint32_t n;                            /* samples processed */
    uint16_t lat_p50_us, lat_p99_us, lat_max_us;
    uint16_t cpu_avg_us10, cpu_max_us10;   /* filter update time, tenths of a us */
    uint16_t dropped;                      /* samples lost to a full ring */
} kf_stats_t;
typedef uint8_t (*kf_hook_t)(const sample_t *s);   /* 1 = used, 0 = keep queued */
```

Measured on the demo build: filter update 12 µs, sample-to-filtered latency 24 µs, 0 dropped samples.

### 4.3 Breath conversion: `breath.h`

Integer math only. `BREATH_VC_COUNTS` is the sensor supply expressed in pin counts (775 for 5.00 V through the equal divider); override it with `#define` before including the header if your supply differs.

| Function | Arguments | Returns | Description |
|---|---|---|---|
| `uint16_t breath_ratio_x1000(uint16_t counts, uint16_t base)` | `counts`: reading (usually the peak); `base`: clean-air baseline | Rs/R0 x 1000, clamped to 1 to 9999 | 1000 = clean air. Alcohol lowers Rs, so the ratio falls below 1000 |
| `uint16_t breath_mgl_x1000(uint16_t ratio_x1000)` | ratio from above | breath alcohol in mg/L x 1000, 0 to 2400 | Straight-line interpolation in the calibration table. 0 above the sober floor (ratio 0.900). Capped at 2.4 mg/L |
| `uint16_t breath_bac_x1000(uint16_t mgl_x1000)` | mg/L x 1000 | BAC % x 1000 (80 = 0.080 %) | mg/L x 0.21, the 2100:1 blood-to-breath ratio |
| `uint8_t breath_calibrated(void)` | none | 1 if the table has real points | 0 means only a ratio can be shown |

The calibration table in `breath.c` (`cal_ratio[]`, `cal_mgl[]`) came from squeeze-bottle tests: 1/2 tsp vodka in 500 mL warm water, with plain water and sober breath as controls. To use another MQ-series sensor, replace those two arrays.

### 4.4 Baseline: `signal.h`

| Function | Arguments | Returns | Description |
|---|---|---|---|
| `void signal_init(uint16_t first)` | `first`: first reading | nothing | Starts the baseline at this value |
| `void signal_idle_update(uint16_t flt)` | `flt`: filtered reading | nothing | Call about every 50 ms while idle. Time constant about 1.6 s. Do not call during a blow |
| `uint16_t signal_baseline(void)` | none | baseline, counts | Current clean-air level |
| `uint16_t signal_above(uint16_t v, uint16_t base)` | value and baseline | `v - base`, never below 0 | Rise above baseline |
| `uint16_t signal_score(uint16_t peak, uint16_t base, uint16_t ref)` | peak, baseline, `ref` = rise that scores 100 | 0 to 100 | Relative score |

### 4.5 Display: `tft.h`

ILI9341 in portrait, 240x320, 16-bit RGB565 color. Bit-banged SPI on RB2 (SCK) and RB3 (MOSI), CS on RB4, DC on RB5, RESET on RA4, so no peripheral pin select is needed. There is no frame buffer. Constants: `TFT_WIDTH`, `TFT_HEIGHT`, `TFT_BLACK`, `TFT_WHITE`, `TFT_RED`, `TFT_GREEN`, `TFT_BLUE`, `TFT_YELLOW`, `TFT_CYAN`.

| Function | Arguments | Returns | Description |
|---|---|---|---|
| `void tft_init(void)` | none | nothing | Sets the pins, resets the panel and sends the setup sequence. Blocks about 0.5 s |
| `void tft_set_idle_hook(void (*fn)(void))` | function, or NULL | nothing | Called every 256 pixels during long draws, so the main loop can keep the UART log moving |
| `void tft_fill(uint16_t color)` | RGB565 color | nothing | Fills the whole screen. Blocking (bit-banged, no DMA) |
| `void tft_rect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color)` | position, size in pixels, color | nothing | Filled rectangle, clipped to the screen |
| `void tft_text(uint16_t x, uint16_t y, const char *s, uint8_t scale, uint16_t fg, uint16_t bg)` | position, string, scale (1 = 6x8 px per character), text and background colors | nothing | 5x7 font: upper case, digits, punctuation |

### 4.6 UART log: `uart_log.h`

UART1 at 115200 baud, 8N1, transmit only, on RP6 (pin 15). Call after `sampler_init()`.

| Function | Arguments | Returns | Description |
|---|---|---|---|
| `void uart_log_init(void)` | none | nothing | Maps U1TX to RP6, sets the baud rate, enables the TX interrupt at priority 1 |
| `uint8_t uart_log_str(const char *s)` | null-terminated line | 1 if queued, 0 if dropped | Copies the line into a 1 KB ring and returns at once. A line that does not fit is dropped whole |
| `uint16_t uart_log_dropped(void)` | none | lines dropped since boot | |
| `uint16_t uart_log_room(void)` | none | free bytes in the buffer | Check before queuing a line to avoid a drop |

### 4.7 Buttons: `buttons.h`

| Function | Arguments | Returns | Description |
|---|---|---|---|
| `void buttons_init(void)` | none | nothing | Inputs with internal pull-ups, starts the 1 ms Timer2 tick (priority 4) |
| `uint8_t button_down(uint8_t id)` | `BTN_START` (RB12) or `BTN_RESET` (RB13) | 1 while held | 20 ms debounce |
| `uint16_t button_presses(uint8_t id)` | button id | presses since boot | Compare with a saved value to detect a new press |
| `uint16_t buttons_ms(void)` | none | milliseconds since boot, wraps at 65536 | Use 16-bit subtraction |
| `void delay_ms(uint16_t ms)` | milliseconds | nothing | Blocking wait that keeps calling the hook below |
| `void delay_set_hook(void (*fn)(void))` | function to run while waiting, or NULL | nothing | Brevia passes `kf_service` so logging keeps moving during beeps and jingles |

### 4.8 Buzzer: `buzzer.h`

| Function | Arguments | Returns | Description |
|---|---|---|---|
| `void buzzer_init(void)` | none | nothing | RB14 output, Timer1 interrupt |
| `void buzzer_set(uint16_t hz)` | frequency in Hz, 0 = off | nothing | Square wave on a passive buzzer |

## 5. Basic usage example

The minimum to check the sensor and display: sample the MQ-3 and show the filtered reading and voltage.

```c
#include <xc.h>
#include <stdio.h>
#include "sampler.h"
#include "buttons.h"
#include "tft.h"

int main(void) {
    char line[24];
    CLKDIVbits.RCDIV = 0;          /* 16 MHz */
    sampler_init();                /* first: sets AN0 analog, starts 100 Hz sampling */
    buttons_init();                /* 1 ms tick for delay_ms() */
    tft_init();
    tft_fill(TFT_BLACK);
    while (1) {
        uint16_t c = sampler_filtered();
        sprintf(line, "MQ3 %4u  %4umV", c, sampler_mv(c));
        tft_text(10, 150, line, 2, TFT_WHITE, TFT_BLACK);
        delay_ms(200);             /* blow on the sensor: the count rises */
    }
}
```

## 6. Advanced usage example

A full breath test that calls every public function in the library: a power-on self test of the sampler ring and filter speed, warm-up, baseline, a button press to start, the Kalman filter during the blow with a live bar, the peak predicted at 6 s, conversion to BAC, the result on screen with a beep, and a UART log.

`kf_isr_sample()` is the one function the example does not call by name. The sampler's Timer3 interrupt calls it for every sample, so it runs in every Kalman build, this one included.

```c
#include <xc.h>
#include <stdio.h>
#include "brevia_config.h"   /* BREVIA_KALMAN 1 */
#include "sampler.h"
#include "kalman.h"
#include "signal.h"
#include "breath.h"
#include "tft.h"
#include "uart_log.h"
#include "buttons.h"
#include "buzzer.h"

static char buf[64];

/* Power-on self test: sampler ring, Timer4 timestamps, raw reading, filter speed. */
static void selftest(void) {
    sample_t s;
    uint16_t t0, q15_us10, float_us10;
    uint8_t got;

    delay_set_hook(NULL);           /* nothing else may drain the ring during the test */
    sampler_flush();                /* start from an empty ring */
    t0 = sampler_now();
    delay_ms(100);                  /* about 10 samples arrive at 100 Hz */
    got = sampler_peek(&s);         /* look at the oldest sample without removing it */
    sprintf(buf, "RING %s  %u MS", got ? "OK" : "EMPTY",
            (uint16_t)(sampler_now() - t0) / 250u);   /* 4 us ticks -> ms */
    tft_text(10, 10, buf, 1, TFT_WHITE, TFT_BLACK);
    if (got) sampler_skip();        /* remove the sample we peeked at */
    while (sampler_pop(&s)) { }     /* drain the rest */

    sprintf(buf, "RAW %u = %u MV  LOST %u", sampler_raw(),
            sampler_mv(sampler_raw()), sampler_dropped());
    tft_text(10, 20, buf, 1, TFT_WHITE, TFT_BLACK);

    kf_bench(&q15_us10, &float_us10);   /* Q15 update vs float, tenths of a us */
    sprintf(buf, "KF Q15 %u.%u US  FLOAT %u.%u US", q15_us10 / 10, q15_us10 % 10,
            float_us10 / 10, float_us10 % 10);
    tft_text(10, 30, buf, 1, TFT_WHITE, TFT_BLACK);
    delay_set_hook(kf_service);     /* back to normal: logging runs during delays */
    delay_ms(2000);                 /* time to read the results */
}

static char sbuf[40];
static uint8_t log_sample(const sample_t *s) {   /* one CSV line per 10 ms sample */
    if (uart_log_room() < sizeof(sbuf)) return 0;   /* UART busy: keep the sample queued */
    sprintf(sbuf, "S,%u,%u,%u,%u\r\n", s->raw, s->lvl, s->pred, s->lat_us);
    uart_log_str(sbuf);
    return 1;
}

int main(void) {
    uint16_t base, peak, ratio, bac, t0, presses;
    kf_stats_t st;

    CLKDIVbits.RCDIV = 0;
    sampler_init();                 /* must be first */
    buttons_init();
    buzzer_init();
    uart_log_init();
    tft_init();
    tft_fill(TFT_BLACK);
    delay_set_hook(kf_service);     /* keep logging during delay_ms() */
    kf_set_hook(log_sample);
    tft_set_idle_hook(kf_service);  /* keep logging during long screen draws */
    selftest();

    /* Warm-up: wait until the filtered reading moves 6 counts or less in a 5 s window. */
    tft_text(10, 150, "WARMING UP", 2, TFT_YELLOW, TFT_BLACK);
    for (;;) {
        uint16_t lo = 1023, hi = 0, i;
        for (i = 0; i < 100; i++) {
            uint16_t f = sampler_filtered();
            if (f < lo) lo = f;
            if (f > hi) hi = f;
            delay_ms(50);
        }
        if (hi - lo <= 6) break;
    }
    signal_init(sampler_filtered());

    for (;;) {
        /* READY: track clean air until the button is pressed. */
        tft_fill(TFT_BLACK);
        tft_text(10, 150, "PRESS START", 2, TFT_GREEN, TFT_BLACK);
        presses = button_presses(BTN_START);
        while (button_presses(BTN_START) == presses) {
            signal_idle_update(sampler_filtered());
            kf_service();
            delay_ms(50);
        }
        base = signal_baseline();

        /* BLOW: the ISR filters every sample; the main loop tracks the peak and logs. */
        kf_reset(base);
        kf_stats_clear();
        buzzer_set(2000); delay_ms(300); buzzer_set(0);
        tft_text(10, 150, "BLOW NOW   ", 2, TFT_WHITE, TFT_BLACK);
        peak = base;
        t0 = buttons_ms();
        while ((uint16_t)(buttons_ms() - t0) < 6000) {
            uint16_t lvl, score;
            kf_service();
            lvl = kf_level();
            if (lvl > peak) peak = lvl;
            /* Live bar: rise above baseline scored 0-100, where 300 counts = 100. */
            score = signal_score(lvl, base, 300);
            tft_rect(20, 200, 2 * score, 20, TFT_CYAN);
            tft_rect(20 + 2 * score, 200, 200 - 2 * score, 20, TFT_BLACK);
            sprintf(buf, "RISE %4u  RATE %5d", signal_above(lvl, base), kf_rate_x10());
            tft_text(20, 230, buf, 1, TFT_WHITE, TFT_BLACK);
            if (button_down(BTN_RESET)) break;   /* hold RESET to end the blow early */
        }
        if (kf_predict_peak() > peak) peak = kf_predict_peak();

        /* RESULT: counts -> Rs/R0 -> mg/L -> BAC. */
        ratio = breath_ratio_x1000(peak, base);
        bac   = breath_bac_x1000(breath_mgl_x1000(ratio));
        if (breath_calibrated())
            sprintf(buf, "BAC %u.%03u", bac / 1000, bac % 1000);
        else                                    /* no calibration table: show the ratio */
            sprintf(buf, "RS/R0 %u.%03u", ratio / 1000, ratio % 1000);
        tft_fill(bac >= 80 ? TFT_RED : TFT_GREEN);
        tft_text(10, 150, buf, 3, TFT_BLACK, bac >= 80 ? TFT_RED : TFT_GREEN);
        buzzer_set(bac >= 80 ? 800 : 2600); delay_ms(400); buzzer_set(0);

        /* Log the blow summary and latency stats. */
        kf_stats(&st);
        sprintf(buf, "P,%u,%u,%u\r\nL,%u,%u,%u,%u,%u\r\n", base, peak, bac,
                st.lat_p50_us, st.lat_p99_us, st.lat_max_us, st.dropped,
                uart_log_dropped());
        uart_log_str(buf);

        presses = button_presses(BTN_START);
        while (button_presses(BTN_START) == presses) kf_service();
    }
}
```

The full Brevia application in `main.c` adds the CLEARING and TOO WEAK states, the live trace, four result categories with jingles, and the history of the last three results.

## 7. Files

| File | Contents |
|---|---|
| `main.c` | Application: state machine, screens, result categories |
| `sampler.c/.h` | ADC sampling ISR, moving average, ring buffer |
| `kalman.c/.h` | Q15 Kalman filter, peak prediction, latency stats |
| `breath.c/.h` | Rs/R0, calibration table, BAC |
| `signal.c/.h` | Baseline |
| `tft.c/.h` | ILI9341 driver |
| `uart_log.c/.h` | Non-blocking UART |
| `buttons.c/.h`, `buzzer.c/.h` | Input, 1 ms tick, tones |
| `brevia_config.h` | Build switches |
| `calibration/serial_log.py`, `analyze.py`, `kalman_report.py` | Laptop logging and analysis |
