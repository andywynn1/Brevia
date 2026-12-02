# Brevia

PIC24FJ64GA002 breath alcohol detector (UMN EE 2361 final project).
MQ-3 sensor -> ADC -> moving average + Kalman filter -> baseline and peak -> OLED, buzzer, UART log.

## Layout

- `firmware/src/`   C and assembly sources for the PIC24
- `firmware/Brevia.X/`   MPLAB X project (create it here, add `../src` files by reference)
- `python/`   serial logger, reference filters, plotting and analysis
- `data/`   raw CSV logs, date and condition in each file name
- `docs/`   schematic PDF, pin map, test log

## Pin map (confirm against the datasheet)

| Function | PIC pin |
|---|---|
| Sensor ADC input AN0 | 2 |
| I2C1 SCL (RB8) | 17 |
| I2C1 SDA (RB9) | 18 |
