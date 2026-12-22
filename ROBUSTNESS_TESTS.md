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

## Six conditions, 30 handshakes each

| # | Name | TX power | Boards | Wi-Fi |
|---|---|---|---|---|
| 1 | `base` | 0 dBm | about 30 cm apart | quiet: no heavy 2.4 GHz traffic nearby |
| 2 | `wifi` | 0 dBm | about 30 cm apart | heavy 2.4 GHz traffic right next to the boards |
| 3 | `weak20` | -20 dBm | as far apart as the cables allow | quiet |
| 4 | `weak20_wifi` | -20 dBm | as far apart as the cables allow | heavy traffic |
| 5 | `weak40` | -40 dBm | as far apart as the cables allow | quiet |
| 6 | `weak40_wifi` | -40 dBm | as far apart as the cables allow | heavy traffic |

Each condition takes about 4 to 6 minutes (build, flash, run). A weak link takes longer if it reconnects.

## Commands (PowerShell, from the pqble folder)

```powershell
cd C:\Users\mjhum\Downloads\Reserach\pqble
git checkout robustness
.\tools\run_rob.ps1 -Cond base        -Tx 0   -Note "30 cm, Wi-Fi quiet"
.\tools\run_rob.ps1 -Cond wifi        -Tx 0   -Note "30 cm, laptop streaming 4K over 2.4 GHz next to boards"
.\tools\run_rob.ps1 -Cond weak20      -Tx -20 -Note "1.5 m, Wi-Fi quiet"
.\tools\run_rob.ps1 -Cond weak20_wifi -Tx -20 -Note "1.5 m, streaming"
.\tools\run_rob.ps1 -Cond weak40      -Tx -40 -Note "1.5 m, Wi-Fi quiet"
.\tools\run_rob.ps1 -Cond weak40_wifi -Tx -40 -Note "1.5 m, streaming"
```

Write the real distance and what was streaming in `-Note`. After every run the table in
`logs\rob\rob_summary.md` is updated. Add `-Consoles` to also log the peripheral side (a second pass).

## Files

- `common/pqble_rf.c/.h`: per-handshake radio counts (CSV_R, CSV_RCH lines).
- `common/Kconfig.pqble`: `PQBLE_RF_STATS`, `PQBLE_RECONNECT`.
- `configs/rf_stats.conf`, `configs/tx_m20.conf`, `configs/tx_m40.conf`.
- `tools/run_rob.ps1` (one condition), `tools/summarize_rob.py` (table).
- `tools/run_energy.ps1`: new optional `-Seconds` and `-OutDir` (old runs unchanged).
- Results: `logs/rob/` (raw PPK2 capture, console, per-handshake energy CSV, conditions.csv, rob_summary.md/csv).
