"""Summarise the packet-loss / interference runs in logs/rob (written by tools/run_rob.ps1).

Usage: python summarize_rob.py [logs/rob] [vdd_measured=2.974]
Per condition (energy_cfgC_rob_<cond>.*):
  completion  = handshakes OK / handshakes attempted (every attempt is kept, failures included)
  time        = central end-to-end handshake time of the OK runs (CSV_C e2e_us)
  energy      = PPK2 energy of the peripheral per handshake window, matched to the central's run by time
  radio       = link-layer counts from the SoftDevice Controller QoS connection event reports, central side
                (packets the central received from the peripheral): CRC errors / all received = packet
                error rate, NAKs, receive timeouts, RSSI, channels with the most CRC errors.
Writes rob_summary.md and rob_summary.csv in the same folder.
"""
import csv
import re
import sys
from pathlib import Path

import numpy as np

CSV_C_HDR = ("cfg,run,ok,abort,att_mtu,frag,ll_tx,ll_rx,phy,interval_us,encaps_cyc,kdf_cyc,verify_cyc,rng_cyc,"
             "pk_wait_us,pk_rx_us,pk_frags,ct_frags,ct_queue_us,confirm_wait_us,e2e_us").split(",")
CSV_R_HDR = "role,run,events,crc_ok,crc_err,nak,rx_timeouts,per_ppm,rssi_dbm,tx_dbm".split(",")


def q(v, p):
    return float(np.percentile(v, p)) if len(v) else float("nan")


def parse_console(path):
    runs, rf, rch, recon, lost, summary = {}, {}, {}, [], 0, None
    dropped = 0
    scan_rssi = []
    for line in path.read_text(encoding="utf-8", errors="replace").splitlines():
        m = re.match(r"\s*([\d.]+) C\| (.*)$", line)
        if not m:
            continue
        t, txt = float(m.group(1)), m.group(2).strip()
        if txt.startswith("CSV_C,") and not txt.startswith("CSV_C,cfg"):
            v = txt.split(",")[1:]
            r = dict(zip(CSV_C_HDR, v))
            r["t"] = t
            runs[int(r["run"])] = r
        elif txt.startswith("CSV_R,"):
            r = dict(zip(CSV_R_HDR, txt.split(",")[1:]))
            rf[int(r["run"])] = {k: (int(x) if k != "role" else x) for k, x in r.items()}
        elif txt.startswith("CSV_RCH,"):
            v = txt.split(",")
            rch[int(v[2])] = [int(x) for x in v[3:]]
        elif "RECONNECTED" in txt:
            mm = re.search(r"after (\d+) ms", txt)
            recon.append(int(mm.group(1)) if mm else 0)
        elif "found pqble peripheral" in txt and "rssi" in txt:
            scan_rssi.append(int(txt.rsplit("rssi", 1)[1]))
        elif "LINK LOST" in txt:
            lost += 1
        elif "SUMMARY" in txt:
            summary = txt
        mm = re.search(r"--- (\d+) messages dropped ---", txt)
        if mm:
            dropped += int(mm.group(1))
    return runs, rf, rch, recon, lost, summary, dropped, scan_rssi


def match_energy(runs, ecsv, scale):
    """map central run -> peripheral energy window (window end just before the central's CSV line)."""
    if not ecsv.exists():
        return {}, []
    wins = [(float(r["t_start_s"]) + float(r["dur_ms"]) / 1000, float(r["energy_uJ"]) * scale / 1000)
            for r in csv.DictReader(ecsv.open())]
    # the console time stamps lag the PPK2 clock by a constant (~0.7 s, USB serial); find it first
    tc = [r["t"] for r in runs.values()]
    te = np.array([w[0] for w in wins])
    if not len(te) or not tc:
        return {}, [e for _, e in wins]
    best_o, best_n = 0.0, -1
    for o in np.arange(-0.5, 2.0, 0.01):
        n = sum(1 for t in tc if np.min(np.abs(te - (t - o))) < 0.1)
        if n > best_n:
            best_o, best_n = o, n
    out, used = {}, set()
    for run, r in sorted(runs.items()):
        k = int(np.argmin(np.abs(te - (r["t"] - best_o))))
        if abs(te[k] - (r["t"] - best_o)) < 0.15 and k not in used:
            used.add(k)
            out[run] = wins[k][1]
    return out, [e for _, e in wins]


