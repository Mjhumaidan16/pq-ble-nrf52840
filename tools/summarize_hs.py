"""Summarise logs/hs_cfg*.csv into logs/hs_summary.csv and a markdown table.

Usage: python summarize_hs.py <logs dir>
Cycle counts are converted at 64 MHz. Statistics over successful runs only;
completion = ok runs / rows.
"""
import csv
import math
import statistics as st
import sys
from pathlib import Path

CPU_HZ = 64_000_000

FIELDS = [  # (label, column, scale) scale converts to ms
    ("e2e_central_ms", "e2e_us", 1e-3),
    ("e2e_peripheral_ms", "p_e2e_us", 1e-3),
    ("keygen_ms", "p_keygen_cyc", 1e3 / CPU_HZ),
    ("encaps_ms", "encaps_cyc", 1e3 / CPU_HZ),
    ("decaps_ms", "p_decaps_cyc", 1e3 / CPU_HZ),
    ("kdf_ms", "kdf_cyc", 1e3 / CPU_HZ),
    ("pk_wait_ms", "pk_wait_us", 1e-3),
    ("pk_rx_ms", "pk_rx_us", 1e-3),
    ("ct_rx_ms", "p_ct_rx_us", 1e-3),
    ("confirm_wait_ms", "confirm_wait_us", 1e-3),
]


def describe(vals):
    n = len(vals)
    if n == 0:
        return {}
    mean = st.fmean(vals)
    sd = st.stdev(vals) if n > 1 else 0.0
    ci = 1.96 * sd / math.sqrt(n) if n > 1 else 0.0
    return {"n": n, "mean": mean, "sd": sd, "median": st.median(vals),
            "min": min(vals), "max": max(vals), "ci95": ci}


def main(logdir):
    logdir = Path(logdir)
    rows_out = []
    md = ["| file | cfg | MTU | LL | frag | PK/CT frags | runs | ok | e2e C ms (mean ± sd) | median | min–max | keygen | encaps | decaps | PK rx ms | CT rx ms |",
          "|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|"]
    for f in sorted(logdir.glob("hs_cfg*.csv")):
        with f.open() as fh:
            rows = list(csv.DictReader(fh))
        if not rows:
            continue
        ok = [r for r in rows if r["ok"] == "1" and r.get("p_ok") == "1"]
        r0 = rows[0]
        stats = {}
        for label, col, scale in FIELDS:
            vals = [float(r[col]) * scale for r in ok if r.get(col) not in (None, "")]
            stats[label] = describe(vals)
            d = stats[label]
            if d:
                rows_out.append({"file": f.name, "cfg": r0["cfg"], "metric": label,
                                 **{k: (round(v, 3) if isinstance(v, float) else v) for k, v in d.items()},
                                 "runs": len(rows), "ok": len(ok)})
        e = stats["e2e_central_ms"]
        def m(k):
            d = stats[k]
            return f"{d['mean']:.1f}" if d else "-"
        md.append(f"| {f.stem} | {r0['cfg']} | {r0['att_mtu']} | {r0['ll_tx']} | {r0['frag']} | "
                  f"{r0['pk_frags']}/{r0['ct_frags']} | {len(rows)} | {len(ok)} | "
                  f"{e['mean']:.1f} ± {e['sd']:.1f} | {e['median']:.1f} | {e['min']:.1f}–{e['max']:.1f} | "
                  f"{m('keygen_ms')} | {m('encaps_ms')} | {m('decaps_ms')} | {m('pk_rx_ms')} | {m('ct_rx_ms')} |"
                  if e else f"| {f.stem} | {r0['cfg']} | | | | | {len(rows)} | {len(ok)} | | | | | | | | |")
    out = logdir / "hs_summary.csv"
    with out.open("w", newline="") as fh:
        w = csv.DictWriter(fh, fieldnames=["file", "cfg", "metric", "n", "mean", "sd", "median",
                                           "min", "max", "ci95", "runs", "ok"])
        w.writeheader()
        w.writerows(rows_out)
    (logdir / "hs_summary.md").write_text("\n".join(md) + "\n")
    print("\n".join(md))


if __name__ == "__main__":
    main(sys.argv[1] if len(sys.argv) > 1 else "logs")
