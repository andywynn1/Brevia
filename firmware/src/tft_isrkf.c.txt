/* ILI9341 SPI driver. SPI1 on remappable pins, 8 MHz, mode 0. No frame buffer (the chip has 8 KB of RAM). */
#define FCY 16000000UL
#include <xc.h>
#include <libpic30.h>
#include "tft.h"

/* 1 = bit-banged SPI on RB2 (SCK) and RB3 (MOSI), no peripheral or pin remapping. 0 = hardware SPI1. */
#define TFT_BITBANG 1

#define DELAY_MS(ms) __delay32((unsigned long)(ms) * 16000UL)

/* Dec 9 rewire: all display pins on the left side of the PIC (pins 6, 7, 11, 12, 14). Old version: tft_rightpins.c.txt */
#define TFT_CS   LATBbits.LATB4     /* pin 11 */
#define TFT_DC   LATBbits.LATB5     /* pin 14 */
#define TFT_RST  LATAbits.LATA4     /* pin 12 */
#define TFT_SDI  LATBbits.LATB3
#define TFT_SCK  LATBbits.LATB2

static const uint8_t font[][5] = {
    {0x00,0x00,0x00,0x00,0x00}, {0x00,0x00,0x5F,0x00,0x00}, {0x00,0x07,0x00,0x07,0x00}, {0x14,0x7F,0x14,0x7F,0x14},
    {0x24,0x2A,0x7F,0x2A,0x12}, {0x23,0x13,0x08,0x64,0x62}, {0x36,0x49,0x55,0x22,0x50}, {0x00,0x05,0x03,0x00,0x00},
    {0x00,0x1C,0x22,0x41,0x00}, {0x00,0x41,0x22,0x1C,0x00}, {0x14,0x08,0x3E,0x08,0x14}, {0x08,0x08,0x3E,0x08,0x08},
    {0x00,0x50,0x30,0x00,0x00}, {0x08,0x08,0x08,0x08,0x08}, {0x00,0x60,0x60,0x00,0x00}, {0x20,0x10,0x08,0x04,0x02},
    {0x3E,0x51,0x49,0x45,0x3E}, {0x00,0x42,0x7F,0x40,0x00}, {0x42,0x61,0x51,0x49,0x46}, {0x21,0x41,0x45,0x4B,0x31},
    {0x18,0x14,0x12,0x7F,0x10}, {0x27,0x45,0x45,0x45,0x39}, {0x3C,0x4A,0x49,0x49,0x30}, {0x01,0x71,0x09,0x05,0x03},
    {0x36,0x49,0x49,0x49,0x36}, {0x06,0x49,0x49,0x29,0x1E}, {0x00,0x36,0x36,0x00,0x00}, {0x00,0x56,0x36,0x00,0x00},
    {0x08,0x14,0x22,0x41,0x00}, {0x14,0x14,0x14,0x14,0x14}, {0x00,0x41,0x22,0x14,0x08}, {0x02,0x01,0x51,0x09,0x06},
    {0x32,0x49,0x79,0x41,0x3E}, {0x7E,0x11,0x11,0x11,0x7E}, {0x7F,0x49,0x49,0x49,0x36}, {0x3E,0x41,0x41,0x41,0x22},
    {0x7F,0x41,0x41,0x22,0x1C}, {0x7F,0x49,0x49,0x49,0x41}, {0x7F,0x09,0x09,0x09,0x01}, {0x3E,0x41,0x49,0x49,0x7A},
    {0x7F,0x08,0x08,0x08,0x7F}, {0x00,0x41,0x7F,0x41,0x00}, {0x20,0x40,0x41,0x3F,0x01}, {0x7F,0x08,0x14,0x22,0x41},
    {0x7F,0x40,0x40,0x40,0x40}, {0x7F,0x02,0x0C,0x02,0x7F}, {0x7F,0x04,0x08,0x10,0x7F}, {0x3E,0x41,0x41,0x41,0x3E},
    {0x7F,0x09,0x09,0x09,0x06}, {0x3E,0x41,0x51,0x21,0x5E}, {0x7F,0x09,0x19,0x29,0x46}, {0x46,0x49,0x49,0x49,0x31},
    {0x01,0x01,0x7F,0x01,0x01}, {0x3F,0x40,0x40,0x40,0x3F}, {0x1F,0x20,0x40,0x20,0x1F}, {0x3F,0x40,0x38,0x40,0x3F},
    {0x63,0x14,0x08,0x14,0x63}, {0x07,0x08,0x70,0x08,0x07}, {0x61,0x51,0x49,0x45,0x43}
};

