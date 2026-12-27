# pqble: hybrid X25519/ML-KEM-768 (X-Wing) key establishment over BLE GATT on nRF52840

Measurement prototype for the study "Post-Quantum Key Establishment over Bluetooth Low Energy on Constrained
Microcontrollers" (the study design is in Section VI of the accompanying paper).

## Start here

**Branches.** Each branch builds on the previous one, so `robustness` contains everything.
- `main`: the base study. X-Wing over BLE, configurations A to D and L, timing, energy and RAM.
- `extensions`: adds X25519 on CryptoCell CC310, Oberon ML-KEM, PSK and ML-DSA authentication, the control-loop
  coexistence experiment, and `DEMO_GUIDE.md`.
- `robustness`: adds the packet-loss and Wi-Fi interference tests, with their raw data.

**Build and run.** You need nRF Connect SDK v3.4.3 and two nRF52840 DKs. Build, flash and script steps are in
[`README_SOURCE.md`](README_SOURCE.md), which also maps every source file. [`DEMO_GUIDE.md`](DEMO_GUIDE.md) runs each
experiment end to end. [`ROBUSTNESS_TESTS.md`](ROBUSTNESS_TESTS.md) covers the loss and interference tests.

**Results.**
- [`reports/extensions_2026-12-20.md`](reports/extensions_2026-12-20.md): extensions report.
- [`reports/robustness_2026-12-27.md`](reports/robustness_2026-12-27.md): loss and interference report.
- `logs/`: base study raw captures and CSVs, with `logs/energy/` holding PPK2 energy runs and summaries.
- `logs/ext/`: extension runs.
- `logs/rob/`: loss and interference runs. Each run has its console log, PPK2 capture (`.npz`), per-handshake energy
  (`.csv`), and build and flash logs. The folder also holds `conditions.csv`, the session notes (`bench_layout.md`),
  the pre-registered plan for the randomised Wi-Fi test, and `rob_summary.md`.

**Data for the link tests.** The numbers cited in the thesis for the link (loss and interference) tests come from
the data at commit `42a9bed` on `robustness`. Two raw PPK2 captures from those tests are kept outside git, because
each is over GitHub's 100 MB file limit: `logs/rob/energy_cfgC_rob_weak40_r2.npz` and
`logs/rob/energy_cfgC_rob_weak40_wifi_r2.npz`. Their console logs and per-handshake energy CSVs are in git, and the
captures are available on request.

- Hardware: two nRF52840 DK (PCA10056)
  - peripheral: SN 1050207830 (VCOM0 = COM6)
  - central:    SN 1050221870 (VCOM0 = COM8)
- SDK: nRF Connect SDK v3.4.3 (pinned for the whole study), board target `nrf52840dk/nrf52840`

## Frozen protocol (see `common/pqble_proto.h`)

1. Central connects, exchanges ATT MTU and data length per the build configuration; both log the negotiated values.
2. Peripheral sends its X-Wing encapsulation key (1,216 B) by Notify, fragmented.
3. Central encapsulates and sends the ciphertext (1,120 B) by Write Without Response, fragmented.
4. Both derive the 32-byte X-Wing shared secret.
5. Each side sends a 32-byte key confirmation bound to the transcript hash.
6. Handshake succeeds only if both confirmations verify.

Fragment header (4 B): `type(1) | seq(1) | total_len(2, LE)`, payload up to `ATT_MTU - 3 - 4` bytes.
Static buffers only; no heap in the data path.

## Test configurations (`configs/`, applied to BOTH apps)

| Cfg | ATT MTU | DLE (LL payload) | Fragment (GATT value incl. 4 B header) |
|-----|---------|------------------|----------------------------------------|
| A   | 23      | off (27 B)       | 20 B  |
| B   | 247     | off (27 B)       | 244 B |
| C   | 247     | on (251 B)       | 244 B |
| D   | 247     | on (251 B)       | 100 B (application fragment size effect) |

Fixed for all: 1M PHY, 50 ms connection interval. Build with
`west build -b nrf52840dk/nrf52840 <app> -- -DEXTRA_CONF_FILE=../configs/cfg_X.conf`.

## Layout

- `common/` shared protocol header
- `peripheral/`, `central/` Zephyr applications (Step 6 onward)
- `logs/` raw serial captures and CSV results
