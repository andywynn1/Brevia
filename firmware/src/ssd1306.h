#ifndef SSD1306_H
#define SSD1306_H
#include <stdint.h>

/* 8-bit write addresses: 7-bit address shifted left by 1. */
#define OLED_A 0x78   /* 0x3C, default. Text display. */
#define OLED_B 0x7A   /* 0x3D, needs the address resistor moved on the back of the module. */

void ssd1306_cmd(uint8_t addr, uint8_t cmd);
void ssd1306_init(uint8_t addr);
void ssd1306_clear(uint8_t addr);
void ssd1306_print(uint8_t addr, uint8_t col, uint8_t page, const char *s);  /* col 0-127 (pixels), page 0-7 (rows of 8 pixels) */
uint8_t ssd1306_present(uint8_t addr);   /* 1 if a display answers at addr */

#endif
