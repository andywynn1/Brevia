#include <xc.h>
#include "i2c.h"
#include "ssd1306.h"

/* Paste the configuration-bit pragmas from your working lab project here. */

int main(void) {
    AD1PCFG = 0xFFFF;      /* all pins digital for this test */
    i2c_init();
    ssd1306_init();
    ssd1306_cmd(0xA5);     /* every pixel on, ignores RAM */
    while (1);
    return 0;
}