#if TFT_BITBANG
static void spi_tx(uint8_t b) {
    uint8_t i;
    for (i = 0; i < 8; i++) {
        TFT_SDI = (b & 0x80) ? 1 : 0;   /* data first, then a rising clock edge: SPI mode 0 */
        TFT_SCK = 1;
        b <<= 1;
        TFT_SCK = 0;
    }
}
#else
static void spi_tx(uint8_t b) {
    uint16_t t = 60000u;           /* bounded waits, so a stuck SPI module cannot freeze the program */
    while (SPI1STATbits.SPITBF && --t);
    SPI1BUF = b;
    t = 60000u;
    while (!SPI1STATbits.SPIRBF && --t);
    (void)SPI1BUF;                 /* read to clear the receive flag */
}
#endif

static void tft_cmd(uint8_t c) {
    TFT_DC = 0;
    TFT_CS = 0;
    spi_tx(c);
    TFT_CS = 1;
}

static void tft_cmd_args(uint8_t c, const uint8_t *a, uint8_t n) {
    uint8_t i;
    tft_cmd(c);
    TFT_DC = 1;
    TFT_CS = 0;
    for (i = 0; i < n; i++) spi_tx(a[i]);
    TFT_CS = 1;
}

/* Sets the write window and starts a memory write. Pixel bytes follow with DC high and CS low. */
static void tft_window(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1) {
    uint8_t a[4];
    a[0] = x0 >> 8; a[1] = x0 & 0xFF; a[2] = x1 >> 8; a[3] = x1 & 0xFF;
    tft_cmd_args(0x2A, a, 4);
    a[0] = y0 >> 8; a[1] = y0 & 0xFF; a[2] = y1 >> 8; a[3] = y1 & 0xFF;
    tft_cmd_args(0x2B, a, 4);
    tft_cmd(0x2C);
    TFT_DC = 1;
    TFT_CS = 0;
}

static void send_config(void);
static void (*idle_hook)(void);
void tft_set_idle_hook(void (*fn)(void)) { idle_hook = fn; }

static void px(uint16_t color) {
    spi_tx(color >> 8);
    spi_tx(color & 0xFF);
}

void tft_init(void) {
    TRISBbits.TRISB4 = 0;    /* CS, pin 11 */
    TRISBbits.TRISB5 = 0;    /* DC, pin 14 */
    TRISAbits.TRISA4 = 0;    /* RESET, pin 12 */
    TRISBbits.TRISB3 = 0;    /* SDI (MOSI) */
    TRISBbits.TRISB2 = 0;    /* SCK */
    TFT_CS = 1;
    TFT_DC = 1;
    TFT_RST = 1;

#if TFT_BITBANG
    TFT_SCK = 0;                               /* SCK idles low */
    TFT_SDI = 0;
#else
    /* Peripheral pin select: RP2 = SCK1OUT (function 8), RP3 = SDO1 (function 7). */
    __builtin_write_OSCCONL(OSCCON & 0xBF);   /* unlock */
    RPOR1bits.RP2R = 8;
    RPOR1bits.RP3R = 7;
    __builtin_write_OSCCONL(OSCCON | 0x40);   /* lock */

    SPI1STAT = 0;
    SPI1CON1 = 0x013B;   /* master, mode 0 (CKE=1, CKP=0), 8 bit, primary 1:1, secondary 2:1 = 8 MHz */
    SPI1CON2 = 0;
    SPI1STATbits.SPIEN = 1;
#endif

    DELAY_MS(300);                  /* Dec 11: let the panel's 5 V and its regulator settle after a cold plug-in */
    TFT_RST = 1; DELAY_MS(5);
    TFT_RST = 0; DELAY_MS(50);      /* was 20 */
    TFT_RST = 1; DELAY_MS(150);

    tft_cmd(0x01); DELAY_MS(150);   /* software reset */
    send_config();
    tft_cmd(0x11); DELAY_MS(150);   /* sleep out */
    tft_cmd(0x29); DELAY_MS(30);    /* display on */
}

