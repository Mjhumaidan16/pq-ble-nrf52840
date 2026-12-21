# Demo run guide: extensions and control-loop experiment

Post-Quantum Key Establishment over Bluetooth Low Energy on Constrained Microcontrollers.
This guide reruns every extension experiment on branch `extensions`. Everything runs from **Windows PowerShell** on this PC.
Each step lists the command, how long it takes, where the output goes and what to screenshot.

All demo commands use names that start with `demo` (or contain `demo`). That way the paper's results in `logs/` are never overwritten.

---

## 0. One-time setup (every new PowerShell window)

```powershell
cd C:\Users\mjhum\Downloads\Reserach\pqble
git checkout extensions
. .\tools\ncs_env.ps1
$env:ZEPHYR_BASE = "C:\ncs\v3.4.3\zephyr"
$py = "C:\ncs\toolchains\5f5ef0cea0\opt\bin\python.exe"
```

Check that all three devices are visible:

```powershell
nrfutil device list
```

You should see three devices:

| Serial | What it is | Role | Port |
|---|---|---|---|
| 1050207830 | nRF52840 DK | **peripheral** (responder, the measured board) | COM6 |
| 1050221870 | nRF52840 DK | **central** (initiator) | COM8 |
| C845E17F29BD | PPK2 | power meter | COM9 |

**Screenshot 0:** the `nrfutil device list` output.

### Wiring (peripheral board …7830)
SB40 is cut on this board, so **P22 is its only power path**. Something must always connect the two P22 pins.

- **Energy and BLE runs (sections 4–7):** cap OFF P22. The PPK2 red wire (VIN) and brown wire (VOUT) go on the two P22 pins. Logic port: D0 → P1.08 (handshake marker), D1 → P1.07 (crypto marker), D2 → P1.06 (control tick), GND → GND, VCC → VDD.
- **Without the PPK2:** put the small black jumper cap back on P22. If you forget, the board looks dead and every flash fails with "SELECT register failed".
- The scripts switch the PPK2 power on and off themselves, so the peripheral looks off between runs. That is normal.
- **The Power Profiler app must be closed** while any script runs, because it locks the PPK2.

**Screenshot 1:** a photo of the wiring: P22 close-up, the logic port, and the whole bench.

---

## 1. X25519: CryptoCell CC310 hardware vs software (one board, about 2 min each)

These benches run on the **central board (…1870)** with `-Central`, so the PPK2 is not needed. Each command builds `xwing_test` with one X25519 backend, flashes it, and saves the console to `logs\ext\<Name>.txt`.

```powershell
.\tools\run_xwing_bench.ps1 -Name demo_x25519_monocypher -Central
.\tools\run_xwing_bench.ps1 -Name demo_x25519_oberon -Conf x25519_oberon.conf -Central
.\tools\run_xwing_bench.ps1 -Name demo_x25519_cc3xx -Conf x25519_cc3xx.conf -Central
```

Read the results:

```powershell
Select-String -Path logs\ext\demo_x25519_*.txt -Pattern "X25519 backend|VECTOR|BENCH,(x25519|xwing_)"
```

What to look for:
- Every `VECTOR n: PASS`: the X-Wing test vectors match.
- `BENCH,x25519,...` in the `ms_avg` column: about 28.3 ms for Monocypher and 12.0 ms for Oberon. CC310 is about 23.6 ms cold and 11.7 ms for `x25519_warm`.
- The CC3XX run also prints `psa_import_destroy` (about 11.8 ms). That is the hidden cost of the hardware path.

**Screenshot 2:** the `Select-String` output with the three backends' `BENCH,x25519` lines side by side.

## 2. ML-KEM-768: Oberon vs reference PQClean (one board, about 2 min each)

```powershell
.\tools\run_xwing_bench.ps1 -Name demo_mlkem_oberon -Conf mlkem_oberon.conf -Central
.\tools\run_xwing_bench.ps1 -Name demo_oberon_both -Conf mlkem_oberon.conf,x25519_oberon.conf -Central
Select-String -Path logs\ext\demo_x25519_monocypher.txt,logs\ext\demo_mlkem_oberon.txt,logs\ext\demo_oberon_both.txt -Pattern "BENCH,(mlkem768|xwing_)"
```

What to look for: `mlkem768_*` drops from about 24/27/31 ms to about 10/10/11 ms. The `stack_bytes` column drops from about 14,500 to about 2,700. All-Oberon `xwing_keygen` / `xwing_encaps` / `xwing_decaps_expanded` come out at about 22.7 / 34.9 / 23.6 ms.

**Screenshot 3:** reference vs Oberon `BENCH` lines, including the `stack_bytes` column.

