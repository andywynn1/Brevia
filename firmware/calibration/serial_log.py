#!/usr/bin/env python3
"""Saves everything Brevia sends over the CP2102 to a CSV file and prints one summary per blow.

Install once:  python3 -m pip install pyserial matplotlib
Run:           python3 serial_log.py            (finds /dev/cu.usbserial-* or /dev/cu.SLAB_USBtoUART)
Stop with Ctrl+C. The file is brevia_log_<date>_<time>.csv in the current folder.
Then:          python3 analyze.py brevia_log_<date>_<time>.csv
"""
import glob, sys, time
import serial

ports = sys.argv[1:] or glob.glob("/dev/cu.usbserial*") + glob.glob("/dev/cu.SLAB*")
if not ports:
    sys.exit("No CP2102 found. Plug it in, or pass the port: python3 serial_log.py /dev/cu.xxx")
name = time.strftime("brevia_log_%Y%m%d_%H%M%S.csv")
print(f"Logging {ports[0]} to {name}  (Ctrl+C to stop)")

def bac(x):
    return f"{int(x) / 1000:.3f}"

n_s = 0

def lines(port):
    """Yields lines forever. If the CP2102 drops off USB (Errno 6, loose cable or a power dip), waits and reopens it."""
    while True:
        try:
            with serial.Serial(port, 115200, timeout=1) as s:
                while True:
                    yield s.readline().decode(errors="replace").strip()
        except (serial.SerialException, OSError) as e:
            print(f"\n  USB serial dropped ({e.__class__.__name__}). Reconnecting... check the CP2102 cable")
            while True:
                time.sleep(1)
                found = glob.glob("/dev/cu.usbserial*") + glob.glob("/dev/cu.SLAB*")
                if port in found or found:
                    port = port if port in found else found[0]
                    print(f"  back on {port}")
                    break

try:
    with open(name, "w") as out:
        for line in lines(ports[0]):
            if not line:
                continue
            out.write(f"{time.strftime('%H:%M:%S')},{line}\n")
            f = line.split(",")
            tag = f[0]
            if tag == "S":
                n_s += 1
                if n_s % 100 == 0:
                    print(f"\r  sample {f[2]}  raw {f[3]}  kf {f[5]}  pred {f[6]}   ", end="", flush=True)
                continue
            out.flush()
            if tag == "B":
                n_s = 0
                print(f"BLOW {f[1]} started, base {f[2]}")
            elif tag == "P" and len(f) >= 13:
                _, trial, base, pp, prise, pbac, rp, rrise, rbac, tpk, scr, shown, done = f[:13]
                screen = {"R": "result", "W": "TOO WEAK", "X": "cancelled"}.get(scr, scr)
                print(f"\r  blow {trial}: 6 s prediction rise {prise} (BAC {bac(pbac)})  |  real peak rise {rrise} "
                      f"(BAC {bac(rbac)}) at {int(tpk) / 1000:.2f} s  |  error {int(prise) - int(rrise):+d}  |  screen: {screen}")
            elif tag == "L" and len(f) >= 10:
                _, trial, n, p50, p99, mx, cavg, cmax, rdrop, udrop = f[:10]
                print(f"  latency over {n} samples: p50 {p50} us, p99 {p99} us, max {mx} us | filter "
                      f"{int(cavg) / 10:.1f} us avg | dropped: ring {rdrop}, uart lines {udrop}")
            elif tag == "K":
                print(f"Filter bench: Q15 {int(f[1]) / 10:.1f} us, float {int(f[2]) / 10:.1f} us per update")
            elif tag == "R" and len(f) >= 11:   # validation build
                _, trial, lab, base, peak, rise, ratio, tpk, dip, bacv, drift = f[:11]
                print(f"TEST {trial} {lab}: base {base} peak {peak} rise {rise} ratio {int(ratio)/1000:.3f} "
                      f"t_peak {int(tpk)/1000:.1f}s dip {dip} drift {drift}")
            elif tag == "R" and len(f) >= 8:    # demo build: what the screen showed
                _, trial, base, peak, rise, ratio, mgl, bacv = f[:8]
                print(f"  blow {trial} screen: rise {rise}, est BAC {bac(bacv)}")
            elif tag.startswith("#"):
                print(line)
except KeyboardInterrupt:
    print(f"\nSaved {name}\nNext: python3 analyze.py {name}")
