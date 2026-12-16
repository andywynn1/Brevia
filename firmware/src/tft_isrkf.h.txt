#ifndef TFT_DRIVER_H
#define TFT_DRIVER_H
#include <stdint.h>

/* ILI9341 240x320 SPI display, portrait.
 * Wiring (module pin -> PIC pin), module header read right to left:
 *   VCC   -> 5 V (module regulator)
 *   GND   -> GND
 *   CS    -> RB4  (pin 11)
 *   RESET -> RA4  (pin 12)
 *   DC    -> RB5  (pin 14)
 *   SDI   -> RB3  (pin 7)   MOSI
 *   SCK   -> RB2  (pin 6)
 *   LED   -> 5 V            backlight
 *   SDO (MISO) and the T_* touch pins stay unconnected.
 * RB6 and RB7 are left free for the CP2102 UART. */
#define TFT_WIDTH   240
#define TFT_HEIGHT  320

#define TFT_BLACK   0x0000
#define TFT_WHITE   0xFFFF
#define TFT_RED     0xF800
#define TFT_GREEN   0x07E0
#define TFT_BLUE    0x001F
#define TFT_YELLOW  0xFFE0
#define TFT_CYAN    0x07FF

void tft_init(void);
void tft_set_idle_hook(void (*fn)(void));   /* called every 256 pixels during long draws (main.c keeps the UART log moving) */
void tft_fill(uint16_t color);
void tft_rect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color);
/* 5x7 font, upper case, digits and punctuation. scale 1 = 6x8 pixels per character. */
void tft_text(uint16_t x, uint16_t y, const char *s, uint8_t scale, uint16_t fg, uint16_t bg);

#endif
