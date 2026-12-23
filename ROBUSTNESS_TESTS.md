# Packet-loss and interference tests (branch `robustness`)

Goal: proposal objective O3 and section 5.7, "documented loss/interference conditions". The thesis
says these were not done ("PO3 is only partly met"). This test repeats setting C under a weak link and
under real 2.4 GHz Wi-Fi traffic, and records completion rate, handshake time, energy and the radio's
own packet error counts.

## What is measured, and how (wording for the thesis)

- **Completion rate** = successful handshakes / attempted handshakes. All 30 attempts per condition stay in
  the data, failures included, as the proposal requires. If the link drops, the attempt in progress counts
  as failed. The central then reconnects and continues until 30 were attempted. Reconnect time is logged.
- **Handshake time**: central end-to-end time of the successful handshakes (mean, p95, max).
- **Energy**: peripheral nRF52840 per handshake from the PPK2, as in the thesis, matched to each run.
- **Packet error rate (link layer, measured, not injected)**: the SoftDevice Controller's QoS connection
  event reports. For every connection event, the controller reports packets received with a good CRC,
  packets with a bad CRC, NAKs and receive timeouts. Logged per handshake on the central (packets from the
  peripheral). PER = bad CRC / all received. Per-channel error counts show which BLE channels Wi-Fi hit.
  BLE retransmits every bad packet, so at the application level errors appear as extra time and energy,
  not as lost messages. No loss is injected at the application level, so (per section 5.7) nothing is
  described as application-level message loss.
- **Conditions**: TX power on both boards is set in firmware (0, -20 or -40 dBm, standard Zephyr
  `CONFIG_BT_CTLR_TX_PWR_*`). RSSI is read after each handshake. Interference is real Wi-Fi traffic next to
  the boards, recorded in a note. This is "controlled RF interference or attenuation", reported separately.

## Six conditions, 30 handshakes each, plus a baseline repeat

All runs use **one fixed distance and board position** (about 1 m apart, same spot on the desk, antennas
facing the same way, nothing moved between runs), so TX power and Wi-Fi are the only two factors.
RSSI is logged after every handshake to show the real link margin.

| Order | Name | TX power | Wi-Fi |
|---|---|---|---|
| 1 | `base` | 0 dBm | quiet: no heavy 2.4 GHz traffic nearby |
| 2 | `weak20` | -20 dBm | quiet |
| 3 | `weak40` | -40 dBm | quiet |
| 4 | `wifi` | 0 dBm | continuous heavy 2.4 GHz traffic right next to the boards |
| 5 | `weak20_wifi` | -20 dBm | continuous heavy traffic |
| 6 | `weak40_wifi` | -40 dBm | continuous heavy traffic |
| 7 | `base_end` | 0 dBm | quiet again: checks for drift over the session |

Wi-Fi traffic: a **continuous** large download or a local file transfer on a laptop or phone connected over
2.4 GHz, placed right next to the boards (video streaming is bursty and leaves quiet gaps). Record the
Wi-Fi channel and the measured throughput in `-Note`.

Limitation to state in the thesis: the quiet runs come before the Wi-Fi runs (one Wi-Fi switch only), so
conditions are blocked, not randomised. Run 7 repeats the baseline to check that nothing drifted.

Each condition takes about 4 to 6 minutes (build, flash, run). A weak link takes longer if it reconnects.

## Bench layout actually used (2026-12-23)

The runs were done with an **obstructed indoor path, not line of sight**: the peripheral (on the PPK2) on
top of the desk, the central on a cardboard box on the floor under the desk, next to the metal PC case,
about 1.5 m apart in a straight line, with the desk top (and possibly the PC case) in between. The
"1.5 m" in the run notes means this layout. It stays unchanged for all runs so they remain comparable.
Report it as such in the thesis; it is described with a photo in `logs/rob/bench_layout.md`. Keep phones
and other devices in the same place for every run (note it if something moves).

**Phone next to the peripheral:** it stays in the same spot for every run. For the quiet runs it is in
airplane mode (Wi-Fi and Bluetooth off), so it adds no traffic. Its state during the first four runs
(weak20, weak20_wifi, weak40, weak40_wifi) is unknown; state that as a limitation.

## Commands (PowerShell, from the pqble folder)

```powershell
cd C:\Users\mjhum\Downloads\Reserach\pqble
git checkout robustness
.\tools\run_rob.ps1 -Cond base        -Tx 0   -Note "1 m, Wi-Fi quiet"
.\tools\run_rob.ps1 -Cond weak20      -Tx -20 -Note "1 m, Wi-Fi quiet"
.\tools\run_rob.ps1 -Cond weak40      -Tx -40 -Note "1 m, Wi-Fi quiet"
.\tools\run_rob.ps1 -Cond wifi        -Tx 0   -Note "1 m, laptop 30 cm away downloading over 2.4 GHz, channel 6, ~40 Mbit/s"
.\tools\run_rob.ps1 -Cond weak20_wifi -Tx -20 -Note "1 m, same download, channel 6, ~40 Mbit/s"
.\tools\run_rob.ps1 -Cond weak40_wifi -Tx -40 -Note "1 m, same download, channel 6, ~40 Mbit/s"
.\tools\run_rob.ps1 -Cond base_end    -Tx 0   -Note "1 m, Wi-Fi quiet, baseline repeat"
git checkout extensions
```

Replace the example distance, channel and throughput with the real values. After every run the table in
`logs\rob\rob_summary.md` is updated. Add `-Consoles` to also log the peripheral side (a second pass).

## Files

- `common/pqble_rf.c/.h`: per-handshake radio counts (CSV_R, CSV_RCH lines).
- `common/Kconfig.pqble`: `PQBLE_RF_STATS`, `PQBLE_RECONNECT`.
- `configs/rf_stats.conf`, `configs/tx_m20.conf`, `configs/tx_m40.conf`.
- `tools/run_rob.ps1` (one condition), `tools/summarize_rob.py` (table).
- `tools/run_energy.ps1`: new optional `-Seconds` and `-OutDir` (old runs unchanged).
- Results: `logs/rob/` (raw PPK2 capture, console, per-handshake energy CSV, conditions.csv, rob_summary.md/csv).