## 3. Post-quantum authentication: ML-DSA-44 and PSK primitive costs (one board, about 3 min)

```powershell
.\tools\run_xwing_bench.ps1 -Name demo_auth_bench -App auth_bench -Central -Timeout 240
Select-String -Path logs\ext\demo_auth_bench.txt -Pattern "PASS|^BENCH"
```

What to look for:
- The PASS line: the s/m/f signatures agree, verify works and a tampered signature is rejected.
- `mldsa44_sign_f` averages about 64 ms (`ms_avg`) with a long tail (`cyc_p95` about 2.7× `cyc_med`).
- `mldsa44_verify_m` takes about 23 ms, and `hmac_sha3_256_32B` (the whole PSK cost) about 1.5 ms.
- The `SAMPLES,` lines are the 100 raw signing times, for a histogram.

**Screenshot 4:** the `BENCH` lines of `demo_auth_bench.txt`.

---

From here on, both boards are used and the peripheral is powered by the PPK2. Wiring as in section 0, cap OFF.

## 4. Full BLE handshake with live serial (both boards, about 4 min each)

`run_hs.ps1` builds the **peripheral** app for …7830 and the **central** app for …1870 and flashes both. It captures both consoles and merges the per-handshake CSV. `-Hold` powers the peripheral from the PPK2 during the run.

```powershell
.\tools\run_hs.ps1 -Cfg C -Runs 10 -Hold -Extra mlkem_oberon.conf,x25519_oberon.conf -Tag demo_hs_all_oberon
.\tools\run_hs.ps1 -Cfg C -Runs 10 -Hold -Extra mlkem_oberon.conf,x25519_oberon.conf,auth_sigp.conf -Tag demo_hs_sigp
.\tools\run_hs.ps1 -Cfg C -Runs 10 -Hold -Extra x25519_cc3xx.conf -Tag demo_hs_cc310
```

The script prints `build ... OK` with the FLASH/RAM size of each app, `flash peripheral -> 1050207830 OK` and `flash central -> 1050221870 OK`. Finally it prints `[C] SUMMARY cfg=C runs=10 ok=10` and the stack high-water marks.

Show the live console afterwards:

```powershell
Get-Content logs\demo_hs_sigp.txt | Select-String "backend|auth:|HS run|SUMMARY|LINK"
Import-Csv logs\demo_hs_sigp.csv | Select-Object run, ok, e2e_us | Format-Table
```

**Screenshot 5:** the end of the run (`SUMMARY ... ok=10`), and the `e2e_us` column for all-Oberon (about 250 ms) vs ML-DSA (about 350–400 ms).

## 5. Energy per handshake (both boards + PPK2, about 4 min each)

`run_energy.ps1` builds both apps (the peripheral without UART, so the serial port does not add current) and flashes them. It then records the peripheral's current at 100 kS/s through the central's 30 handshakes. The `-Tag` **must start with `_`**.

```powershell
.\tools\run_energy.ps1 -Cfgs C -Runs 30 -Tag _demo_x_mono
.\tools\run_energy.ps1 -Cfgs C -Runs 30 -Extra x25519_oberon.conf -Tag _demo_x_oberon
.\tools\run_energy.ps1 -Cfgs C -Runs 30 -Extra x25519_cc3xx.conf -Tag _demo_x_cc310
.\tools\run_energy.ps1 -Cfgs C -Runs 30 -Extra mlkem_oberon.conf -Tag _demo_k_oberon
.\tools\run_energy.ps1 -Cfgs C -Runs 30 -Extra mlkem_oberon.conf,x25519_oberon.conf -Tag _demo_all_oberon
.\tools\run_energy.ps1 -Cfgs C -Runs 30 -Extra mlkem_oberon.conf,x25519_oberon.conf,auth_psk.conf -Tag _demo_auth_psk
.\tools\run_energy.ps1 -Cfgs C -Runs 30 -Extra mlkem_oberon.conf,x25519_oberon.conf,auth_sigp.conf -Tag _demo_auth_sigp
.\tools\run_energy.ps1 -Cfgs C -Runs 30 -Extra mlkem_oberon.conf,x25519_oberon.conf,auth_mutual.conf -Tag _demo_auth_mutual
```

Each run prints `built C`, `flashed C`, `holding`/`released` and then one line per handshake. For example `{'hs': 3, 'dur_ms': 250.3, 'crypto_ms': 51.7, 'energy_uJ': ...}`. It ends with `central console: 30 OK, 0 FAIL`.

Summary table for every energy run (about 2 min, rescaled to the measured VDD of 2.974 V):

