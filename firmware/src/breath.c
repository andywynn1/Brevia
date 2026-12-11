/* breath.c: ADC counts -> Rs/R0 -> breath mg/L -> estimated BAC. Integer math only. */
#include "breath.h"

/* ===== FILL IN FROM THE DEC 9 JAR TESTS (run analyze.py, paste its output here) =====
 * One row per known level, sorted by ratio from high (weak) to low (strong).
 * ratio_x1000 = average RATIO for that jar, mgl_x1000 = the jar's known breath mg/L x 1000.
 * The first row must be clean air {1000, 0}.
 * CAL_POINTS = 1 means "not calibrated": the screen shows the ratio but no BAC. */
/* PROVISIONAL, from the Dec 9 bottle tests (base about 44 counts, bottle at room temperature, about 22 C):
 *   water squeeze    ratio 0.94 avg (5 runs)  -> 0 mg/L. Ratios above 0.94 are squeeze/humidity noise.
 *   5 mL vodka/500 mL ratio 0.861 avg (3 runs) -> about 0.56 mg/L (1.22 at 34 C, x0.46 for 22 C)
 *   + dribble vodka  ratio 0.168 avg (2 runs) -> about 2.0 mg/L, amount guessed (1-2 mL into ~55 mL): uncertain
 * Between the two vodka points the curve follows mg/L = 0.56 x (ratio/0.861)^-0.78 (straight on log-log).
 * Expect about +/-0.03 BAC near 0.08, worse above 0.15. One ADC count is about 0.015 BAC at this baseline.
 * The uncalibrated version is breath_uncal.c.txt. */
#define CAL_POINTS 7
static const uint16_t cal_ratio[] = { 1000, 900, 861, 700, 500, 300, 168 };
/* Dec 10: sober-breath floor moved from 0.940 to 0.900. A sober blow read TIPSY under the old floor; check against tonight's air runs. */
static const uint16_t cal_mgl[]   = {    0,   0, 560, 658, 856, 1272, 2000 };

/* Breath through the tube is diluted more than air bubbled through a jar would be,
 * if at all. Leave at 100 unless a commercial breathalyzer comparison says otherwise:
 * BREATH_GAIN_X100 = 100 x (reference mg/L) / (Brevia mg/L) averaged over those trials. */
#define BREATH_GAIN_X100 100u
/* ==================================================================================== */

uint16_t breath_ratio_x1000(uint16_t c, uint16_t base) {
    uint32_t num, den, r;
    if (c == 0) c = 1;
    if (base == 0) base = 1;
    if (c >= BREATH_VC_COUNTS) return 1;          /* at or above the supply: saturated */
    if (base >= BREATH_VC_COUNTS) return 1000;
    /* Rs is proportional to (VC - V) / V, so Rs/R0 = ((VC - c) / c) / ((VC - base) / base) */
    num = (uint32_t)(BREATH_VC_COUNTS - c) * base * 1000UL;
    den = (uint32_t)c * (BREATH_VC_COUNTS - base);
    r = num / den;
    if (r < 1) r = 1;
    if (r > 9999) r = 9999;
    return (uint16_t)r;
}

uint8_t breath_calibrated(void) { return CAL_POINTS >= 2; }

uint16_t breath_mgl_x1000(uint16_t ratio) {
    uint8_t i;
    uint32_t mgl;
    if (CAL_POINTS < 2 || ratio >= cal_ratio[0]) return 0;
    for (i = 1; i < CAL_POINTS; i++) {
        if (ratio >= cal_ratio[i]) {               /* between row i-1 and row i: straight-line interpolation */
            uint16_t r0 = cal_ratio[i - 1], r1 = cal_ratio[i];
            uint16_t m0 = cal_mgl[i - 1],  m1 = cal_mgl[i];
            mgl = m0 + (uint32_t)(m1 - m0) * (r0 - ratio) / (r0 - r1);
            break;
        }
    }
    if (i == CAL_POINTS) {                         /* stronger than the strongest jar: extend the last segment */
        uint16_t r0 = cal_ratio[CAL_POINTS - 2], r1 = cal_ratio[CAL_POINTS - 1];
        uint16_t m0 = cal_mgl[CAL_POINTS - 2],  m1 = cal_mgl[CAL_POINTS - 1];
        mgl = m1 + (uint32_t)(m1 - m0) * (r1 - ratio) / (r0 - r1);
    }
    mgl = mgl * BREATH_GAIN_X100 / 100u;
    return mgl > 2400 ? 2400 : (uint16_t)mgl;          /* past the strongest test point: shown as 0.20+ */
}

uint16_t breath_bac_x1000(uint16_t mgl_x1000) {
    return (uint16_t)(((uint32_t)mgl_x1000 * 21u + 50u) / 100u);   /* x 0.21, rounded */
}
