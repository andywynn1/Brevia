#include <xc.h>
#include "i2c.h"

#define I2C_BRG      317      /* FCY 16 MHz, about 50 kHz. 157 is 100 kHz (lab library value). Slower while debugging. */
#define I2C_TIMEOUT  30000u   /* loop passes, about 10 ms. One byte takes about 0.2 ms. */

volatile uint16_t i2c_errors;

/* ---- I2C1: SCL on RB8, SDA on RB9 ---- */
static void recover1(void) {
    i2c_errors++;
    I2C1CONbits.I2CEN = 0;
    I2C1STATbits.BCL = 0;
    I2C1STATbits.IWCOL = 0;
    _MI2C1IF = 0;
    I2C1CONbits.I2CEN = 1;
}

/* A display left mid-byte can hold SDA low. Clock SCL 9 times with the module off, then send a STOP. */
static void clear1(void) {
    uint8_t i;
    volatile uint8_t d;
    LATBbits.LATB8 = 0;
    LATBbits.LATB9 = 0;
    TRISBbits.TRISB8 = 1;
    TRISBbits.TRISB9 = 1;
    for (i = 0; i < 9; i++) {
        TRISBbits.TRISB8 = 0; for (d = 0; d < 40; d++);
        TRISBbits.TRISB8 = 1; for (d = 0; d < 40; d++);
    }
    TRISBbits.TRISB9 = 0; for (d = 0; d < 40; d++);
    TRISBbits.TRISB8 = 1; for (d = 0; d < 40; d++);
    TRISBbits.TRISB9 = 1; for (d = 0; d < 40; d++);
}

static void init1(void) {
    I2C1CONbits.I2CEN = 0;
    clear1();
    I2C1BRG = I2C_BRG;
    _MI2C1IF = 0;
    I2C1CONbits.I2CEN = 1;
}

static void start1(void) {
    uint16_t t = I2C_TIMEOUT;
    I2C1CONbits.SEN = 1;
    while (I2C1CONbits.SEN && --t);
    if (t == 0 || I2C1STATbits.BCL) recover1();
}

static void stop1(void) {
    uint16_t t = I2C_TIMEOUT;
    I2C1CONbits.PEN = 1;
    while (I2C1CONbits.PEN && --t);
    if (t == 0 || I2C1STATbits.BCL) recover1();
}

static uint8_t write1(uint8_t byte) {
    uint16_t t = I2C_TIMEOUT;
    _MI2C1IF = 0;
    I2C1TRN = byte;
    while (!_MI2C1IF && --t);
    _MI2C1IF = 0;
    if (t == 0 || I2C1STATbits.BCL) {
        recover1();
        return 1;
    }
    return I2C1STATbits.ACKSTAT;
}

/* ---- I2C2: SCL on RB3, SDA on RB2 ---- */
static void recover2(void) {
    i2c_errors++;
    I2C2CONbits.I2CEN = 0;
    I2C2STATbits.BCL = 0;
    I2C2STATbits.IWCOL = 0;
    _MI2C2IF = 0;
    I2C2CONbits.I2CEN = 1;
}

/* A display left mid-byte can hold SDA low. Clock SCL 9 times with the module off, then send a STOP. */
static void clear2(void) {
    uint8_t i;
    volatile uint8_t d;
    LATBbits.LATB3 = 0;
    LATBbits.LATB2 = 0;
    TRISBbits.TRISB3 = 1;
    TRISBbits.TRISB2 = 1;
    for (i = 0; i < 9; i++) {
        TRISBbits.TRISB3 = 0; for (d = 0; d < 40; d++);
        TRISBbits.TRISB3 = 1; for (d = 0; d < 40; d++);
    }
    TRISBbits.TRISB2 = 0; for (d = 0; d < 40; d++);
    TRISBbits.TRISB3 = 1; for (d = 0; d < 40; d++);
    TRISBbits.TRISB2 = 1; for (d = 0; d < 40; d++);
}

static void init2(void) {
    I2C2CONbits.I2CEN = 0;
    clear2();
    I2C2BRG = I2C_BRG;
    _MI2C2IF = 0;
    I2C2CONbits.I2CEN = 1;
}

static void start2(void) {
    uint16_t t = I2C_TIMEOUT;
    I2C2CONbits.SEN = 1;
    while (I2C2CONbits.SEN && --t);
    if (t == 0 || I2C2STATbits.BCL) recover2();
}

static void stop2(void) {
    uint16_t t = I2C_TIMEOUT;
    I2C2CONbits.PEN = 1;
    while (I2C2CONbits.PEN && --t);
    if (t == 0 || I2C2STATbits.BCL) recover2();
}

static uint8_t write2(uint8_t byte) {
    uint16_t t = I2C_TIMEOUT;
    _MI2C2IF = 0;
    I2C2TRN = byte;
    while (!_MI2C2IF && --t);
    _MI2C2IF = 0;
    if (t == 0 || I2C2STATbits.BCL) {
        recover2();
        return 1;
    }
    return I2C2STATbits.ACKSTAT;
}

void i2c_init(void)                    { init1(); init2(); }
void i2c_start(uint8_t bus)            { if (bus) start2(); else start1(); }
void i2c_stop(uint8_t bus)             { if (bus) stop2();  else stop1(); }
uint8_t i2c_write(uint8_t bus, uint8_t byte) { return bus ? write2(byte) : write1(byte); }