```powershell
& $py -I tools\summarize_energy.py logs\energy 2.974
```

Rows to show: `C_demo_x_mono` about 2.06 mJ, `C_demo_x_oberon` 1.64, `C_demo_x_cc310` 1.77, `C_demo_k_oberon` 1.67, `C_demo_all_oberon` 1.22, `C_demo_auth_psk` 1.24, `C_demo_auth_sigp` about 2.8 (wide spread), `C_demo_auth_mutual` about 3.6. The table is also written to `logs\energy\energy_summary.md`.

**Screenshot 6:** one run's per-handshake lines plus `30 OK, 0 FAIL`.
**Screenshot 7:** the summary table, the main result figure.

**Optional live trace (Screenshot 8):** after the energy runs, open the Power Profiler app. Choose the PPK2, Ampere meter mode, enable power output, then Start. Press **RESET on the central board (…1870)**: it reruns its 30 handshakes and each one shows as a current burst, with D0/D1 high during the handshake and the crypto. **Close the app again** before running any script.

---

## 6. Control loop next to the PQ crypto, one board (central board, about 2 min each)

`ctrl_bench` runs a 1 kHz PID loop (30% CPU load per tick) while the main thread repeats the responder's crypto: X-Wing keygen + decaps, plus an ML-DSA signature in the `sig` builds. Names must start with `ctrl_` for the summary script.

```powershell
.\tools\run_xwing_bench.ps1 -Name ctrl_demo_obr_hi -App ctrl_bench -Central -Timeout 160 -Conf mlkem_oberon.conf,x25519_oberon.conf
.\tools\run_xwing_bench.ps1 -Name ctrl_demo_obr_eq -App ctrl_bench -Central -Timeout 160 -Conf mlkem_oberon.conf,x25519_oberon.conf,ctrl_prio_eq.conf
.\tools\run_xwing_bench.ps1 -Name ctrl_demo_obr_sl -App ctrl_bench -Central -Timeout 160 -Conf mlkem_oberon.conf,x25519_oberon.conf,ctrl_prio_slice.conf
.\tools\run_xwing_bench.ps1 -Name ctrl_demo_base_hi -App ctrl_bench -Central -Timeout 160
.\tools\run_xwing_bench.ps1 -Name ctrl_demo_base_eq -App ctrl_bench -Central -Timeout 160 -Conf ctrl_prio_eq.conf
.\tools\run_xwing_bench.ps1 -Name ctrl_demo_sig_hi -App ctrl_bench -Central -Timeout 160 -Conf mlkem_oberon.conf,x25519_oberon.conf,auth_sigp.conf
.\tools\run_xwing_bench.ps1 -Name ctrl_demo_sig_eq -App ctrl_bench -Central -Timeout 160 -Conf mlkem_oberon.conf,x25519_oberon.conf,auth_sigp.conf,ctrl_prio_eq.conf
& $py -I tools\summarize_ctrl.py
```

`_hi` = loop above the crypto (correct design), `_eq` = same priority (naive), `_sl` = same priority with 1 ms time slicing.
The console line `CTRL hz=1000 load=30% prio=...` confirms each build. The table goes to `logs\ext\ctrl_summary.md`, with one row per build. It also includes the paper's earlier runs.

What to look for: `_hi` rows show **0 misses** and about 330 µs worst response. `_eq` rows show 100% misses during crypto, with the longest gap equal to the whole crypto time (about 47 ms Oberon, 120 ms reference, up to 273 ms with ML-DSA). `_sl` rows show about 33% misses.

**Screenshot 9:** the `ctrl_summary.md` table (`Get-Content logs\ext\ctrl_summary.md`).

## 7. Control loop during real BLE handshakes (both boards + PPK2, about 4 min each)

The control loop is built into the **peripheral** app (`ctrl_hi.conf` / `ctrl_eq.conf`). The tag must start with `ext_ctrl_` for the summary script.

```powershell
.\tools\run_hs.ps1 -Cfg C -Runs 30 -Hold -Extra mlkem_oberon.conf,x25519_oberon.conf,ctrl_hi.conf -Tag ext_ctrl_demo_obr_hi
.\tools\run_hs.ps1 -Cfg C -Runs 30 -Hold -Extra mlkem_oberon.conf,x25519_oberon.conf,ctrl_eq.conf -Tag ext_ctrl_demo_obr_eq
.\tools\run_hs.ps1 -Cfg C -Runs 30 -Hold -Extra ctrl_hi.conf -Tag ext_ctrl_demo_base_hi
.\tools\run_hs.ps1 -Cfg C -Runs 30 -Hold -Extra ctrl_eq.conf -Tag ext_ctrl_demo_base_eq
.\tools\run_hs.ps1 -Cfg C -Runs 30 -Hold -Extra mlkem_oberon.conf,x25519_oberon.conf,auth_sigp.conf,ctrl_hi.conf -Tag ext_ctrl_demo_sig_hi
.\tools\run_hs.ps1 -Cfg C -Runs 30 -Hold -Extra mlkem_oberon.conf,x25519_oberon.conf,auth_sigp.conf,ctrl_eq.conf -Tag ext_ctrl_demo_sig_eq
& $py -I tools\summarize_ctrl.py ble
```

