#include <xc.h>
#include "i2c.h"

#define FCY  16000000UL   /* match your lab clock */
#define FSCL 100000UL

void i2c_init(void) {
    I2C1BRG = (FCY / FSCL) - (FCY / 10000000UL) - 1;
    I2C1CONbits.I2CEN = 1;
}

static void i2c_idle(void) {
    while ((I2C1CON & 0x1F) || I2C1STATbits.TRSTAT);
}

void i2c_start(void) {
    i2c_idle();
    I2C1CONbits.SEN = 1;
    while (I2C1CONbits.SEN);
}

void i2c_stop(void) {
    i2c_idle();
    I2C1CONbits.PEN = 1;
    while (I2C1CONbits.PEN);
}

uint8_t i2c_write(uint8_t byte) {
    I2C1TRN = byte;
    while (I2C1STATbits.TRSTAT);
    return I2C1STATbits.ACKSTAT;
}
