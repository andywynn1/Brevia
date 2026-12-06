# Hardware bring-up test

Firmware: `firmware/src/main.c` plus `i2c.c`, `ssd1306.c`, `buttons.c`, `buzzer.c`.

## Wiring

Pin numbers are for the 28-pin DIP. Confirm them against the datasheet pinout.

| Signal | PIC pin | Notes |
|---|---|---|
| MQ-3 AO to AN0 | RA0, pin 2 | 10k from AO to the AN0 node, 10k from the node to GND, 100 nF from the node to GND |
| I2C SCL | RB8, pin 17 | shared by both OLEDs, 10k pull-up to 3.3 V |
| I2C SDA | RB9, pin 18 | shared by both OLEDs, 10k pull-up to 3.3 V |
| Start button | RB12, pin 23 | other corner of the switch to GND, internal pull-up |
| Reset button | RB13, pin 24 | other corner of the switch to GND, internal pull-up |
| Buzzer (passive) | RB14, pin 25 | through 1k to buzzer +, buzzer - to GND |

OLED A stays at 0x3C. OLED B needs the address resistor moved on the back of the module so it answers at 0x3D.

## What each test looks like

1. Sensor: OLED A shows `SENSOR OK`, a raw count, millivolts at the PIC pin, and a peak. Unplugging AO shows `NO SENSOR`.
2. Displays: A and B show different text. If B is missing, A shows `NO OLED B AT 0X3D`.
3. Buttons: OLED B counts presses and shows UP or DOWN for each button.
4. Buzzer: one beep at boot, 2 kHz while Start is held, 1 kHz while Reset is held.
