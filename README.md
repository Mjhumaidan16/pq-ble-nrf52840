# pqble: hybrid X25519/ML-KEM-768 (X-Wing) key establishment over BLE GATT on nRF52840

Measurement prototype for the study planned in Section VI of the accompanying paper.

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
