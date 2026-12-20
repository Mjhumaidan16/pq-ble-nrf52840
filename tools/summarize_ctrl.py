"""Summarize ctrl_bench logs (logs/ext/ctrl_*.txt) into logs/ext/ctrl_summary.md."""
import glob, os, statistics as st, sys
ROOT = os.path.join(os.path.dirname(__file__), "..", "logs")
BLE = len(sys.argv) > 1 and sys.argv[1] == "ble"  # BLE runs: logs/ext_ctrl_*.txt (peripheral lines "t P| CSV_L,...")
L = os.path.join(ROOT, "ext")
PAT = os.path.join(ROOT, "ext_ctrl_*.txt") if BLE else os.path.join(L, "ctrl_*.txt")
rows = []
for f in sorted(glob.glob(PAT)):
    name = os.path.basename(f)[:-4]
    if name.startswith("ctrl_summary"): continue
    txt = open(f, encoding="utf-8-sig", errors="replace").read()
    W, H, I, hdr = [], [], [], ""
    for ln in txt.splitlines():
        if "P|" in ln: ln = ln.split("P|", 1)[1]
        if "CSV_L," in ln: ln = ln[ln.index("CSV_L,"):]
        if "CTRL hz" in ln: ln = ln[ln.index("CTRL hz"):]
        p = ln.strip().split(",")
        if ln.startswith("CTRL "): hdr = ln.strip()
        if p[0] == "CSV_W": W.append(int(p[2]))
        if BLE and p[0] == "CSV_L" and len(p) >= 13:
            v = [int(x) for x in p[3:]]
            (H if p[2] == "hs" else I).append(v)
        elif p[0] == "CSV_L" and p[1] != "0":
            v = [int(x) for x in p[3:]]
            (H if p[2] == "hs" else I).append(v)
    if BLE:
        import csv
        r = list(csv.reader(open(f[:-4] + ".csv")))
        k = r[0].index("e2e_us"); W = [int(x[k]) for x in r[1:] if x[2] == "1"]
        done = True
    if not W or not H: continue
    def agg(X):
        t = sum(x[0] for x in X); m = sum(x[1] for x in X); o = sum(x[2] for x in X)
        return dict(ticks=t, miss=m, over=o, missrate=100.0*m/max(1, t+o),
                    lat=max(x[3] for x in X), mean=st.mean(x[4] for x in X),
                    p99=max(x[5] for x in X), p999=max(x[6] for x in X), mx=max(x[7] for x in X),
                    iae=st.mean(x[8] for x in X), gap=max(x[9] for x in X) if len(X[0])>9 else 0)
    h, i = agg(H), agg(I)
    rows.append((name, len(W), st.mean(W)/1000, max(W)/1000, h, i, hdr, ("=== done ===" in txt) or BLE))
out = ["| build | runs | crypto ms (mean/max) | hs ticks | hs misses (rate) | hs lost ticks | hs resp mean/p99/max us | longest actuator gap hs/idle ms | idle misses | idle resp max us | IAE hs/idle (x1e-6) |",
       "|---|---|---|---|---|---|---|---|---|---|---|"]
for n, r, cm, cx, h, i, hdr, done in rows:
    out.append(f"| {n}{'' if done else ' (incomplete)'} | {r} | {cm:.1f} / {cx:.1f} | {h['ticks']} | {h['miss']} ({h['missrate']:.1f}%) | {h['over']} | "
               f"{h['mean']:.0f} / {h['p99']} / {h['mx']} | {h['gap']/1000:.1f} / {i['gap']/1000:.1f} | {i['miss']} | {i['mx']} | {h['iae']:.0f} / {i['iae']:.0f} |")
s = "\n".join(out)
open(os.path.join(L, "ctrl_ble_summary.md" if BLE else "ctrl_summary.md"), "w").write(s + "\n")
print(s)
