# Brevia - World's least accurate breathalyzer

<div align="center">
<table>
  <tr>
    <td align="center"><img src="assets/team/me.png" width="200" height="200" alt="Andrew" /><br /><b>Andrew</b><br />Software engineer</td>
    <td align="center"><img src="assets/team/jack.jpg" width="200" height="200" alt="Jack" /><br /><b>Jack</b><br />Firmware engineer</td>
    <td align="center"><img src="assets/team/hamud2.png" width="200" height="200" alt="Hamud" /><br /><b>Hamud</b><br />Hardware engineer</td>
  </tr>
</table>
</div>

<p align="center"><i>Brevia r&d team</i></p>

<p align="center"><b>EE 2361 documentation:</b> see the <a href="docs/">docs</a> folder for the library documentation (<a href="docs/Brevia_Library_Documentation.pdf">PDF</a>, <a href="docs/LIBRARY.md">Markdown</a>) and the <a href="docs/Final%20Project%20Presentation.pdf">final presentation slides</a>.</p>

Brevia is an embedded signal processor for alcohol detection built on a PIC24FJ64GA002 for the UMN EE 2361 (Intro to Microcontrollers) final project. An MQ-3 gas sensor feeds the PIC's ADC, the firmware filters the signal and finds the breath peak, and an ILI9341 TFT shows the result as a category. A Q15 Kalman filter predicts the final peak 6 seconds into the read, so the result comes in half the time of a full 12 second read.

Brevia gives a relative estimate. It is not a real BAC measurement and has not been used to decide whether someone can drive.

<p align="center">
  <img src="assets/photo.png" width="500" alt="Finished Brevia build" />
</p>

## Demo

<p align="center">
  <img src="assets/test1.png" width="500" alt="A friend testing Brevia" /><br />
  <i>Kendall was the first tester</i>
</p>

<p align="center">
  <img src="assets/test2.png" width="500" alt="Ben holding Brevia with his 0.15 DRUNK result" /><br />
  <i>Ben holding his result</i>
</p>

## How it works

1. The MQ-3 output goes through a resistor divider into AN0. Timer3 samples it at 100 Hz.
2. An 8-sample moving average smooths the raw counts for the screen and the state machine.
3. Inside the same Timer3 interrupt, a two-state Kalman filter (level and rise rate) updates on every raw sample.
4. The baseline is the clean-air level averaged on the READY screen just before you press the button.
5. At 6 s into the blow, the filter predicts where the sensor will settle. That predicted rise above baseline becomes the result.
6. The rise is converted to an Rs/R0 ratio, then to an estimated mg/L and a BAC-style number using a provisional calibration table in `breath.c`.

## Calibration

The MQ-3 was calibrated with a squeeze-bottle test. A full 500 mL bottle of warm water got 1/2 tsp of vodka, about 3 cm of that mix was poured into a test bottle laid flat, and the bottle was squeezed at the sensor on the go beep. Plain water and sober breath were the controls. Those readings set the provisional Rs/R0 to mg/L table in `firmware/src/breath.c` and the sober floor. With one known level, the table follows the MQ-3 datasheet slope through that point, so values away from it are rough.

<p align="center">
  <img src="assets/calibrate.png" width="500" alt="Water bottle calibration test" /><br />
  <i>Water bottle calibration tests</i>
</p>

## States

The main loop runs a state machine in `firmware/src/main.c`, ticking every 50 ms. There is one button.

| State | Screen | What happens | Exit |
|---|---|---|---|
| Warm-up | LOADING UP with rotating quips and a live "ready in" estimate | The MQ-3 heater warms up. The firmware watches the filtered reading in 5 s windows. | Two stable windows in a row (moves 4 counts or less and drifts 2 counts or less). A 3 s button hold skips it. |
| READY | BREVIA, PRESS START, and the last 3 results | Averages clean air for the baseline. A press is refused if the sensor is still drifting ("SENSOR WARMING") or reads near zero ("SENSOR ERROR"). | Button press goes to the blow. |
| Blow | GET READY, 3 2 1, BLOW 5 to 1, then READING... | Countdown with ticks, a long go beep, 5 s of blowing on a green progress bar, then a yellow pass with a speeding drumroll. Live trace and a peak marker. Only peaks held for 300 ms between 1 s and 10 s count. | Result at the 6 s prediction (Kalman build), or when the reading falls back by half after 8 s, or at 12 s. |
| Result | Category, color and estimated level | Shows SOBER, TIPSY, DRUNK or CALL YO UBER with its own tune. Confident results sometimes fake the opposite category first, as a joke. | Button press goes to CLEARING. |
| TOO WEAK | Asks for a longer, closer blow | Shown when there was no rise and no cooling dip, which means the user did not really blow. | Button press goes straight back to the blow. |
| CLEARING | Current reading vs the old baseline | Waits for alcohol to clear off the sensor so the next result is not inflated. | Back within 8 counts of the old baseline and stable for one window, or flat for three windows (that level becomes the new clean air). A 3 s hold skips it. |

