# Brevia hardware status

Last updated Dec 6, 2026. This is how the breadboard is wired and what has been tested.

## Summary

The PIC24FJ64GA002 runs at FCY = 16 MHz from the internal oscillator with the PLL. The display is an ILI9341 SPI TFT. The two SSD1306 OLEDs are retired. The display, the buttons and the buzzer work. The MQ-3 sensor and the UART have not been tested on this build.

## Pin map

Pin numbers are for the 28-pin DIP.

| Signal | PIC pin | Notes |
|---|---|---|
| Programmer (SNAP) | MCLR pin 1, RB0 pin 4, RB1 pin 5 | `ICS = PGx1`. The SNAP does not power the board. |
| MQ-3 analog out | RA0 / AN0, pin 2 | 10k from AO to the node, 10k from the node to GND, 100 nF from the node to GND |
| Start button | RB12, pin 23 | Other leg to GND, internal pull-up |
| Reset button | RB13, pin 24 | Other leg to GND, internal pull-up |
| Buzzer | RB14, pin 25 | Passive buzzer, 1k in series on the + side, other leg to GND |
| UART (CP2102) | RB6, RB7, pins 15 and 16 | Reserved, not used by the current test |
| TFT CS | RB15, pin 26 | |
| TFT RESET | RB11, pin 22 | |
| TFT DC | RB10, pin 21 | |
| TFT SDI (MOSI) | RB3, pin 7 | |
| TFT SCK | RB2, pin 6 | |

Power: 3.3 V rail on pin 13 (VDD) and pin 28 (AVDD). Pins 8, 19 and 27 are ground. Pin 20 (VCAP) reads about 2.3 to 2.5 V, which is normal.

## Display wiring

Module header, read right to left:

| Module pin | Connects to |
|---|---|
| VCC | 3.3 V |
| GND | GND |
| CS | RB15, pin 26 |
| RESET | RB11, pin 22 |
| DC | RB10, pin 21 |
| SDI | RB3, pin 7 |
| SCK | RB2, pin 6 |
| LED | 3.3 V |

SDO (MISO) and the T_* touch pins are not connected.

Solder jumper J1 on the back of the module is bridged. That bypasses the board's regulator, so the module must only ever be powered from 3.3 V. 5 V on VCC would damage it.

## What works

- The chip runs the firmware (programmed with Make and Program Device).
- Timer2 1 ms tick and the Timer1 buzzer tone interrupts.
- Both buttons, debounced at 20 ms. Start holds a 2 kHz tone, Reset holds a 1 kHz tone.
- The ILI9341 shows text and filled rectangles.

## What is not tested yet

- MQ-3 readings on AN0 (RA0). The ADC read function clears DONE after each conversion, but it has not run against the real sensor on this build.
- UART logging through the CP2102.
- The assembly moving average and the Kalman filter.

## Firmware notes

- `main.c` is the current test: display text, button state rows, and the buttons driving the buzzer.
- `tft.c` and `tft.h` drive the display. The driver bit-bangs SPI (`TFT_BITBANG 1` in `tft.c`). The hardware SPI1 version is still in the file under `TFT_BITBANG 0`, targeting RB2 and RB3, and has not been confirmed on this wiring. Bit-banging is slower, so full-screen fills take a few seconds.
- `buttons.c` runs the Timer2 tick and the debounce, and starts the buzzer from the interrupt.
- `buzzer.c` toggles RB14 from a Timer1 interrupt at twice the tone frequency.
- `i2c.c`, `ssd1306.c` and the OLED code are no longer used.

Saved copies of earlier tests sit beside `main.c`, all ending in `.c.txt`: `main_full_bringup` (the OLED bring-up), `main_alive` (pin 25 toggle), `main_stage_test` (staged beeps), `main_pinwalk` (display wiring check), and `tft_hwspi`, `tft_oldpins` (earlier display drivers).

## Open questions

- The display began working after three changes at once: bridging J1, bit-banging the SPI, and moving the five signals to new pins. We do not know which one fixed it. Hardware SPI on the new pins can be tried by setting `TFT_BITBANG` to 0.
- Both OLEDs are out. Do not use two displays on one I2C bus at the same address.

## Next steps

1. Read the MQ-3 on AN0 and show the raw count and millivolts on the display.
2. Add the UART log and check it on the laptop.
3. Add the baseline learning, peak detection and state machine.
4. Move the display back to hardware SPI if the bit-banged speed is too slow.
