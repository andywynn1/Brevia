#ifndef BREVIA_CONFIG_H
#define BREVIA_CONFIG_H
/* Build switches.
 * BREVIA_KALMAN 0: fallback demo build, no filter, result after the full read (up to 12 s).
 * BREVIA_KALMAN 1: ISR ring buffer + Q15 Kalman filter. The result comes at the 6 s prediction.
 * BREVIA_DEBUG  1 (with KALMAN 1): tuning build. Reads the full window, shows PRED/REAL and latency stats,
 *                no fake-out, no TOO WEAK. Leave at 0 for the demo. */
#define BREVIA_KALMAN 1
#define BREVIA_DEBUG  0
#endif
