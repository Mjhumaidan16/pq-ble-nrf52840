"""Summarise logs/energy/energy_cfg*.csv (one row per handshake window, P1.08 high).

Usage: python summarize_energy.py <logs/energy dir> [vdd_measured]
If a measured VDD is given, energies (computed at the capture's --vdd, 3.0 V) are rescaled.
Writes energy_summary.csv and energy_summary.md next to the inputs.
"""
import csv
import re
import statistics as st
import sys
from pathlib import Path

import numpy as np


def stats(v):
    v = np.asarray(v, dtype=float)
    if len(v) == 0:
        return None
    return {"n": len(v), "mean": v.mean(), "sd": v.std(ddof=1) if len(v) > 1 else 0.0,
            "median": float(np.median(v)), "p95": float(np.percentile(v, 95)),
            "min": v.min(), "max": v.max()}


def main(d, vdd_meas=None):
    d = Path(d)
    out_rows, md = [], [
        "| Cfg | handshakes (PPK2 / central OK) | window ms (mean) | energy mJ mean ± sd | median | p95 | crypto mJ (share) | radio/wait mJ | crypto ms | idle µA |",
        "|---|---|---|---|---|---|---|---|---|---|"]
    for f in sorted(d.glob("energy_cfg*.csv")):
        cfg = f.stem.replace("energy_cfg", "")
        rows = list(csv.DictReader(f.open()))
        scale = (vdd_meas / 3.0) if vdd_meas else 1.0
        e = [float(r["energy_uJ"]) * scale / 1000 for r in rows]
        ec = [float(r["crypto_energy_uJ"]) * scale / 1000 for r in rows]
        eo = [float(r["other_energy_uJ"]) * scale / 1000 for r in rows]
        dur = [float(r["dur_ms"]) for r in rows]
        cms = [float(r["crypto_ms"]) for r in rows]
        con = d / f"{f.stem}_console.txt"
        ok = 0
        if con.exists():
            ok = sum(1 for l in con.read_text(encoding="utf-8", errors="replace").splitlines()
                     if "HS run=" in l and " OK " in l)
        idle = ""
        npz = d / f"{f.stem}.npz"
        if npz.exists():
            z = np.load(npz)
            c, dig = z["current_uA"], z["digital"]
            n = len(c)
            tail = slice(int(n * 0.0), n)
            # idle = samples with D0 low, after the first handshake, excluding 50 ms around windows
            d0 = (dig & 1).astype(bool)
            first = np.argmax(d0) if d0.any() else n
            mask = ~d0
            mask[:first] = False
            k = np.convolve(d0.astype(np.int8), np.ones(10001, dtype=np.int8), "same") > 0
            mask &= ~k
            idle = f"{c[mask].mean():.1f}" if mask.any() else ""
        s, sc, so, sd_, scm = stats(e), stats(ec), stats(eo), stats(dur), stats(cms)
        for name, x in (("energy_mJ", s), ("crypto_energy_mJ", sc), ("other_energy_mJ", so),
                        ("window_ms", sd_), ("crypto_ms", scm)):
            if x:
                out_rows.append({"cfg": cfg, "metric": name, **{k: round(v, 4) if isinstance(v, float) else v
                                                               for k, v in x.items()}})
        if s:
            md.append(f"| {cfg} | {s['n']} / {ok} | {sd_['mean']:.1f} | {s['mean']:.3f} ± {s['sd']:.3f} | "
                      f"{s['median']:.3f} | {s['p95']:.3f} | {sc['mean']:.3f} ({sc['mean'] / s['mean'] * 100:.0f}%) | "
                      f"{so['mean']:.3f} | {scm['mean']:.1f} | {idle} |")
    with (d / "energy_summary.csv").open("w", newline="") as fh:
        w = csv.DictWriter(fh, fieldnames=["cfg", "metric", "n", "mean", "sd", "median", "p95", "min", "max"])
        w.writeheader()
        w.writerows(out_rows)
    note = f"VDD {'measured ' + str(vdd_meas) if vdd_meas else 'nominal 3.0'} V; nRF52840 only (SB40 cut, PPK2 ampere-meter, 100 kS/s)."
    (d / "energy_summary.md").write_text("\n".join(md) + "\n\n" + note + "\n", encoding="utf-8")
    print("\n".join(md))
    print(note)


if __name__ == "__main__":
    main(sys.argv[1] if len(sys.argv) > 1 else "logs/energy",
         float(sys.argv[2]) if len(sys.argv) > 2 else None)
