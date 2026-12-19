"""PPK2 energy capture for the pqble peripheral (ampere-meter mode).

Wiring (peripheral DK 1050207830, SB40 cut):
  PPK2 VIN -> P22 VDD, VOUT -> P22 VDD_nRF, GND -> DK GND
  logic D0 -> P1.08 (handshake window), D1 -> P1.07 (crypto active), VCC -> DK VDD

What it does:
  1. finds the PPK2, selects ampere-meter mode, turns the DUT path on, starts sampling (100 kS/s)
  2. optionally resets the boards (peripheral first, then central) with nrfutil
  3. logs the central's console (COM8) in parallel; stops when it prints "ALL DONE"
     (plus a short tail) or after --seconds
  4. decodes current (uA) and the logic channels, saves a compressed trace (.npz),
     and writes per-handshake energy (D0 high windows) to CSV

Energy = V * integral(I dt). In ampere-meter mode the PPK2 does not measure voltage, so
V is given with --vdd (DK VDD, 3.0 V nominal; measured value should be passed).
"""
import argparse
import csv
import subprocess
import sys
import threading
import time
from pathlib import Path

import numpy as np
import serial
sys.path.insert(0, str(__import__('pathlib').Path(__file__).resolve().parent / 'pylib'))
from ppk2_api.ppk2_api import PPK2_API

FS = 100_000  # PPK2 sample rate
DT = 1.0 / FS


def find_ppk2():
    devs = []
    for _ in range(20):  # the port can vanish briefly right after another process closes it
        devs = PPK2_API.list_devices()
        if devs:
            break
        time.sleep(0.5)
    if not devs:
        sys.exit("PPK2 not found (is it plugged in by USB DATA/POWER, and the Power Profiler app closed?)")
    d = devs[0]
    return d[0] if isinstance(d, (list, tuple)) else d


class Console(threading.Thread):
    def __init__(self, port, t0):
        super().__init__(daemon=True)
        self.port, self.t0, self.lines, self.stop_flag, self.done_at = port, t0, [], False, None

    def run(self):
        try:
            s = serial.Serial(self.port, 115200, timeout=0.05)
        except Exception as e:  # noqa: BLE001
            self.lines.append((0.0, f"<console open failed: {e}>"))
            return
        buf = b""
        while not self.stop_flag:
            buf += s.read(4096)
            while b"\n" in buf:
                line, buf = buf.split(b"\n", 1)
                t = time.perf_counter() - self.t0
                txt = line.decode(errors="replace").rstrip("\r")
                self.lines.append((t, txt))
                if "ALL DONE" in txt and self.done_at is None:
                    self.done_at = t
        s.close()


def reset(nrfutil, sn):
    return subprocess.run([nrfutil, "device", "reset", "--serial-number", sn],
                          capture_output=True, text=True).returncode


