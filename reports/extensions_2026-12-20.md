# Extensions to the PQ key establishment study (final, 2026-12-20)

Scope: post-quantum key establishment over BLE on a constrained MCU (nRF52840, 64 MHz Cortex-M4F, 256 KB RAM).
Handshake: X-Wing (X25519 + ML-KEM-768, draft-11) over GATT, cfg C (MTU 247, DLE on, 1M PHY, 50 ms interval).
Code: `pqble/`, branch `extensions`. Raw logs: `pqble/logs/ext/`, `pqble/logs/energy/energy_cfgC_*`.

## 1. Latency per operation (DWT cycles, -Os, 10 iterations, all X-Wing test vectors PASS)

X25519 is the classical half of the hybrid. ML-KEM-768 is the post-quantum core.

| Build | X25519 (ms) | ML-KEM keygen / encaps / decaps (ms) | X-Wing keygen / encaps / decaps* (ms) | peak stack (KB) |
|---|---|---|---|---|
| Baseline: PQClean clean + Monocypher | 28.3 | 23.7 / 26.9 / 31.4 | 52.5 / 84.0 / 60.1 | 14.3 |
| Oberon X25519 | 12.0 | (PQClean) | 36.7 / 51.6 / 44.2 | 14.3 |
| CC310 X25519 (PSA) | 23.6 cold / 11.7 warm | (PQClean) | 47.7 / 63.1 / 43.9 | 14.3 |
| Oberon ML-KEM-768 † | (Monocypher) | 10.0 / 10.4 / 11.1 | 38.7 / 67.3 / 39.7 | 2.7 |
| All-Oberon † | 12.0 | 10.1 / 10.3 / 11.0 | **22.7 / 34.9 / 23.6** | **2.7** |

\* decaps with the expanded key kept in RAM, which is what the responder does.
† Measured on the second DK (the same nRF52840 part) while the peripheral was powered from the PPK2. Baseline numbers matched within 0.2% across the two boards.

- **CryptoCell CC310:** a PSA private-key import makes the CC310 compute the public key, which costs one full scalar multiplication (11.8 ms). So the first use costs two scalar multiplications. Exporting the public key costs one more, so it is no cheaper than an ECDH with u = 9. One imported key is cached between keygen and decaps (and between the ephemeral key and the shared secret on the initiator), so the second use costs 11.7 ms. The CC3XX driver also needs a 1 KB Mbed TLS heap, which breaks the study's no-heap design. Even used at its best, the CC310 only matches optimised software. It also cannot accelerate ML-KEM, so it does not address the post-quantum cost.
- **Oberon ML-KEM-768** (nrf_oberon 3.0.20, already shipped in NCS v3.4.3, no new code was downloaded) is 2.4–2.8× faster than PQClean clean. It also cuts peak stack from 14.3 KB to 2.7 KB, which matters as much on a 256 KB part.

## 2. Energy per handshake, responder (PPK2, 100 kS/s, rescaled to the measured VDD of 2.974 V, 30/30 handshakes each)

| Build | energy mJ (mean ± sd) | vs baseline | crypto mJ (share) | radio/wait mJ | window ms | crypto ms |
|---|---|---|---|---|---|---|
| Baseline | 2.058 ± 0.003 | – | 1.432 (70%) | 0.626 | 400 | 117.6 |
| Oberon X25519 | 1.640 ± 0.002 | −20% | 1.019 (62%) | 0.620 | 300 | 86.5 |
| Oberon ML-KEM | 1.671 ± 0.002 | −19% | 1.056 (63%) | 0.615 | 300 | 84.4 |
| **All-Oberon** | **1.218 ± 0.001** | **−41%** | 0.604 (50%) | 0.614 | 250 | 51.7 |
| All-Oberon + PSK auth | 1.244 ± 0.001 | −40% | 0.630 (51%) | 0.614 | 250 | 53.6 |
| CC310 X25519 | 1.774 ± 0.003 | −14% | 1.150 (65%) | 0.623 | 350 | 95.7 |
| All-Oberon + ML-DSA-44, responder signs | 2.784 ± 0.459 (median 2.646, p95 3.608) | +35% (+129% vs all-Oberon) | 1.671 (60%) | 1.113 | 350 (300–400) | 129.6 |
| All-Oberon + ML-DSA-44, mutual | 3.554 ± 0.574 (median 3.334, p95 4.378) | +73% (+192% vs all-Oberon) | 1.977 (56%) | 1.577 | 485 (400–550) | 154.6 |

