# pqble: post-quantum key exchange over Bluetooth Low Energy on the nRF52840

This is the code and data for my study "Post-Quantum Key Establishment over Bluetooth Low Energy on Constrained
Microcontrollers". The study design is in Section VI of the paper that goes with it.

Two nRF52840 boards agree on a shared key over BLE using X-Wing. X-Wing is a hybrid key exchange that combines
classical X25519 with post-quantum ML-KEM-768. I measure how long the handshake takes, how much energy it uses, how
much RAM it needs, and how it behaves when the radio link is weak or busy.

AI assistance: Claude (Anthropic) helped with the code, test scripts and documentation. The author ran the link tests
and is responsible for the results.

## What you need

- Two nRF52840 DK boards (PCA10056):
  - peripheral (the responder): SN 1050207830, console on COM6 (VCOM0)
  - central (the initiator): SN 1050221870, console on COM8 (VCOM0)
- nRF Connect SDK v3.4.3. The whole study uses this version. The board target is `nrf52840dk/nrf52840`.
- For energy measurements, a Nordic Power Profiler Kit II (PPK2).

## Branches

Each branch builds on the one before it, so `robustness` has everything.

- `main`: the base study. X-Wing over BLE in configurations A to D and L, with timing, energy and RAM results.
- `extensions`: adds X25519 on the CryptoCell CC310, Oberon ML-KEM, PSK and ML-DSA authentication, the
  control-loop coexistence experiment, and `DEMO_GUIDE.md`.
- `robustness`: adds the packet-loss and Wi-Fi interference tests and their raw data.

## How to build and run

- [`README_SOURCE.md`](README_SOURCE.md) has the build, flash and script steps, and explains where each source file
  is.
- [`DEMO_GUIDE.md`](DEMO_GUIDE.md) walks through running each experiment from start to finish.
- [`ROBUSTNESS_TESTS.md`](ROBUSTNESS_TESTS.md) explains the loss and interference tests.

A single configuration can be built by hand with:

```
west build -b nrf52840dk/nrf52840 <app> -- -DEXTRA_CONF_FILE=../configs/cfg_X.conf
```

Use the same configuration file for both apps.

## How the handshake works

The protocol is fixed for the whole study. It is defined in `common/pqble_proto.h`.

1. The central connects. The two sides agree on the ATT MTU and data length for the chosen configuration, and both
   log the values they agreed on.
2. The peripheral sends its X-Wing encapsulation key (1,216 bytes) as notifications, split into fragments.
3. The central encapsulates and sends back the ciphertext (1,120 bytes) as Write Without Response, also in
   fragments.
4. Both sides work out the same 32-byte X-Wing shared secret.
5. Each side sends a 32-byte key confirmation that is tied to the transcript hash.
6. The handshake only counts as successful if both confirmations check out.

Each fragment starts with a 4-byte header: `type(1) | seq(1) | total_len(2, little-endian)`. The payload is at most
`ATT_MTU - 3 - 4` bytes. All buffers are static, and the data path never uses the heap.

## Test configurations

The files are in `configs/`. Each configuration is applied to both apps.

| Cfg | ATT MTU | DLE (LL payload) | Fragment (GATT value incl. 4-byte header) |
|-----|---------|------------------|-------------------------------------------|
| A   | 23      | off (27 B)       | 20 B  |
| B   | 247     | off (27 B)       | 244 B |
| C   | 247     | on (251 B)       | 244 B |
| D   | 247     | on (251 B)       | 100 B (to see the effect of fragment size) |

Configuration L copies the setting used by Liu et al.: MTU 65, LL payload 27 B. Every configuration uses the 1M PHY
and a 50 ms connection interval.

## Where the results are

- Reports:
  - [`reports/extensions_2026-12-20.md`](reports/extensions_2026-12-20.md): the extensions.
  - [`reports/robustness_2026-12-27.md`](reports/robustness_2026-12-27.md): the loss and interference tests.
- `logs/`: raw serial captures and CSV files from the base study.
- `logs/energy/`: PPK2 energy runs and their summaries.
- `logs/ext/`: runs from the extensions.
- `logs/rob/`: runs from the loss and interference tests. Each run has:
  - its console log
  - its PPK2 capture (`.npz`)
  - the energy for each handshake (`.csv`)
  - its build and flash logs

  This folder also has `conditions.csv`, session notes (`bench_layout.md`), the plan recorded before the
  repeated Wi-Fi test (its random order was not fully followed; see the report), and `rob_summary.md`.

### Data for the link tests

The numbers in the thesis for the link tests (packet loss and interference) come from the data at commit `9250f9c`
on `robustness`.

Two raw PPK2 captures from these tests are not in git, because each one is over GitHub's 100 MB file limit:

- `logs/rob/energy_cfgC_rob_weak40_r2.npz`
- `logs/rob/energy_cfgC_rob_weak40_wifi_r2.npz`

They are kept outside git. Their console logs and per-handshake energy CSV files are in git.

## Folder layout

- `common/`: code shared by both apps (protocol, handshake, link helpers)
- `peripheral/`, `central/`: the two Zephyr apps
- `xwing/`, `xwing_test/`: the X-Wing code and its test-vector app
- `auth_bench/`, `ctrl_bench/`: benchmark apps for the authentication and control-loop extensions
- `vdd_meter/`: a small app that measures the chip's supply voltage (2.974 V), used to scale the energy figures
- `configs/`: build configuration files
- `tools/`: PowerShell scripts and Python analysis tools
- `logs/`, `reports/`: raw data and reports
- `third_party/`: vendored code (PQClean ML-KEM-768, Monocypher, the X-Wing draft). Each part keeps its own licence.
  `third_party/VENDORED.txt` lists where each file came from.
