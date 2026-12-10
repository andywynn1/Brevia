#!/usr/bin/env python3
"""Saves everything Brevia sends over the CP2102 to a CSV file and prints each test result.

Install once:  python3 -m pip install pyserial
Run:           python3 serial_log.py            (finds /dev/cu.usbserial-* or /dev/cu.SLAB_USBtoUART)
Stop with Ctrl+C. The file is brevia_log_<date>_<time>.csv in the current folder.
"""
import glob, sys, time
import serial

ports = sys.argv[1:] or glob.glob("/dev/cu.usbserial*") + glob.glob("/dev/cu.SLAB*")
if not ports:
    sys.exit("No CP2102 found. Plug it in, or pass the port: python3 serial_log.py /dev/cu.xxx")
name = time.strftime("brevia_log_%Y%m%d_%H%M%S.csv")
print(f"Logging {ports[0]} to {name}")
with serial.Serial(ports[0], 115200, timeout=1) as s, open(name, "w") as f:
    while True:
        line = s.readline().decode(errors="replace").strip()
        if not line:
            continue
        f.write(f"{time.strftime('%H:%M:%S')},{line}\n"); f.flush()
        if line.startswith("R,"):
            f = line.split(",")
            if len(f) >= 11:   # validation build
                _, trial, lab, base, peak, rise, ratio, tpk, dip, bac, drift = f[:11]
                print(f"TEST {trial} {lab}: base {base} peak {peak} rise {rise} ratio {int(ratio)/1000:.3f} "
                      f"t_peak {int(tpk)/1000:.1f}s dip {dip} drift {drift}")
            else:              # demo build
                _, trial, base, peak, rise, ratio, mgl, bac = f[:8]
                print(f"TRIAL {trial}: base {base} peak {peak} rise {rise} ratio {int(ratio)/1000:.3f} "
                      f"est BAC {int(bac)/1000:.3f}")
        elif line.startswith("C,"):
            f = line.split(",")
            print(f"  recovered in {int(f[2])/1000:.0f} s. READY")
        elif line.startswith("W,"):
            f = line.split(",")
            print(f"Warm-up done after {f[1]} s, clean-air FLT {f[2]}")
        elif line.startswith("B,"):
            print(f"  test {line.split(',')[1]} started")
