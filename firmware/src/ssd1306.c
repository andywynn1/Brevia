#include <xc.h>
#include "i2c.h"
#include "ssd1306.h"

#define OLED_ADDR 0x78   /* 0x3C << 1, write. Try 0x7A if nothing answers. */

void ssd1306_cmd(uint8_t cmd) {
    i2c_start();
    i2c_write(OLED_ADDR);
    i2c_write(0x00);       /* control byte: command */
    i2c_write(cmd);
    i2c_stop();
}

void ssd1306_init(void) {
    static const uint8_t seq[] = {
        0xAE, 0xD5, 0x80, 0xA8, 0x3F, 0xD3, 0x00, 0x40,
        0x8D, 0x14, 0x20, 0x00, 0xA1, 0xC8, 0xDA, 0x12,
        0x81, 0xCF, 0xD9, 0xF1, 0xDB, 0x40, 0xA4, 0xA6, 0xAF
    };
    uint8_t i;
    for (volatile uint32_t d = 0; d < 400000UL; d++);   /* power-up wait */
    for (i = 0; i < sizeof(seq); i++) {
        ssd1306_cmd(seq[i]);
    }
}