Per-handshake control statistics are in the peripheral console:

```powershell
Get-Content logs\ext_ctrl_demo_obr_eq.txt | Select-String "CTRL hz|CSV_L" | Select-Object -First 12
```

`CSV_L` columns: run, window (`hs` or `idle`), ticks, misses, lost ticks, max latency µs, mean / p99 / p99.9 / max response µs, control error (IAE), longest actuator gap µs, periods.
The table goes to `logs\ext\ctrl_ble_summary.md`.

What to look for: `_hi` shows 0 misses and about 0.49 ms worst response, while the handshake gets longer (Oberon 250 → about 316 ms). `_eq` shows 25–43% misses during the handshake, with gaps of 21 ms (Oberon), 73 ms (reference) and 78 ms (ML-DSA).

**Screenshot 10:** a few `CSV_L` lines from an `_eq` run (misses during `hs`, none during `idle`).
**Screenshot 11:** the `ctrl_ble_summary.md` table.

## 8. Energy cost of the control loop (both boards + PPK2, about 4 min each)

```powershell
.\tools\run_energy.ps1 -Cfgs C -Runs 30 -Extra mlkem_oberon.conf,x25519_oberon.conf,ctrl_hi.conf -Tag _demo_ctrl_obr_hi
.\tools\run_energy.ps1 -Cfgs C -Runs 30 -Extra mlkem_oberon.conf,x25519_oberon.conf,ctrl_eq.conf -Tag _demo_ctrl_obr_eq
& $py -I tools\summarize_energy.py logs\energy 2.974
```

Compare `C_demo_all_oberon` (1.22 mJ, idle about 75 µA) with `C_demo_ctrl_obr_hi` (about 2.2 mJ, idle about 1.23 mA). Subtract the loop's own idle draw: about 1.2 mA × 2.974 V × window. What remains is the same handshake energy (about 1.1 mJ), so the loop costs no extra energy for the handshake itself.

**Screenshot 12:** the three rows `C_demo_all_oberon`, `C_demo_ctrl_obr_hi` and `C_demo_ctrl_obr_eq` of the summary table.

---

## Troubleshooting

| Symptom | Cause | Fix |
|---|---|---|
| Flash of …7830 fails, "SELECT register failed" / "debug port" | Peripheral unpowered: P22 open | Put the cap on P22, or connect the PPK2 and use `-Hold` / `run_energy.ps1` |
| "could not hold PPK2 power" / "PPK2 busy" | Power Profiler app open, or a previous script still holds COM9 | Close the app, wait 10 s, retry. If it persists, unplug and replug the PPK2 USB cable |
| Central shows `HS run=0 FAIL internal`, `disconnected reason 0x08` | Peripheral lost power mid-run (loose P22 wire) | Reseat the red and brown wires on P22 |
| `build ... failed` | See `logs\build_*.txt` (energy: `logs\energy\build_en_*`) | Usually a missing `ncs_env.ps1` step: redo section 0 |
| `west` is not recognized (in `logs\energy\build_en_*.txt`) | PATH grew past cmd.exe's limit after many runs in one window (fixed in `tools\ncs_env.ps1` on 2026-12-22) | Pull the latest `extensions` branch, or open a new PowerShell window |
| Script stopped with Ctrl+C, then the PPK2 is busy | `ppk_hold.py` left running | `Get-CimInstance Win32_Process -Filter "Name='python.exe'" \| Where-Object { $_.CommandLine -match 'ppk_hold' } \| ForEach-Object { Stop-Process -Id $_.ProcessId -Force }` |

## Timing for a full demo
Sections 1–3: about 15 min (no PPK2). Section 4: about 12 min. Section 5: about 35 min (8 runs). Section 6: about 15 min. Section 7: about 25 min. Section 8: about 10 min.
For a short live demo, use one command each from sections 1, 3 and 5 (`_demo_all_oberon` vs `_demo_auth_sigp`), plus `ctrl_demo_obr_hi` / `ctrl_demo_obr_eq` from section 6. That takes about 30 min.
