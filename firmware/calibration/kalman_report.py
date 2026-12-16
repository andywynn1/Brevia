#!/usr/bin/env python3
"""Brevia demo-build log report: 6 s Kalman prediction vs real peak, and ISR-to-filter latency.

Usage:  python3 analyze.py brevia_log_xxx.csv      (or python3 kalman_report.py brevia_log_xxx.csv)
Needs matplotlib (python3 -m pip install matplotlib). Writes next to the log:
  <log>_blows.png          raw / 8-avg / Kalman level / live prediction per blow
  <log>_pred_vs_real.png   predicted rise at 6 s vs the real peak rise
  <log>_latency.png        latency histogram (p50 / p99 / max) and sample-period histogram
  <log>_summary.csv        one row per blow
"""
import csv, os, sys
from collections import defaultdict

PRED_S = 6.0

def pct(v, p):
    if not v: return 0
    v = sorted(v)
    return v[min(len(v) - 1, max(0, int(round(p / 100 * len(v) + 0.5)) - 1))]

def run(path, rows):
    S = defaultdict(list); P = {}; L = {}; K = None
    sess = -1
    for f in rows:
        if f and f[0].startswith("# BREVIA LOG"):
            sess += 1                                          # board rebooted (power or USB drop): trial numbers restart
        if f and f[0] in ("S", "P", "L") and len(f) > 1 and sess > 0:
            f = [f[0], str(sess * 100 + int(f[1]) if f[1].isdigit() else f[1])] + f[2:]   # 2nd boot: blow 1 -> 101
        try:
            if f[0] == "S" and len(f) >= 9:
                S[int(f[1])].append([int(x) for x in f[2:9]])   # n raw flt kf pred lat dt
            elif f[0] == "P" and len(f) >= 13:
                P[int(f[1])] = dict(base=int(f[2]), pred_peak=int(f[3]), pred_rise=int(f[4]), pred_bac=int(f[5]),
                                    real_peak=int(f[6]), real_rise=int(f[7]), real_bac=int(f[8]), t_pk=int(f[9]),
                                    screen=f[10], shown=int(f[11]), complete=int(f[12]))
            elif f[0] == "L" and len(f) >= 10:
                L[int(f[1])] = [int(x) for x in f[2:10]]
            elif f[0] == "K" and len(f) >= 3:
                K = (int(f[1]) / 10, int(f[2]) / 10)
        except ValueError:
            continue                                           # a line garbled on the wire
    # Real peak, recomputed from the samples with the firmware's rule (Dec 11): highest 8-sample average held for
    # 300 ms, counted from 1 s to 10 s after the go beep, never below base. Older logs used the plain max from 0 s.
    for t, p in P.items():
        fl = {r[0]: r[2] for r in S.get(t, [])}
        if len(fl) < 1000: continue
        pk, tpk = p["base"], 0
        for n in range(100, 1000):
            w = [fl[i] for i in range(n - 29, n + 1) if i in fl]
            if len(w) == 30 and min(w) > pk: pk, tpk = min(w), n * 10
        if pk != p["real_peak"]:
            p["real_peak"], p["t_pk"] = pk, tpk
            p["real_rise"] = pk - p["base"]
            if p["real_rise"] < 5: p["real_bac"] = 0          # below MIN_RISE the firmware calls it 0
        else:
            p["t_pk"] = tpk
    trials = sorted(set(S) | set(P))
    if not trials:
        sys.exit("No blows in this log.")
    base_name = os.path.splitext(path)[0]

    # ---- per-blow table ----
    print(f"{'blow':>4} {'base':>5} {'pred rise':>9} {'real rise':>9} {'err':>5} {'pred BAC':>8} {'real BAC':>8} "
          f"{'t_peak':>6} {'screen':>6} {'samples':>7} {'gaps':>4}")
    out = []
    for t in trials:
        s = S.get(t, []); p = P.get(t)
        ns = [r[0] for r in s]
        gaps = (max(ns) + 1 - len(set(ns))) if ns else 0
        if p:
            err = p["pred_rise"] - p["real_rise"]
            tp = ("%5.2fs" % (p["t_pk"] / 1000)) if p["real_rise"] > 0 else "-"
            print(f"{t:>4} {p['base']:>5} {p['pred_rise']:>9} {p['real_rise']:>9} {err:>+5} {p['pred_bac']/1000:>8.3f} "
                  f"{p['real_bac']/1000:>8.3f} {tp:>6} {p['screen']:>6} {len(s):>7} {gaps:>4}")
            out.append(dict(blow=t, **p, err=err, samples=len(s), gaps=gaps))
        else:
            print(f"{t:>4}  (no P line: log stopped before 12 s)  samples {len(s)}")

    done = [o for o in out if o["complete"]]
    if done:
        errs = [abs(o["err"]) for o in done]
        berr = [abs(o["pred_bac"] - o["real_bac"]) / 1000 for o in done]
        alc = [o for o in done if o["real_rise"] >= 5]
        tpk = [o["t_pk"] / 1000 for o in done if o["real_rise"] > 0] or [0.0]
        print(f"\nPREDICTION ({len(done)} complete blows)")
        print(f"  rise error: mean |err| {sum(errs)/len(errs):.1f} counts, max {max(errs)}")
        print(f"  BAC error:  mean |err| {sum(berr)/len(berr):.3f}, max {max(berr):.3f}")
        if alc:
            rel = [abs(o["err"]) / o["real_rise"] * 100 for o in alc]
            print(f"  on {len(alc)} alcohol blows (real rise >= 5): mean |err| {sum(rel)/len(rel):.0f} % of the rise")
        print(f"  result shown at {PRED_S:.0f} s; real peak at {sum(tpk)/len(tpk):.1f} s on average "
              f"(latest {max(tpk):.1f} s); full read would wait 12 s")
        same = sum(1 for o in done if (o["pred_bac"] >= 80) == (o["real_bac"] >= 80))
        print(f"  same side of 0.08: {same}/{len(done)}")

    # ---- latency ----
    lat = [r[5] for t in trials for r in S.get(t, [])]
    dts = [r[6] for t in trials for r in S.get(t, []) if r[0] > 0 and r[6] > 0]
    print(f"\nLATENCY, Timer3 ISR entry to Kalman update done (ADC + filter + prediction, inside the ISR) ({len(lat)} samples, 4 us resolution)")
    if lat:
        print(f"  p50 {pct(lat,50)} us   p99 {pct(lat,99)} us   max {max(lat)} us   mean {sum(lat)/len(lat):.0f} us")
    if dts:
        m = sum(dts) / len(dts); sd = (sum((d - m) ** 2 for d in dts) / len(dts)) ** 0.5
        print(f"  sample period: mean {m:.1f} us, sd {sd:.1f} us, min {min(dts)} max {max(dts)} (target 10000)")
    if L:
        last = L[max(L)]
        drops_ring = max(v[6] for v in L.values()); drops_uart = max(v[7] for v in L.values())
        cavg = sum(v[4] for v in L.values()) / len(L) / 10
        print(f"  on-chip: filter update {cavg:.1f} us avg, {max(v[5] for v in L.values())/10:.1f} us max; "
              f"ring drops {drops_ring}, UART line drops {drops_uart}")
    if K:
        print(f"  Q15 vs float filter update: {K[0]:.1f} us vs {K[1]:.1f} us ({K[1]/K[0]:.1f}x faster)" if K[0] else "")

    if out:
        with open(base_name + "_summary.csv", "w", newline="") as fh:
            w = csv.DictWriter(fh, fieldnames=list(out[0].keys())); w.writeheader(); w.writerows(out)

    # ---- plots ----
    try:
        import matplotlib
        matplotlib.use("Agg")
        import matplotlib.pyplot as plt
    except ImportError:
        print("\nmatplotlib missing: python3 -m pip install matplotlib   (numbers above are complete)")
        return
    show = [t for t in trials if S.get(t)]
    if show:
        cols = min(3, len(show)); rws = (len(show) + cols - 1) // cols
        fig, axs = plt.subplots(rws, cols, figsize=(5.2 * cols, 3.4 * rws), squeeze=False)
        for ax, t in zip(axs.flat, show):
            s = S[t]; x = [r[0] / 100 for r in s]
            ax.plot(x, [r[1] for r in s], color="#c8c8c8", lw=0.7, label="raw")
            ax.plot(x, [r[2] for r in s], color="#4a7bd0", lw=1.0, label="8-avg")
            ax.plot(x, [r[3] for r in s], color="#e0a020", lw=1.4, label="Kalman level")
            ax.plot(x, [r[4] for r in s], color="#c03ad0", lw=0.9, ls="--", label="live prediction")
            ax.axvline(PRED_S, color="#888", lw=0.8, ls=":")
            p = P.get(t)
            if p:
                ax.axhline(p["base"], color="#888", lw=0.6)
                ax.plot([PRED_S], [p["pred_peak"]], "o", color="#c03ad0", ms=6, label=f"6 s prediction (+{p['pred_rise']})")
                ax.plot([p["t_pk"] / 1000], [p["real_peak"]], "s", color="#d03030", ms=6, label=f"real peak (+{p['real_rise']})")
            ax.set_title(f"blow {t}", fontsize=10); ax.set_xlabel("s after go beep"); ax.set_ylabel("ADC counts")
            ax.grid(alpha=0.25)
        for ax in list(axs.flat)[len(show):]: ax.axis("off")
        axs.flat[0].legend(fontsize=7, loc="upper left")
        fig.tight_layout(); fig.savefig(base_name + "_blows.png", dpi=130); plt.close(fig)

    if done:
        fig, ax = plt.subplots(figsize=(5, 5))
        xs = [o["real_rise"] for o in done]; ys = [o["pred_rise"] for o in done]
        hi = max(xs + ys + [10]) * 1.1
        ax.plot([0, hi], [0, hi], color="#888", lw=0.8, ls="--", label="perfect")
        ax.scatter(xs, ys, color="#c03ad0", zorder=3)
        for o in done: ax.annotate(str(o["blow"]), (o["real_rise"], o["pred_rise"]), fontsize=7, xytext=(3, 3), textcoords="offset points")
        ax.set_xlim(0, hi); ax.set_ylim(0, hi)
        ax.set_xlabel("real peak rise (counts, up to 10 s)"); ax.set_ylabel("predicted rise at 6 s (counts)")
        ax.set_title(f"6 s prediction vs real peak, mean |err| {sum(errs)/len(errs):.1f} counts", fontsize=10)
        ax.grid(alpha=0.25); ax.legend(fontsize=8)
        fig.tight_layout(); fig.savefig(base_name + "_pred_vs_real.png", dpi=130); plt.close(fig)

    if lat:
        fig, (a1, a2) = plt.subplots(1, 2, figsize=(11, 4))
        a1.hist(lat, bins=60, color="#4a7bd0")
        a1.set_yscale("log")
        for v, c, n in ((pct(lat, 50), "#2a9d4a", "p50"), (pct(lat, 99), "#e0a020", "p99"), (max(lat), "#d03030", "max")):
            a1.axvline(v, color=c, lw=1.2, label=f"{n} {v} us")
        a1.set_xlabel("ISR entry to filter update done (us)"); a1.set_ylabel("samples (log)")
        a1.set_title(f"latency, {len(lat)} samples", fontsize=10); a1.legend(fontsize=8); a1.grid(alpha=0.25)
        if dts:
            a2.hist(dts, bins=40, color="#2a9d4a")
            a2.set_xlabel("time between samples (us)"); a2.set_ylabel("samples")
            a2.set_title(f"sample period, mean {sum(dts)/len(dts):.1f} us (target 10000)", fontsize=10); a2.grid(alpha=0.25)
        fig.tight_layout(); fig.savefig(base_name + "_latency.png", dpi=130); plt.close(fig)
    made = [base_name + x for x in ("_blows.png", "_pred_vs_real.png", "_latency.png", "_summary.csv") if os.path.exists(base_name + x)]
    print("\nSaved " + ", ".join(os.path.basename(m) for m in made))

if __name__ == "__main__":
    rows = []
    for l in open(sys.argv[1]).read().splitlines():
        f = l.split(",")
        if f and ":" in f[0]: f = f[1:]
        rows.append(f)
    run(sys.argv[1], rows)