Result categories, from the estimated BAC x 1000 in `main.c`:

| Category | Threshold | Color |
|---|---|---|
| SOBER | below 0.040 | green |
| TIPSY | 0.040 | yellow |
| DRUNK | 0.080 | red, slow flash |
| CALL YO UBER | 0.150 | dark red, fast flash until pressed |

The READY screen keeps the last three results as colored bars, newest on top:

<p align="center">
  <img src="assets/exampleui.png" width="500" alt="Home screen with three previous results: tipsy, sober and uber" />
</p>

## Hardware

* PIC24FJ64GA002 (28-pin DIP), internal FRC with PLL, FCY = 16 MHz
* MQ-3 alcohol sensor module (5 V heater)
* ILI9341 2.4 in SPI TFT, portrait 240x320
* CP2102 USB to UART board (power and logging)
* Passive buzzer, one push button
* MPLAB Snap programmer, attached only while programming

<p align="center">
  <img src="assets/wiring.jpeg" width="500" alt="Brevia wiring" />
</p>

### Pin map

| PIC pin | Signal | Connects to |
|---|---|---|
| 1 | MCLR | 10k pull-up to 3.3 V, Snap pin 1 |
| 2 | RA0 / AN0 | MQ-3 AO through an equal-value divider, 100 nF to ground |
| 4 | PGED1 | Snap pin 4 |
| 5 | PGEC1 | Snap pin 5 |
| 6 | RB2 | TFT SCK |
| 7 | RB3 | TFT SDI (MOSI) |
| 8, 19, 27 | VSS / AVSS | ground |
| 11 | RB4 | TFT CS |
| 12 | RA4 | TFT RESET |
| 13 | VDD | 3.3 V rail, 0.1 uF to ground |
| 14 | RB5 | TFT DC |
| 15 | RB6 / U1TX (RP6) | CP2102 RXD |
| 20 | VCAP | 10 uF to ground |
| 23 | RB12 | button to ground |
| 25 | RB14 | passive buzzer |
| 28 | AVDD | 3.3 V rail, 0.1 uF to ground |

The TFT is driven by bit-banged SPI on RB2 and RB3, so no peripheral pin remapping is needed for the display.

### Power

The whole board runs from the CP2102. There is no separate regulator.

| CP2102 pin | Goes to | Powers |
|---|---|---|
| 5V | 5 V rail | MQ-3 heater, TFT LED (through 100 ohm) |
| 3V3 | 3.3 V rail | PIC VDD and AVDD, TFT VCC |
| GND | ground rail | everything |
| RXD | PIC pin 15 (U1TX) | log data from the PIC |
| TXD | not connected | |

An earlier build used an LM78L33 for 3.3 V. It failed after the Snap was left on the board without being plugged into the Mac, which loaded the 3.3 V rail. Now the Snap is attached only while it is plugged in and programming, and removed before running.

## Build and flash

1. Open `firmware/Brevia.X` in MPLAB X with XC16.
2. Set the build in `firmware/src/brevia_config.h`:
   * `BREVIA_KALMAN 1`, `BREVIA_DEBUG 0`: demo build, result at the 6 s prediction (default)
   * `BREVIA_KALMAN 1`, `BREVIA_DEBUG 1`: tuning build, full 12 s read with predicted vs real and latency on screen, no fake-out
   * `BREVIA_KALMAN 0`: fallback with no filter, result after up to 12 s
