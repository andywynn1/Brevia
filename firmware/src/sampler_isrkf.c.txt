/* ADC sampler: Timer3 interrupt at 100 Hz, 10-bit ADC on AN0, 8-sample moving average in C.
 * With BREVIA_KALMAN, every raw sample is also pushed into a ring buffer with its ISR-entry timestamp. */
#include <xc.h>
#include "sampler.h"
#include "kalman.h"

#define FILT_N 8                /* power of two */

static volatile uint16_t raw_last;
static volatile uint16_t flt_last;
static uint16_t ring[FILT_N];
static uint16_t sum;
static uint8_t  idx;

#if BREVIA_KALMAN
static sample_t q[SAMPLER_RING];
static volatile uint8_t q_head;     /* written only by the ISR */
static volatile uint8_t q_tail;     /* written only by the main loop */
static volatile uint16_t q_drop;
#endif

/* One conversion. Same sequence as the earlier bring-up code: sampling starts, the ADC converts by itself, DONE is cleared after. */
static uint16_t adc_read(void) {
    AD1CON1bits.SAMP = 1;           /* start sampling */
    while (!AD1CON1bits.DONE);      /* wait for the conversion */
    AD1CON1bits.DONE = 0;           /* DONE stays 1 until cleared, so the next read would return stale data */
    return ADC1BUF0;
}

void sampler_init(void) {
    uint8_t i;
    uint16_t r;

    AD1PCFG = 0xFFFE;    /* AN0 analog, every other pin digital */
    AD1CON1 = 0x00E0;    /* SSRC = 111: conversion starts automatically after sampling */
    AD1CON2 = 0;         /* reference = AVDD/AVSS, one sample per conversion */
    AD1CON3 = 0x1F02;    /* sample time 31 TAD, TAD = 3 Tcy */
    AD1CHS  = 0;         /* input = AN0 */
    AD1CSSL = 0;         /* no scanning */
    AD1CON1bits.ADON = 1;

    r = adc_read();                     /* prime the average so it does not start from zero */
    for (i = 0; i < FILT_N; i++) ring[i] = r;
    sum = (uint16_t)(r * FILT_N);
    raw_last = r;
    flt_last = r;

#if BREVIA_KALMAN
    T4CON = 0x0020;                     /* Timer4 free-running, prescale 1:64: 16 MHz / 64 = 250 kHz, 4 us per tick */
    TMR4 = 0;
    PR4 = 0xFFFF;
    T4CONbits.TON = 1;
#endif

    T3CON = 0x0030;                     /* prescale 1:256, timer off. 16 MHz / 256 = 62.5 kHz */
    TMR3 = 0;
    PR3 = 624;                          /* 625 counts = 10 ms = 100 Hz */
    IPC2bits.T3IP = 5;
    IFS0bits.T3IF = 0;
    IEC0bits.T3IE = 1;
    T3CONbits.TON = 1;
}

void __attribute__((interrupt, no_auto_psv)) _T3Interrupt(void) {
    uint16_t r;
#if BREVIA_KALMAN
    uint16_t t0 = TMR4;                 /* timestamp at ISR entry */
#endif
    IFS0bits.T3IF = 0;
    r = adc_read();
    sum = (uint16_t)(sum + r - ring[idx]);
    ring[idx] = r;
    idx = (uint8_t)((idx + 1) & (FILT_N - 1));
    raw_last = r;
    flt_last = (uint16_t)(sum / FILT_N);
#if BREVIA_KALMAN
    {
        sample_t e;
        uint8_t next = (uint8_t)((q_head + 1) & (SAMPLER_RING - 1));
        e.raw = r;
        e.flt = (uint16_t)(sum / FILT_N);
        e.t_isr = t0;
        kf_isr_sample(&e);              /* filter + prediction on every sample, here, about 10 us */
        if (next == q_tail) {
            q_drop++;                   /* log queue full: drop this log entry, the filter already has it */
        } else {
            q[q_head] = e;
            q_head = next;              /* publish after the entry is written; 8-bit store is atomic */
        }
    }
#endif
}

uint16_t sampler_raw(void)      { return raw_last; }
uint16_t sampler_filtered(void) { return flt_last; }
uint16_t sampler_mv(uint16_t raw) { return (uint16_t)(((uint32_t)raw * 3300UL) / 1023UL); }

#if BREVIA_KALMAN
uint8_t sampler_pop(sample_t *out) {
    uint8_t t = q_tail;
    if (t == q_head) return 0;
    *out = q[t];
    q_tail = (uint8_t)((t + 1) & (SAMPLER_RING - 1));
    return 1;
}
uint8_t sampler_peek(sample_t *out) {
    uint8_t t = q_tail;
    if (t == q_head) return 0;
    *out = q[t];
    return 1;
}
void sampler_skip(void) {
    uint8_t t = q_tail;
    if (t != q_head) q_tail = (uint8_t)((t + 1) & (SAMPLER_RING - 1));
}
void sampler_flush(void) { q_tail = q_head; }
uint16_t sampler_dropped(void) { return q_drop; }
uint16_t sampler_now(void) { return TMR4; }
#endif
