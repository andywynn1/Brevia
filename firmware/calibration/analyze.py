#!/usr/bin/env python3
"""Brevia MQ-3 calibration: reads the filled-in data sheet and prints the table for breath.c.
Given a demo-build log (S/P/L lines) it runs kalman_report.py instead: predicted vs real peak and latency plots.

Usage:  python3 analyze.py brevia_datasheet.csv
Needs only the Python standard library.

For each jar level it averages Rs/R0 over the trials, corrects the known level for jar
temperature if it was not 34 C, prints the CAL table to paste into breath.c, and fits
mg/L = A * ratio^B on log-log axes for the report.
"""
import csv, math, sys
from collections import defaultdict

VC = 775          # sensor supply in pin counts; same as BREATH_VC_COUNTS in breath.h
TEMP_COEF = 0.065 # ethanol vapor over water rises about 6.5 % per deg C (approximate)

def ratio(base, peak):
    if peak >= VC: return 0.001
    return ((VC - peak) / peak) / ((VC - base) / base)

# Input: a data sheet CSV, or a serial_log.py log from the validation firmware.
# For a log, VODKA tests are the known level:  python3 analyze.py brevia_log_xxx.csv [vodka_mgl] [bottle_temp_c]
# vodka_mgl defaults to 0.600 (1/2 tsp vodka in 500 mL water), bottle_temp_c to 34.
path = sys.argv[1] if len(sys.argv) > 1 else "brevia_datasheet.csv"
text = open(path).read().splitlines()

# Dec 11: a log from the demo build with per-sample S lines gets the Kalman / latency report instead.
def _tag(l):
    f = l.split(",")
    if f and ":" in f[0]: f = f[1:]          # serial_log.py puts the PC time first
    return f
if any(_tag(l)[:1] in (["S"], ["P"]) for l in text):
    import kalman_report
    kalman_report.run(path, [_tag(l) for l in text])
    sys.exit()
if any(",R," in l or l.startswith("R,") for l in text):
    vodka_mgl = sys.argv[2] if len(sys.argv) > 2 else "0.600"
    temp = sys.argv[3] if len(sys.argv) > 3 else "34"
    rows = []
    for l in text:
        f = l.split(",")
        if "R" not in f: continue
        f = f[f.index("R"):]
        if len(f) < 6: continue
        lab = f[2]
        known = {"WATER": "0", "VODKA": vodka_mgl}.get(lab, "")
        rows.append({"sample": lab.lower(), "base": f[3], "peak": f[4], "known_mgl": known,
                     "jar_temp_c": temp if known else ""})
    print(f"Read {len(rows)} tests from the log. VODKA = {vodka_mgl} mg/L at {temp} C")
else:
    rows = list(csv.DictReader(text))
levels = defaultdict(list)
breath = defaultdict(list)
for r in rows:
    if not r.get("base") or not r.get("peak"):
        continue
    b, p = float(r["base"]), float(r["peak"])
    rr = ratio(b, p)
    if r.get("known_mgl"):
        mgl = float(r["known_mgl"])
        t = float(r["jar_temp_c"]) if r.get("jar_temp_c") else 34.0
        mgl_true = mgl * math.exp(TEMP_COEF * (t - 34.0))   # cooler jar = less alcohol in the air
        levels[r["sample"]].append((rr, mgl_true, p - b))
    else:
        breath[r["sample"]].append((rr, p - b))

print("JAR LEVELS")
print(f"{'sample':10} {'n':>2} {'true mg/L':>9} {'BAC eq':>7} {'ratio avg':>9} {'ratio sd':>8} {'rise avg':>8}")
pts = []
for name, v in sorted(levels.items(), key=lambda kv: -sum(x[0] for x in kv[1]) / len(kv[1])):
    rs = [x[0] for x in v]; mg = v[0][1]; rises = [x[2] for x in v]
    avg = sum(rs) / len(rs)
    sd = (sum((x - avg) ** 2 for x in rs) / (len(rs) - 1)) ** 0.5 if len(rs) > 1 else 0
    print(f"{name:10} {len(rs):>2} {mg:9.3f} {mg*0.21:7.3f} {avg:9.3f} {sd:8.3f} {sum(rises)/len(rises):8.1f}")
    pts.append((avg, mg))

