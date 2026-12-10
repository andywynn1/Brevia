# Hardware bring-up test

Firmware: `firmware/src/main.c` plus `i2c.c`, `ssd1306.c`, `buttons.c`, `buzzer.c`.

## Wiring

Pin numbers are for the 28-pin DIP. Confirm them against the datasheet pinout.

| Signal | PIC pin | Notes |
|---|---|---|
| MQ-3 AO to AN0 | RA0, pin 2 | 10k from AO to the AN0 node, 10k from the node to GND, 100 nF from the node to GND |
| I2C1 SCL | RB8, pin 17 | OLED A only |
| I2C1 SDA | RB9, pin 18 | OLED A only |
| I2C2 SDA | RB2, pin 6 | OLED B only |
| I2C2 SCL | RB3, pin 7 | OLED B only |
| Start button | RB12, pin 23 | other corner of the switch to GND, internal pull-up |
| Reset button | RB13, pin 24 | other corner of the switch to GND, internal pull-up |
| Buzzer (passive) | RB14, pin 25 | through 1k to buzzer +, buzzer - to GND |

Both OLEDs stay at 0x3C. OLED A is on I2C1 and OLED B is on I2C2, so no address change is needed.

## What each test looks like

1. Sensor: OLED A shows `SENSOR OK`, a raw count, millivolts at the PIC pin, and a peak. Unplugging AO shows `NO SENSOR`.
2. Displays: A and B show different text. If B is missing, A shows `NO OLED B I2C2`.
3. Buttons: OLED B counts presses and shows UP or DOWN for each button.
4. Buzzer: one beep at boot, 2 kHz while Start is held, 1 kHz while Reset is held.