static void send_config(void) {
    {
        static const uint8_t a_ef[] = {0x03, 0x80, 0x02};
        static const uint8_t a_cf[] = {0x00, 0xC1, 0x30};
        static const uint8_t a_ed[] = {0x64, 0x03, 0x12, 0x81};
        static const uint8_t a_e8[] = {0x85, 0x00, 0x78};
        static const uint8_t a_cb[] = {0x39, 0x2C, 0x00, 0x34, 0x02};
        static const uint8_t a_f7[] = {0x20};
        static const uint8_t a_ea[] = {0x00, 0x00};
        static const uint8_t a_c0[] = {0x23};
        static const uint8_t a_c1[] = {0x10};
        static const uint8_t a_c5[] = {0x3E, 0x28};
        static const uint8_t a_c7[] = {0x86};
        static const uint8_t a_36[] = {0x88};              /* portrait rotated 180 deg (MY + BGR). 0x48 was the old upside-down orientation */
        static const uint8_t a_37[] = {0x00};
        static const uint8_t a_3a[] = {0x55};              /* 16 bits per pixel */
        static const uint8_t a_b1[] = {0x00, 0x18};
        static const uint8_t a_b6[] = {0x08, 0x82, 0x27};
        static const uint8_t a_f2[] = {0x00};
        static const uint8_t a_26[] = {0x01};
        static const uint8_t a_e0[] = {0x0F,0x31,0x2B,0x0C,0x0E,0x08,0x4E,0xF1,0x37,0x07,0x10,0x03,0x0E,0x09,0x00};
        static const uint8_t a_e1[] = {0x00,0x0E,0x14,0x03,0x11,0x07,0x31,0xC1,0x48,0x08,0x0F,0x0C,0x31,0x36,0x0F};
        tft_cmd_args(0xEF, a_ef, 3);
        tft_cmd_args(0xCF, a_cf, 3);
        tft_cmd_args(0xED, a_ed, 4);
        tft_cmd_args(0xE8, a_e8, 3);
        tft_cmd_args(0xCB, a_cb, 5);
        tft_cmd_args(0xF7, a_f7, 1);
        tft_cmd_args(0xEA, a_ea, 2);
        tft_cmd_args(0xC0, a_c0, 1);
        tft_cmd_args(0xC1, a_c1, 1);
        tft_cmd_args(0xC5, a_c5, 2);
        tft_cmd_args(0xC7, a_c7, 1);
        tft_cmd_args(0x36, a_36, 1);
        tft_cmd_args(0x37, a_37, 1);
        tft_cmd_args(0x3A, a_3a, 1);
        tft_cmd_args(0xB1, a_b1, 2);
        tft_cmd_args(0xB6, a_b6, 3);
        tft_cmd_args(0xF2, a_f2, 1);
        tft_cmd_args(0x26, a_26, 1);
        tft_cmd_args(0xE0, a_e0, 15);
        tft_cmd_args(0xE1, a_e1, 15);
    }
}

void tft_rect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color) {
    uint32_t n;
    if (x >= TFT_WIDTH || y >= TFT_HEIGHT || w == 0 || h == 0) return;
    if (x + w > TFT_WIDTH)  w = TFT_WIDTH - x;
    if (y + h > TFT_HEIGHT) h = TFT_HEIGHT - y;
    tft_window(x, y, x + w - 1, y + h - 1);
    for (n = (uint32_t)w * h; n > 0; n--) {
        px(color);
        if (((uint8_t)n == 0) && idle_hook) idle_hook();   /* no SPI pins touched: safe mid-transfer */
    }
    TFT_CS = 1;
}

void tft_fill(uint16_t color) {
    tft_rect(0, 0, TFT_WIDTH, TFT_HEIGHT, color);
}

void tft_text(uint16_t x, uint16_t y, const char *s, uint8_t scale, uint16_t fg, uint16_t bg) {
    uint8_t row, col, sy, sx;
    char c;
    const uint8_t *g;
    if (scale == 0) scale = 1;
    while (*s && (x + 6u * scale) <= TFT_WIDTH && (y + 8u * scale) <= TFT_HEIGHT) {
        c = *s++;
        if (c >= 'a' && c <= 'z') c -= 32;
        if (c < 0x20 || c > 0x5A) c = 0x20;
        g = font[c - 0x20];
        tft_window(x, y, x + 6 * scale - 1, y + 8 * scale - 1);
        for (row = 0; row < 8; row++) {
            for (sy = 0; sy < scale; sy++) {
                for (col = 0; col < 6; col++) {
                    uint16_t color = (col < 5 && row < 7 && ((g[col] >> row) & 1)) ? fg : bg;
                    for (sx = 0; sx < scale; sx++) px(color);
                }
            }
        }
        TFT_CS = 1;
        if (idle_hook) idle_hook();
        x += 6 * scale;
    }
}