3. Clean and Build.
4. Plug the Snap into the Mac, then attach it to the board and program.
5. Remove the Snap from the board before running.

## UART logging

UART1 runs at 115200 baud, 8N1, transmit only, out of U1TX on pin 15 to the CP2102. Transmit is interrupt driven from a 1 KB RAM buffer at priority 1, below the Timer3 sampler. A line that does not fit is dropped and counted, so logging never blocks sampling.

Each blow streams:

* `S` lines: every 10 ms sample from the go beep (raw ADC, 8-sample average, Kalman level, live prediction, ISR latency, sample period)
* `P` line: the 6 s prediction vs the real peak, baseline, rise and estimated BAC
* `L` line: latency p50, p99 and max, filter compute time, dropped samples and dropped UART lines
* `D` lines every 100 ms in all states (state, raw, filtered, baseline, ratio)

To record a session on a Mac:

```
python3 -m pip install --user pyserial matplotlib    # once
cd firmware/calibration
python3 serial_log.py                                # leave it running for every tester
```

The script finds `/dev/cu.usbserial*` or `/dev/cu.SLAB*` on its own, or you can pass the port. It prints a one-line summary per blow and reconnects if the USB cable drops. Press Ctrl+C to stop. The log is saved as `brevia_log_<date>_<time>.csv`.

Then run the analysis:

```
python3 analyze.py brevia_log_<date>_<time>.csv
```

For a demo-build log, `analyze.py` hands off to `kalman_report.py`, which writes next to the log:

* `_blows.png`: raw, average, Kalman level and live prediction for each blow
* `_pred_vs_real.png`: predicted rise at 6 s vs the real peak rise
* `_latency.png`: latency and sample-period histograms
* `_summary.csv`: one row per blow

Given a calibration data sheet or a validation-build log instead, `analyze.py` prints the Rs/R0 table to paste into `breath.c`.

## Kalman filter

`firmware/src/kalman.c` is a two-state filter with level and rise rate as the state. It runs in Q15 fixed point inside the Timer3 interrupt, at 100 Hz, on every raw ADC sample. The gains are the steady-state Kalman gains, worked out offline (K level 0.0162, K rate 0.0132 per second). The PIC24 has no FPU, so fixed point keeps the update short.

The MQ-3 responds slowly. It treats the sensor as first order and predicts where it will settle:

```
predicted peak = level + rate x TAU    (TAU = 1.5 s, no extra rise if the rate is falling)
```

The prediction is taken 6 s after the go beep. It is floored at the highest peak already seen. In the demo build it becomes the result.

### Results so far

These come from the `L` and `P` lines in the Dec 11 logs (9 blows across 5 sessions).

| Measure | Value |
|---|---|
| Time to result | 6 s instead of 12 s, 50% sooner |
| ISR entry to filter update done (includes ADC conversion) | 24 us at p50, p99 and max |
| Filter update alone | 12 us |
| Share of the 10 ms sample period | about 0.24% |
| Dropped samples | 0 |

Latency is flat because the filter runs inside the highest-priority interrupt, so screen drawing and logging cannot delay it.

Prediction accuracy is mixed. On small rises the 6 s prediction landed within 1 to 7 counts of the real peak. On one strong blow it was 5 counts under a 92-count rise. On the last session it under-predicted two blows by 28 and 30 counts, because those peaks came at about 10 s, after the 6 s cutoff. Part of the error is sensor drift: the baseline climbed from 76 to 120 counts across three blows in one session, and from 82 to 131 in another, so the sensor had not fully cleared between tests. More tuning of TAU and the cutoff time, and a longer CLEARING wait, should help. Treat the current numbers as early results.

## Repository layout

* `firmware/src/`: C sources for the PIC24 (main state machine, sampler, Kalman filter, TFT driver, UART log, breath calibration)
* `firmware/Brevia.X/`: MPLAB X project
* `firmware/calibration/`: serial logger, analysis scripts and calibration data
* `assets/`: photos for this README
* `docs/`: EE 2361 library documentation, final presentation slides, bring-up and display notes

Files ending in `.c.txt` in `firmware/src/` are saved older versions and are not built.

## Credits

Engineers: Andrew, Jack and Hamud.

Case design: Tyler. Art: Naima.

Beta testers: Kendall, Sloane and Ben.
