#ifndef SSD1306_H
#define SSD1306_H
#include <stdint.h>

/* Display handles. The value is also the I2C bus number: A is on I2C1, B is on I2C2.
   Both modules stay at their stock address (0x3C), so no resistor needs moving. */
#define OLED_A 0
#define OLED_B 1
#define OLED_I2C_ADDR 0x78   /* 0x3C as an 8-bit write address */

void ssd1306_init(uint8_t addr);      /* power-up wait, then the full setup sequence */
void ssd1306_refresh(uint8_t addr);   /* re-sends the setup without turning the display off */
void ssd1306_clear(uint8_t addr);
void ssd1306_print(uint8_t addr, uint8_t col, uint8_t page, const char *s);   /* col 0-127 (pixels), page 0-7 */
void ssd1306_line(uint8_t addr, uint8_t page, const char *s);   /* text from column 0, rest of the row blanked */
uint8_t ssd1306_present(uint8_t addr);   /* 1 if a display answers at addr */

#endif