def windows(bits):
    """start/end sample indices of runs where bits == 1"""
    b = np.concatenate(([0], bits.astype(np.int8), [0]))
    d = np.diff(b)
    return np.flatnonzero(d == 1), np.flatnonzero(d == -1)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", required=True, help="output prefix (no extension)")
    ap.add_argument("--seconds", type=float, default=10)
    ap.add_argument("--tail", type=float, default=1.5, help="seconds to keep after ALL DONE")
    ap.add_argument("--vdd", type=float, default=3.0)
    ap.add_argument("--reset", action="store_true", help="reset peripheral then central at t=1 s")
    ap.add_argument("--nrfutil", default="nrfutil")
    ap.add_argument("--psn", default="1050207830")
    ap.add_argument("--csn", default="1050221870")
    ap.add_argument("--console", default="COM8")
    ap.add_argument("--label", default="")
    a = ap.parse_args()

    port = find_ppk2()
    ppk = PPK2_API(port, timeout=1, write_timeout=1, exclusive=True)
    ppk.get_modifiers()
    ppk.use_ampere_meter()
    ppk.set_source_voltage(int(a.vdd * 1000))  # reference for the calibration terms
    ppk.toggle_DUT_power("ON")
    time.sleep(0.3)

    raw = bytearray()
    t0 = time.perf_counter()
    con = Console(a.console, t0) if a.console else None
    if con:
        con.start()
    ppk.start_measuring()
    did_reset = False
    end = t0 + a.seconds
    while True:
        now = time.perf_counter()
        chunk = ppk.get_data()
        if chunk:
            raw += chunk
        if a.reset and not did_reset and now - t0 > 1.0:
            reset(a.nrfutil, a.psn)
            time.sleep(0.3)
            reset(a.nrfutil, a.csn)
            did_reset = True
        if now > end:
            break
        if con and con.done_at is not None and now - t0 > con.done_at + a.tail:
            break
        if not chunk:
            time.sleep(0.001)
    ppk.stop_measuring()
    time.sleep(0.2)
    while True:
        chunk = ppk.get_data()
        if not chunk:
            break
        raw += chunk
    if con:
        con.stop_flag = True
        con.join(1)
    wall = time.perf_counter() - t0
    # leave the DUT path ON (no OFF command): with SB40 cut the nRF has no other supply
    ppk.ser.close()
    samples, digital = ppk.get_samples(bytes(raw))  # offline decode, same calibration
    cur = np.asarray(samples, dtype=np.float64)  # uA
    dig = np.asarray(digital, dtype=np.uint8)
    n = min(len(cur), len(dig))
    cur, dig = cur[:n], dig[:n]
    d0 = (dig & 1).astype(bool)
    d1 = ((dig >> 1) & 1).astype(bool)

    out = Path(a.out)
    out.parent.mkdir(parents=True, exist_ok=True)
    np.savez_compressed(out.with_suffix(".npz"), current_uA=cur.astype(np.float32), digital=dig,
                        fs=FS, vdd=a.vdd)
    if con:
        with out.with_name(out.name + "_console.txt").open("w", encoding="utf-8") as f:
            for t, line in con.lines:
                f.write(f"{t:8.3f} C| {line}\n")

    st, en = windows(d0)
    # drop glitches: windows shorter than 5 ms or touching the capture start (first
    # sample after start-up reads 0xFF)
    keep = [(s, e) for s, e in zip(st, en) if (e - s) * DT >= 0.005 and s > 0]
    st = np.array([k[0] for k in keep], dtype=int)
    en = np.array([k[1] for k in keep], dtype=int)
    rows = []
    outside = np.ones(n, dtype=bool)
    for i, (s, e) in enumerate(zip(st, en)):
        seg = cur[s:e]
        cr = d1[s:e]
        q_uc = seg.sum() * DT  # uC
        q_crypto = seg[cr].sum() * DT
        rows.append({
            "hs": i, "t_start_s": round(s * DT, 6), "dur_ms": round((e - s) * DT * 1e3, 3),
            "crypto_ms": round(cr.sum() * DT * 1e3, 3),
            "charge_uC": round(q_uc, 3), "energy_uJ": round(q_uc * a.vdd, 3),
            "crypto_energy_uJ": round(q_crypto * a.vdd, 3),
            "other_energy_uJ": round((q_uc - q_crypto) * a.vdd, 3),
            "mean_uA": round(seg.mean(), 2), "peak_uA": round(seg.max(), 1),
            "crypto_mean_uA": round(seg[cr].mean(), 2) if cr.any() else 0,
            "other_mean_uA": round(seg[~cr].mean(), 2) if (~cr).any() else 0,
        })
        outside[max(0, s - FS // 20):min(n, e + FS // 20)] = False
    with out.with_suffix(".csv").open("w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=list(rows[0].keys()) if rows else ["hs"])
        w.writeheader()
        w.writerows(rows)

    # summary
    tot = n * DT
    print(f"PPK2 {port}: {n} samples = {tot:.2f} s (wall {wall:.2f} s, expected rate check "
          f"{n / max(wall, 1e-9):.0f} S/s), VDD {a.vdd} V")
    print(f"overall mean {cur.mean():.1f} uA, max {cur.max():.0f} uA, min {cur.min():.1f} uA")
    print(f"logic D0 high {d0.mean() * 100:.2f}% ({len(st)} windows), D1 high {d1.mean() * 100:.2f}%")
    if outside.any():
        # idle while connected: the last 40 % of the capture outside any window
        tail = outside.copy()
        tail[: int(n * 0.6)] = False
        if tail.any():
            print(f"idle (outside windows, last 40% of capture) mean {cur[tail].mean():.1f} uA")
    if rows:
        e = np.array([r["energy_uJ"] for r in rows])
        print(f"handshakes {len(rows)}: energy mean {e.mean():.1f} uJ sd {e.std(ddof=1) if len(e) > 1 else 0:.1f} "
              f"median {np.median(e):.1f} p95 {np.percentile(e, 95):.1f}")
        for r in rows[:5]:
            print("  ", r)
    if con:
        oks = sum(1 for _, l in con.lines if "HS run=" in l and " OK " in l)
        fails = sum(1 for _, l in con.lines if "HS run=" in l and "FAIL" in l)
        print(f"central console: {oks} OK, {fails} FAIL")


if __name__ == "__main__":
    main()
