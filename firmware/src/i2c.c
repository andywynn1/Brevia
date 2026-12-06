#include <xc.h>
#include "i2c.h"

#define I2C_BRG 157   /* FCY 16 MHz, 100 kHz, same value as the lab library */

void i2c_init(void) {
    I2C1CONbits.I2CEN = 0;
    I2C1BRG = I2C_BRG;
    _MI2C1IF = 0;
    I2C1CONbits.I2CEN = 1;
}

void i2c_start(void) {
    I2C1CONbits.SEN = 1;
    while (I2C1CONbits.SEN);
}

void i2c_stop(void) {
    I2C1CONbits.PEN = 1;
    while (I2C1CONbits.PEN);
}

uint8_t i2c_write(uint8_t byte) {
    _MI2C1IF = 0;
    I2C1TRN = byte;
    while (!_MI2C1IF);      /* flag sets after the 9th clock (ACK slot) */
    _MI2C1IF = 0;
    return I2C1STATbits.ACKSTAT;
}
