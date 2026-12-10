#ifndef BREATH_H
#define BREATH_H
#include <stdint.h>

/* Converts MQ-3 readings to a ratio and an estimated breath and blood alcohol.
 *
 * ratio = Rs / Rs_clean_air, computed from ADC counts at the PIC pin. 1000 = clean air.
 * Alcohol lowers Rs, so the ratio falls below 1000 as alcohol rises.
 * The module's own load resistor cancels out, so only the sensor supply in counts is needed (BREATH_VC_COUNTS).
 *
 * The mg/L estimate comes from a calibration table filled in from the Dec 9 jar tests.
 * BAC % = breath mg/L x 0.21 (2100:1 blood to breath ratio used in the US).
 * This is an estimate for a class demo, not a legal or safety measurement. */

/* Sensor supply expressed in pin counts: VCC_mV x 1023 / 3300 / 2 for an equal divider.
 * 5.00 V gives 775. Measure module VCC to GND while running and update this. */
#ifndef BREATH_VC_COUNTS
#define BREATH_VC_COUNTS 775u
#endif

uint16_t breath_ratio_x1000(uint16_t counts, uint16_t base);  /* Rs/R0 x 1000, clamped to 1..9999 */
uint16_t breath_mgl_x1000(uint16_t ratio_x1000);              /* breath alcohol in mg/L x 1000, 0 if not calibrated */
uint16_t breath_bac_x1000(uint16_t mgl_x1000);                /* BAC % x 1000, so 80 means 0.080 % */
uint8_t  breath_calibrated(void);                             /* 1 once the table has real points */

#endif
