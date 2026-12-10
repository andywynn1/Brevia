#ifndef I2C_H
#define I2C_H
#include <stdint.h>

/* bus 0 = I2C1 (SCL1 RB8 pin 17, SDA1 RB9 pin 18), bus 1 = I2C2 (SCL2 RB3 pin 7, SDA2 RB2 pin 6) */
extern volatile uint16_t i2c_errors;   /* counts timeouts and bus collisions, watch it in the debugger */

void i2c_init(void);                    /* initializes both buses */
void i2c_start(uint8_t bus);
void i2c_stop(uint8_t bus);
uint8_t i2c_write(uint8_t bus, uint8_t byte);   /* returns ACKSTAT: 0 means the device acknowledged, 1 means NACK or timeout */

#endif
