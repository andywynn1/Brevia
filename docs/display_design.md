# Brevia display design

ILI9341 TFT, portrait 240x320, rotated 180 degrees from the first wiring (MADCTL 0x88 in `tft.c`).

## Screens

| State | Banner | Content |
|---|---|---|
| Warm-up | WARM UP | Countdown in seconds (`WARMUP_SECONDS`, now 5) |
| Ready | READY | Prompt to press Start, then blow steadily |
| Measuring | MEASURING | Peak score so far, live bar, sweeping trace. Reset cancels. |
| Result | RESULT | Score 0 to 100, green, yellow or red band, baseline count. Any button returns to Ready. |
| Fault | Red banner over the current screen | Fault text. The state screen stays underneath. |

A status strip at the bottom is always on: raw count, filtered count, baseline.

## Score

Score = (peak - baseline) / `REF_PEAK_COUNTS` x 100, clamped to 100. `REF_PEAK_COUNTS` is the average peak above baseline of the reference swab (beer, fixed amount, fixed distance, fixed soak time). The band cutoffs `BAND_YELLOW` (30) and `BAND_RED` (70) are placeholders until the swab trials are logged. The display says "relative level", not BAC.

## Buttons

Start begins a test and confirms a result. Reset cancels during measuring and returns to Ready.

## Open items

- Set `REF_PEAK_COUNTS` and the band cutoffs from the swab trials.
- Measure the real warm-up settling time and compare it with 5 seconds.
- Fault codes: only the demo "NO SENSOR" banner exists. Add the real fault list from the fault injection tests.
- Beer vapor is weak. Check that the sensor responds before relying on it.
