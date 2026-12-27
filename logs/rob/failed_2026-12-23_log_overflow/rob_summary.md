| Condition | TX dBm | RSSI median (min) | completion | e2e ms mean / p95 / max | energy mJ mean / p95 | packet error rate (CRC) | NAKs | RX timeouts | disconnects | worst channels |
|---|---|---|---|---|---|---|---|---|---|---|
| base | 0 |  () | 0/0 (0%) |  /  /  |  /  | % (0/0) | 0 | 0 | 0 | - |

Setting C, thesis baseline crypto. Energy: peripheral nRF52840 per handshake (PPK2, rescaled to VDD 2.974 V), OK runs only. Radio counts: SoftDevice Controller QoS connection event reports on the central, i.e. link-layer packets received from the peripheral; BLE retransmits every bad packet, so errors cost time and energy rather than data. Failed attempts stay in the completion rate.
- base: 30 cm, Wi-Fi quiet