def main(d, vdd_meas):
    d = Path(d)
    scale = vdd_meas / 3.0
    notes = {}
    cf = d / "conditions.csv"
    if cf.exists():
        for r in csv.DictReader(cf.open()):
            notes[r["cond"]] = r
    rows = []
    for con in sorted(d.glob("energy_cfgC_rob_*_console.txt")):
        cond = con.name[len("energy_cfgC_rob_"):-len("_console.txt")]
        runs, rf, rch, recon, lost, summary, dropped, scan_rssi = parse_console(con)
        planned = int(notes.get(cond, {}).get("runs", 30) or 30)
        if len(runs) < planned:
            print(f"WARNING {cond}: only {len(runs)} of {planned} attempts finished (capture time limit?)")
        sm = re.search(r"runs=(\d+) ok=(\d+)", summary or "")
        if dropped or (sm and int(sm.group(1)) != len(runs)):
            print(f"WARNING {cond}: {dropped} log lines dropped on the central, {len(runs)} result rows parsed, "
                  f"firmware summary: {summary}. Results for this condition are incomplete; rerun it.")
        en, allwin = match_energy(runs, d / f"energy_cfgC_rob_{cond}.csv", scale)
        ok = [r for r in runs.values() if r["ok"] == "1"]
        e2e = np.array([int(r["e2e_us"]) / 1000 for r in ok])
        e_ok = np.array([en[int(r["run"])] for r in ok if int(r["run"]) in en])
        fails = {}
        for r in runs.values():
            if r["ok"] != "1":
                fails[r["abort"]] = fails.get(r["abort"], 0) + 1
        crc_ok = sum(x["crc_ok"] for x in rf.values())
        crc_err = sum(x["crc_err"] for x in rf.values())
        rssi = [x["rssi_dbm"] for x in rf.values() if x["rssi_dbm"] != 127]
        ch = np.sum(np.array(list(rch.values())), axis=0) if rch else np.zeros(37, dtype=int)
        top = ", ".join(f"ch{i}:{int(ch[i])}" for i in np.argsort(ch)[::-1][:4] if ch[i] > 0) or "-"
        tx = next(iter(rf.values()))["tx_dbm"] if rf else notes.get(cond, {}).get("tx_dbm", "")
        attempted = len(runs)
        rows.append({
            "cond": cond, "tx_dbm": tx, "note": notes.get(cond, {}).get("note", ""),
            "attempted": attempted, "ok": len(ok),
            "completion_pct": round(100 * len(ok) / attempted, 1) if attempted else 0,
            "fail_codes": ";".join(f"{k}x{v}" for k, v in sorted(fails.items())),
            "disconnects": lost, "reconnect_ms_mean": round(float(np.mean(recon)), 0) if recon else "",
            "e2e_ms_mean": round(float(e2e.mean()), 1) if len(e2e) else "",
            "e2e_ms_median": round(q(e2e, 50), 1) if len(e2e) else "",
            "e2e_ms_p95": round(q(e2e, 95), 1) if len(e2e) else "",
            "e2e_ms_max": round(float(e2e.max()), 1) if len(e2e) else "",
            "energy_mJ_mean": round(float(e_ok.mean()), 3) if len(e_ok) else "",
            "energy_mJ_median": round(q(e_ok, 50), 3) if len(e_ok) else "",
            "energy_mJ_p95": round(q(e_ok, 95), 3) if len(e_ok) else "",
            "energy_matched": f"{len(e_ok)}/{len(ok)} (windows {len(allwin)})",
            "rx_packets": crc_ok + crc_err, "crc_err": crc_err,
            "per_pct": round(100 * crc_err / (crc_ok + crc_err), 3) if crc_ok + crc_err else "",
            "naks": sum(x["nak"] for x in rf.values()),
            "rx_timeouts": sum(x["rx_timeouts"] for x in rf.values()),
            "conn_events": sum(x["events"] for x in rf.values()),
            "rssi_median_dbm": round(q(rssi, 50), 0) if rssi else "",
            "rssi_min_dbm": min(rssi) if rssi else "",
            "worst_channels": top,
            "scan_rssi_median_dbm": round(q(scan_rssi, 50), 0) if scan_rssi else "",
            "log_dropped": dropped, "fw_summary": summary or "",
        })
    if not rows:
        print("no runs in", d)
        return
    with (d / "rob_summary.csv").open("w", newline="") as fh:
        w = csv.DictWriter(fh, fieldnames=list(rows[0].keys()))
        w.writeheader()
        w.writerows(rows)
    md = ["| Condition | TX dBm | RSSI median (min) / at connect | completion | e2e ms mean / p95 / max | energy mJ mean / p95 "
          "| packet error rate (CRC) | NAKs | RX timeouts | disconnects | worst channels |",
          "|---|---|---|---|---|---|---|---|---|---|---|"]
    for r in rows:
        md.append(f"| {r['cond']} | {r['tx_dbm']} | {r['rssi_median_dbm']} ({r['rssi_min_dbm']}) / {r['scan_rssi_median_dbm']} | "
                  f"{r['ok']}/{r['attempted']} ({r['completion_pct']}%) | {r['e2e_ms_mean']} / {r['e2e_ms_p95']} / "
                  f"{r['e2e_ms_max']} | {r['energy_mJ_mean']} / {r['energy_mJ_p95']} | "
                  f"{r['per_pct']}% ({r['crc_err']}/{r['rx_packets']}) | {r['naks']} | {r['rx_timeouts']} | "
                  f"{r['disconnects']} | {r['worst_channels']} |")
    md.append("")
    md.append(f"Setting C, thesis baseline crypto. Energy: peripheral nRF52840 per handshake (PPK2, rescaled to VDD "
              f"{vdd_meas} V), OK runs only. Radio counts: SoftDevice Controller QoS connection event reports on "
              f"the central, i.e. link-layer packets received from the peripheral; BLE retransmits every bad "
              f"packet, so errors cost time and energy rather than data. Failed attempts stay in the completion rate. "
              f"RSSI 'at connect' = advertising RSSI seen when the central (re)connected. Fail codes: 1 timeout, "
              f"6 send failed because the link dropped, 129 peer timed out.")
    for r in rows:
        if r["note"] or r["fail_codes"]:
            md.append(f"- {r['cond']}: {r['note']}" + (f" (fail codes {r['fail_codes']})" if r["fail_codes"] else ""))
    lay = d / "bench_layout.md"
    if lay.exists():
        md += ["", lay.read_text(encoding="utf-8").strip()]
    (d / "rob_summary.md").write_text("\n".join(md) + "\n", encoding="utf-8")
    print("\n".join(md))


if __name__ == "__main__":
    main(sys.argv[1] if len(sys.argv) > 1 else "logs/rob",
         float(sys.argv[2]) if len(sys.argv) > 2 else 2.974)
