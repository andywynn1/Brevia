# Brevia

PIC24FJ64GA002 breath alcohol detector (UMN EE 2361 final project). MQ-3 sensor -> ADC -> moving average + Kalman filter -> baseline and peak -> ILI9341 TFT, buzzer, UART log. Shows a relative level, not a real BAC.



[<img width="500" height="500" alt="brevia" src="https://github.com/user-attachments/assets/photo.png" />](https://github.com/andywynn1/Brevia/blob/main/assets/photo.png?raw=true)

[<img width="500" height="500" alt="brevia wiring" src="https://github.com/user-attachments/assets/wiring.jpeg" />](https://github.com/andywynn1/Brevia/blob/main/assets/wiring.jpeg?raw=true)


## Layout

* `firmware/src/` C and assembly sources for the PIC24
* `firmware/Brevia.X/` MPLAB X project (create it here, add `../src` files by reference)
* `python/` serial logger, reference filters, plotting and analysis
* `data/` raw CSV logs, date and condition in each file name
* `docs/` schematic PDF, pin map, test log

## Build and flash

1. Open `firmware/Brevia.X` in MPLAB X (XC16).
2. Set modes in `src/brevia_config.h`:
   * `BREVIA_KALMAN 1`, `BREVIA_DEBUG 0`: demo build, result at about 6 s (default)
   * `BREVIA_DEBUG 1`: tuning build with PRED/REAL and latency on screen
   * `BREVIA_KALMAN 0`: fallback with no filter, result in up to 12 s
3. Clean and Build, then program with the MPLAB Snap.
4. Unplug the Snap before running from USB.

## Power and UART wiring

A CP2102 USB-serial board powers the device and carries the log.

| CP2102 | Brevia |
|---|---|
| 5V | 5 V rail (MQ-3, TFT, LM78L33 input) |
| GND | ground rail |
| RXD | PIC pin 15 (RB6, U1TX) |
| TXD | not connected |
| 3.3V | not connected (the LM78L33 makes 3.3 V) |

UART runs at 115200 baud, 8N1. TX is driven by an interrupt with a 1 KB buffer and never blocks sampling. If the buffer fills, the line is dropped and counted.

## Logging a session

```
python3 -m pip install pyserial matplotlib    # once
cd python
python3 serial_log.py                          # leave running for all testers
```

* Each tester uses the device normally. About 12 s after the go beep, the terminal prints predicted vs real rise and latency.
* Press Ctrl+C when done. The script prints the saved file name. Move it to `data/`.
* If the CP2102 isn't found, run `ls /dev/cu.*` and pass the port, for example `python3 serial_log.py /dev/cu.usbserial-0001`. If no port shows up, install the Silicon Labs CP210x driver.

Each blow logs every 10 ms sample (raw ADC, 8-sample average, Kalman level, live prediction, ISR latency, sample period) for 12 s, then the 6 s prediction vs the real peak and the latency stats.

## Analysis

```
python3 analyze.py ../data/brevia_log_<name>.csv
```

Prints prediction error, latency p50/p99/max, sample-period jitter, and Q15 vs float timing. Saves PNGs of each blow's trace, predicted vs real, and the latency histogram, plus a summary CSV next to the log.

## Credits

Tyler: case design. Naima: art.