- The handshake window shrinks in 50 ms steps (400 → 300 → 250 ms), because each message waits for the next connection event. Faster crypto therefore saves both CPU energy and whole connection intervals.
- With all-Oberon crypto, the radio/wait energy (0.61 mJ, unchanged in every build) becomes half the total. Below this point, BLE transport (MTU, DLE, connection interval) matters as much as the crypto.

## 3. Post-quantum peer authentication: primitive costs (nrf_oberon ML-DSA-44, 64 MHz)

| Operation | mean ms | median | p95 | max | context RAM |
|---|---|---|---|---|---|
| ML-DSA-44 sign, "m" variant (n=100) | 129.2 | 97.2 | 359.0 | 435.9 | 6.4 KB |
| ML-DSA-44 sign, "f" variant (n=100) | 64.1 | 53.4 | 144.6 | 167.4 | 39.1 KB |
| ML-DSA-44 verify, "m" (n=20) | 23.4 | | | | 6.4 KB |
| ML-DSA-44 keygen, "m" | 23.3 | | | | |
| HMAC-SHA3-256 (the PSK mode's whole extra cost) | 1.5 | | | | |

- ML-DSA signing time has a long tail because of rejection sampling: p95 is about 3× the median. On BLE that tail translates directly into waiting for extra connection events.
- ML-DSA-44 adds 2,420 B to the message that carries it (11 more GATT fragments at MTU 247). A mutually authenticated handshake therefore sends about 4.8 KB more than the 2.3 KB key exchange itself.
- PSK authentication costs +0.026 mJ (+2%) and adds no bytes over the air.
- Measured on the handshake (§2): a responder signature adds +1.57 mJ to the all-Oberon handshake, of which +1.07 mJ is CPU (signing) and +0.50 mJ radio/wait (the 2.4 KB signature). Mutual signatures add +2.34 mJ. The signing tail makes the handshake length jump between 300 and 400 ms (responder) or 400 and 550 ms (mutual), so the spread (sd 0.46–0.57 mJ) is 400× larger than for any unauthenticated build.
- **Takeaway for PQ key establishment over BLE:** with optimised code the key exchange itself is cheap (1.2 mJ). Post-quantum *authentication* with ML-DSA-44 now dominates: it more than doubles the energy and makes it unpredictable. A PSK (where provisioning allows it) authenticates for 2%.

## 4. Coexistence with a hard real-time control loop (industrial node)

Workload: a 1 kHz timer-released PID loop on a simulated first-order plant, with filter work sized to 30% of the period (≈300 µs per tick). Deadline = the next release (1 ms). P1.06 marks each tick. Code: `common/pqble_ctrl.c`, single-board app `ctrl_bench/`, BLE builds via `configs/ctrl_hi.conf` / `ctrl_eq.conf`. Two scheduling designs:
- **loop above crypto**: control thread at cooperative priority, preempts the crypto (correct RTOS design);
- **equal priority**: control thread at the crypto thread's priority, no time slicing (naive design). A third variant with 1 ms round-robin time slicing was measured on one board.

### 4a. CPU only, one board (50 key establishments per build; responder work = X-Wing keygen + decaps, + ML-DSA sign)

| Crypto | Scheduling | crypto time ms (mean) | missed deadlines during crypto | worst response | longest time without actuator update |
|---|---|---|---|---|---|
| Reference (PQClean + Monocypher) | loop above crypto | 178.0 (112 alone) | 0 of 8,761 | 0.33 ms | 1.0 ms |
| Reference | equal priority | 119.1 | 100% (5,873) | 119.7 ms | 120.1 ms |
| Reference | equal + 1 ms slicing | 183.4 | 32% | 1.34 ms | 1.4 ms |
| All-Oberon | loop above crypto | 70.5 (46 alone) | 0 of 3,478 | 0.33 ms | 1.1 ms |
| All-Oberon | equal priority | 46.8 | 100% (2,306) | 47.4 ms | 47.6 ms |
| All-Oberon | equal + 1 ms slicing | 71.9 | 33% | 1.34 ms | 1.4 ms |
| All-Oberon + ML-DSA-44 sign | loop above crypto | 183.1 (max 408) | 0 of 9,027 | 0.33 ms | 1.1 ms |
| All-Oberon + ML-DSA-44 sign | equal priority | 121.1 (max 273) | 100% (5,964) | 272.4 ms | 273.1 ms |
| All-Oberon + ML-DSA-44 sign | equal + 1 ms slicing | 187.1 | 33% | 1.37 ms | 1.6 ms |

### 4b. During real BLE handshakes (cfg C, 30/30 handshakes OK in every build; peripheral powered from the PPK2)

| Crypto | Scheduling | handshake ms (central, mean) | missed deadlines during handshake | worst response | longest gap |
|---|---|---|---|---|---|
| Reference | loop above crypto | 449 (400 without loop) | 0 of 13,417 | 0.49 ms | 1.1 ms |
| Reference | equal priority | 399 | 33% (3,989) | 73.1 ms | 73.5 ms |
| All-Oberon | loop above crypto | 316 (250 without loop) | 0 of 9,344 | 0.49 ms | 1.1 ms |
| All-Oberon | equal priority | 249 | 25% (1,875) | 20.6 ms | 21.0 ms |
| All-Oberon + ML-DSA-44 (responder) | loop above crypto | 463 (≈350 without loop) | 0 of 12,323 | 0.49 ms | 1.1 ms |
| All-Oberon + ML-DSA-44 (responder) | equal priority | 391 | 43% (4,363) | 77.5 ms | 77.9 ms |

The longest idle-window gap (6.7–60 ms) occurs only in the window before the first handshake (connection set-up at boot); no idle window after a handshake shows a gap above 1.1 ms with the loop above crypto.

### 4c. Energy (all-Oberon, cfg C, 30/30, loop running the whole time)

| Build | handshake window energy mJ | window ms | loop-only (idle) current | energy above the idle level |
|---|---|---|---|---|
| All-Oberon, no loop | 1.218 ± 0.001 | 250 | 75 µA | 1.16 mJ |
| + loop above crypto | 2.215 ± 0.003 | 300 | 1,231 µA | 1.12 mJ |
| + loop, equal priority | 1.871 ± 0.003 | 250 | 1,253 µA | 0.94 mJ (the loop skipped its work) |

### What this means for PQ key establishment over BLE on constrained MCUs
- The radio waits (connection events) give a naive design some CPU back, but every single crypto operation is still an un-preemptible block: 73 ms (reference X-Wing), 21 ms (Oberon), 78 ms (ML-DSA signing tail). For a 1 kHz loop that is 21–78 consecutive missed deadlines per handshake.
- With the loop above the crypto, **zero deadlines were missed in about 56,000 ticks across all builds (21,000 on one board, 35,000 during BLE handshakes)**, worst response 0.49 ms with the radio active (0.33 ms without). The price moves to the handshake: one to two extra connection intervals (+50 ms reference, +66 ms Oberon, about +110 ms with ML-DSA) and no extra energy beyond the loop's own consumption.
- Optimised crypto shortens the at-risk window about 2.5× (46 vs 119 ms of CPU) but does not remove it. ML-DSA signing brings it back (up to 273 ms on one board, 78 ms per operation on BLE) because of its rejection-sampling tail.
- Practical rule: on a single-core BLE node, PQ key establishment must run as the lowest-priority work (or be split into preemptible steps). Then it coexists with 1 kHz control at a cost of +50–110 ms handshake latency.

## 5. Setup notes
- 2026-12-19/20: the peripheral DK looked dead (SWD "SELECT register failed", recover failed) because SB40 is cut and nothing bridged P22 after the PPK2 wires were removed. The first CC310 and ML-DSA energy runs failed for the same power reason (supervision timeout), not because of the code. After fitting the P22 cap, all three builds passed 5/5 on normal power and 30/30 on the PPK2.
- Measurement fixes in the control-loop code before the final runs: a 1,024-entry release ring (the first version kept only 4 releases and under-reported starvation), lost ticks booked to the window they were released in, and console printing excluded from both windows.

## 6. Files
- Reports: this file; `logs/ext/ctrl_summary.md` (4a), `logs/ext/ctrl_ble_summary.md` (4b), `logs/energy/energy_summary.md` (all energy rows).
- Raw: `logs/ext/ctrl_*.txt`, `logs/ext_ctrl_*.txt/.csv`, `logs/ext_hs_*.txt`, `logs/energy/energy_cfgC_*`.
- Earlier attempts kept for traceability: `logs/ext/ctrl_v1`, `logs/ext/ctrl_v2`, `logs/energy/failed_2026-12-19`.