print("\nBREATH TRIALS (no known level)")
for name, v in breath.items():
    rs = [x[0] for x in v]
    print(f"{name:14} n={len(v)} ratio avg {sum(rs)/len(rs):.3f}  rise avg {sum(x[1] for x in v)/len(v):.1f}")

# CAL table: clean air first, then each level with mg/L > 0, sorted by ratio high -> low
real = [(a, m) for a, m in pts if m > 0]
if len(real) == 1:
    # Quick test: one bottle strength. Draw the datasheet slope through that one point.
    DS_SLOPE = -1.43   # mg/L ~ ratio^-1.43, the MQ-3 datasheet curve as used by TeachMeMicro and others
    R1, M1 = real[0]
    print(f"\nONE-POINT CALIBRATION through ratio {R1:.3f} = {M1:.3f} mg/L, datasheet slope {DS_SLOPE}")
    curve = []
    for m in (0.05, 0.10, 0.19, 0.38, 0.60, 0.80, 1.00):          # mg/L points (0.01 to 0.21 BAC)
        r = R1 * (m / M1) ** (1 / DS_SLOPE)
        if r < 0.999:
            curve.append((r, m))
    real = curve
tab = [(1000, 0)] + sorted(((round(a * 1000), round(m * 1000)) for a, m in real), key=lambda x: -x[0])
mono = all(tab[i][0] > tab[i + 1][0] and tab[i][1] < tab[i + 1][1] for i in range(len(tab) - 1))
print("\nPASTE INTO breath.c")
print(f"#define CAL_POINTS {len(tab)}")
print("static const uint16_t cal_ratio[] = { " + ", ".join(str(a) for a, _ in tab) + " };")
print("static const uint16_t cal_mgl[]   = { " + ", ".join(str(m) for _, m in tab) + " };")
if not mono:
    print("WARNING: ratio does not fall steadily as alcohol rises. Rerun the levels that are out of order before using this table.")

fit = [(math.log(a), math.log(m)) for a, m in pts if m > 0 and 0 < a < 0.999]
if len(fit) >= 2:
    n = len(fit); sx = sum(x for x, _ in fit); sy = sum(y for _, y in fit)
    sxx = sum(x * x for x, _ in fit); sxy = sum(x * y for x, y in fit)
    B = (n * sxy - sx * sy) / (n * sxx - sx * sx); A = math.exp((sy - B * sx) / n)
    ybar = sy / n
    ss_res = sum((y - (math.log(A) + B * x)) ** 2 for x, y in fit); ss_tot = sum((y - ybar) ** 2 for _, y in fit)
    r2 = 1 - ss_res / ss_tot if ss_tot else 1
    print(f"\nPOWER FIT for the report: mg/L = {A:.4f} * (Rs/R0)^{B:.3f}   R^2 = {r2:.3f}")

# Optional: BREATH_GAIN_X100 from drinker trials that have a commercial breathalyzer reading
def table_mgl(rr):
    r = rr * 1000
    if r >= tab[0][0] or len(tab) < 2: return 0.0
    for (r0, m0), (r1, m1) in zip(tab, tab[1:]):
        if r >= r1: return (m0 + (m1 - m0) * (r0 - r) / (r0 - r1)) / 1000
    (r0, m0), (r1, m1) = tab[-2], tab[-1]
    return (m1 + (m1 - m0) * (r1 - r) / (r0 - r1)) / 1000

gains = []
for r in rows:
    if r.get("ref_breathalyzer_bac") and r.get("base") and r.get("peak"):
        ref_mgl = float(r["ref_breathalyzer_bac"]) / 0.21
        ours = table_mgl(ratio(float(r["base"]), float(r["peak"])))
        if ours > 0 and ref_mgl > 0:
            gains.append(ref_mgl / ours)
if gains:
    g = sum(gains) / len(gains)
    print(f"\nBREATH GAIN from {len(gains)} drinker trials: #define BREATH_GAIN_X100 {round(g*100)}u")
