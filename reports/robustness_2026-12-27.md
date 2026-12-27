# Packet-loss and interference tests: results (2026-12-23 and 2026-12-27)

Post-quantum key establishment (X-Wing: X25519 + ML-KEM-768) over BLE between two nRF52840 DKs, setting C
(ATT MTU 247, DLE, 1M PHY, 50 ms interval), thesis baseline crypto. This covers proposal objective O3 and
section 5.7 ("documented loss/interference conditions"), which the thesis currently lists as not done.

## Method (short)

- **Loss is real, not injected.** It comes from a weak radio link (TX power -20 or -40 dBm on both boards, set in
  firmware) and from real 2.4 GHz Wi-Fi traffic (a phone downloading next to the boards). No application-level
  message loss is simulated, so link-layer errors are not described as message loss.
- **Packet error rate (PER)** comes from the SoftDevice Controller QoS connection event reports: for every connection
  event, packets the central received from the peripheral with a good or bad CRC, NAKs and receive timeouts.
  PER = bad CRC / all received. BLE retransmits every bad packet, so errors cost time and energy, not data.
- **Completion** = successful handshakes / attempted handshakes. Every attempt is kept. A dropped link fails the
  attempt in progress, and the central reconnects and continues. Connections that fail before a handshake starts
  are not attempts.
- **Time** = central end-to-end handshake time (successful runs). **Energy** = peripheral nRF52840 per handshake
  (PPK2, VDD 2.974 V), successful runs. **RSSI** = connection RSSI after each handshake (available from
  2026-12-27) and advertising RSSI at (re)connect (all runs).
- **Bench:** the same blocked indoor path for every run, not line of sight. The peripheral is on the desk, the
  central on the floor under the desk next to the metal PC case, about 1.5 m apart. 30 attempts per run.

## Results (every run, in date order within each group)

| Run | Date | TX dBm | Wi-Fi | RSSI conn / adv (dBm) | Completion | Time ms mean / p95 | Energy mJ mean / p95 | PER | RX timeouts |
|---|---|---|---|---|---|---|---|---|---|
| base | 12-27 | 0 | quiet | -57 / -57 | 30/30 | 398.7 / 398.7 | 2.090 / 2.093 | 0.0% | 0 |
| wifi | 12-27 | 0 | download | -45 / -43 | 30/30 | 450.4 / 548.8 | 2.102 / 2.132 | 0.0% | 64 |
| base_end | 12-27 | 0 | quiet | -46 / -45 | 30/30 | 398.7 / 398.7 | 2.088 / 2.092 | 0.0% | 0 |
| weak20 | 12-23 | -20 | quiet | n/a / -67 | 30/30 | 408.6 / 448.6 | 2.013 / 2.048 | 0.59% | 7 |
| weak20_wifi | 12-23 | -20 | streaming | n/a / -70 | 30/30 | 420.3 / 498.6 | 2.019 / 2.056 | 0.97% | 17 |
| weak40 | 12-23 | -40 | quiet | n/a / -87 | 14/21 * | 5270 / 9329 | 6.02 / 9.50 | 82.1% | 1299 |
| weak40_wifi | 12-23 | -40 | streaming | n/a / -85 | 30/30 | 2767 / 5757 | 3.49 / 5.62 | 57.5% | 1036 |
| weak40_r2 | 12-27 | -40 | quiet | n/a / -88 | 0/3 * | - | - | 95.0% | 254 |
| weak40_wifi_r2 | 12-27 | -40 | download | n/a / -91 | no connection | - | - | - | - |
| weak40_wifi_r3 | 12-27 | -40 | download | -83 / -83 | 30/30 | 894 / 1427 | 2.45 / 2.92 | 36.5% | 193 |
| weak40_r3 | 12-27 | -40 | quiet | -83 / -82 | 30/30 | 694 / 1109 | 2.26 / 2.60 | 25.4% | 112 |
| weak40_wifi_r4 | 12-27 | -40 | download | -83 / -82 | 30/30 | 1334 / 2115 | 2.66 / 3.15 | 42.5% | 393 |
| weak40_r4 | 12-27 | -40 | quiet | -84 / -85 | 30/30 | 1144 / 1809 | 2.64 / 3.31 | 47.1% | 253 |

\* Run stopped by the capture time limit (8 min for weak40, 15 min for weak40_r2) before 30 attempts. weak40: 7
dropped links, and every failure was a link drop or timeout. weak40_r2: no advertisement heard for 11 minutes, then 3 attempts,
each lost to a link drop. weak40_wifi_r2: in 15 minutes, 13 advertisements heard at -90 to -92 dBm and every
connection request timed out, so no handshake started. None of these were script or firmware faults: the same
build path gave 30/30 on the same day, and the radio logging worked.

## What the data supports

1. **Strong link, 0 dBm, exploratory runs (base, wifi, base_end): Wi-Fi slowed the handshake by about 13% at almost
   no energy cost.** These three runs prompted the planned test in the next section and are reported separately from it. base and base_end
   bracket the wifi run on the same day. Both took exactly 398.7 ms in all 30 handshakes, with 0 receive timeouts,
   even though their RSSI differs by 11 dB (-57 vs -46). In the wifi run (RSSI -45), 16 of 30 handshakes needed one
   to five extra 50 ms connection events (mean 450.4 ms, max 648.7). There were 64 receive timeouts but no CRC
   errors: the Wi-Fi bursts made packets go missing rather than arrive corrupted. Energy rose only 0.6%
   (2.102 vs 2.090 mJ), because the extra time is spent waiting at low current. This is one Wi-Fi run; the planned
   test below repeats it.
2. **Weak link, -20 dBm (about -67 to -70 dBm):** both runs completed 30/30 with PER under 1% and a small time
   cost (+2.5% quiet, +5% streaming). The Wi-Fi difference is too small to separate from noise.
3. **Very weak link, -40 dBm (about -83 to -92 dBm): signal strength decides the outcome, and Wi-Fi doesn't show.**
   - Near -83 dBm, every run completed 30/30. Time was 1.7 to 3.3 times the baseline, energy 1.1 to 1.3 times,
     and PER 25 to 47%.
   - At -85 dBm, runs still completed: weak40_wifi (12-23) was 30/30 but took about 7 times as long (2767 ms),
     and weak40_r4 (-85 dBm at connect) was 30/30.
   - The failures came at -87 to -91 dBm: links dropped and attempts failed (weak40 at -87, 14/21; weak40_r2 at -88,
     0/3), or the boards never connected (weak40_wifi_r2 at -91).
   - Quiet and Wi-Fi runs overlap. Times were 694 and 1144 ms quiet against 894 and 1334 ms with Wi-Fi, and PER
     was 25% and 47% quiet against 36% and 42% with Wi-Fi. In each alternating pair the Wi-Fi run was about
     200 ms slower, but the drift between the pairs (about 450 ms) is larger, so no Wi-Fi claim is made at -40 dBm.
   - On 2026-12-23 the quiet run did worse than the Wi-Fi run, which also points to signal strength and the
     surroundings (people nearby, small drifts) mattering more than Wi-Fi at this level.
4. **The handshake never failed for cryptographic or protocol reasons.** Every failure was a radio failure: a
   dropped link or a timeout. Every completed handshake agreed on the key.

## Planned 0 dBm Wi-Fi test (2026-12-27, after the exploratory runs)

**Plan, written down before the runs** (`logs/rob/plan_wifi0_randomised_2026-12-27.md`, 03:11 UTC). It called for
8 runs of 30 handshakes at 0 dBm, same layout, with Mohammed outside the room. There were four quiet/Wi-Fi pairs, and
the order within each pair was drawn at random (seed 651609): Q W | W Q | Q W | Q W. All eight runs were to be
kept. The main outcome is mean handshake time per run, quiet against Wi-Fi; energy and receive timeouts are
secondary. Wi-Fi load: a phone running a 5 GB download over 2.4 GHz. Mohammed reports, from their own observation and
not logged, that they restarted the download for each Wi-Fi run and that its speed was 20 to 45 Mbit/s.

**What was run** (local time, +03:00):

| Start | Run | Mean / max ms | Slower than 400 ms | RX timeouts | Packets received (CRC errors) | Energy mJ | RSSI |
|---|---|---|---|---|---|---|---|
| 06:12 | base_r2 | 398.7 / 400.4 | 0 of 30 | 0 | 510 (0) | 2.088 | -46.5 |
| 06:18 | wifi_r2 | 457.1 | 18 of 30 | 57 | 501 (0) | 2.105 | -44 |
| 06:20 | base_r3 | 398.7 | 0 | 0 | 510 (0) | 2.088 | -47 |
| 06:25 | weak40_r5 (extra, -40 dBm quiet) | 1152.1 | 30 | 372 | 759 (257) | 2.530 | -84 |
| 06:29 | wifi_r3 | 452.1 | 19 | 59 | 501 (0) | 2.110 | -46 |
| 06:31 | wifi_r4 | 445.4 | 15 | 48 | 500 (0) | 2.102 | -47 |
| 06:34 | base_r4 | 398.7 | 0 | 0 | 510 (0) | 2.089 | -48 |
| 06:38 | wifi_r5 | 398.7 | 0 | 0 | 510 (0) | 2.089 | -46.5 |
| 06:42 | base_r5 | 398.7 / 400.4 | 0 | 0 | 510 (0) | 2.089 | -48 |

All runs were 30/30. Every figure was checked against the raw console logs and the PPK2 windows (30 per run).

**Deviations from the plan:**
- The order followed the draw only for the first pair. The actual sequence was Q W Q (extra -40 dBm run) W W Q W Q,
  so the set is not randomised as planned.
- weak40_r5, an extra -40 dBm quiet run, was added in the middle. It is not part of this comparison.
- base_r5, the fourth quiet run, was run last, after the other results had been seen, and on request.
- The run notes do not record the pair numbers.
- wifi_r5 looks exactly like a quiet run: every handshake took 398.7 ms, with 0 timeouts and the same 510 packets as
  every quiet run. Mohammed reports that the download was restarted for this run too, so it counts as a normal
  Wi-Fi run that showed no slowdown. The cause is unknown; possibilities include the Wi-Fi traffic moving to a
  channel away from the BLE data channels, or a lull in traffic.

**Result (main, all four Wi-Fi runs):** every quiet run took 398.7 ms. The Wi-Fi runs averaged 438.3 ms, which is
**+9.9%**. Energy stayed within 1% (quiet 2.088 to 2.089 mJ, Wi-Fi 2.089 to 2.110 mJ). As in the exploratory run,
Wi-Fi showed up as receive timeouts (48 to 59 per run) and one to several extra 50 ms connection events. There were
no CRC errors and no failures. The plan named no statistical test and no direction, so the test was added after
the runs. An exact permutation test on the 8 run means, using the absolute difference in means, gives two-sided
p = 10/70 = 0.14 (one-sided, Wi-Fi slower: 5/70 = 0.07). The test assumes random assignment, which the deviations
above weaken.

A sensitivity check leaving out wifi_r5 was considered while its download state was unclear, and dropped once
Mohammed reported that the download had been restarted for it.

**Reading:** at 0 dBm on this bench, nearby Wi-Fi traffic made the post-quantum handshake slower in three of four
Wi-Fi runs (+12 to +15%) and not at all in the fourth, about +10% on average, with no failures and no measurable
energy cost. The quiet runs were identical to within 2 ms across the whole day. With 4 runs per group the
difference is not statistically significant (two-sided p = 0.14), so this is consistent evidence of a modest
slowdown, not a proven effect.

## Limitations (state these in the thesis)

- One room, one blocked path, about 1.5 m. Signal strength varied by about 10 dB between sessions with nothing moved
  (people moving or sitting near the boards are a likely cause; Mohammed sat near the boards during weak40_r2).
- The Wi-Fi load is not characterised. The Wi-Fi channel was not recorded, and for the exploratory and -40 dBm runs
  the download speed and whether it lasted the whole run are unconfirmed. For the planned 0 dBm test, the restarted
  download and the 20 to 45 Mbit/s speed are Mohammed's own observations and were not logged. Per-channel error clusters in weak40_wifi_r3 (2416-2436 MHz) fit Wi-Fi
  channels 3 to 5, but quiet runs show clusters too, so this is weak evidence only.
- The phone next to the peripheral was meant to be in airplane mode for quiet runs from 2026-12-23 05:15 UTC. This
  was never confirmed for any run (asked for weak40_r2, no answer), and its state in the first four runs is unknown. The 12-23 runs lack connection RSSI (logging fixed on 12-27), and the first base run
  (12-23, 30 cm) lost its log lines and is not used.
- The plan changed during testing after seeing results: the distance was fixed at the bench layout, -40 dBm runs
  were repeated (r2 to r4), and an extra weak40_wifi retry (r3) followed the failed r2. Conditions were not
  randomised, though quiet and Wi-Fi alternated in the last -40 dBm pairs, and base and base_end bracket the 0 dBm
  Wi-Fi run.
- The planned 0 dBm test deviates from its random order, and base_r5 was added after seeing results (see the
  planned test section). Why wifi_r5 showed no slowdown is unknown.
- PER counts only what the central received (packets from the peripheral).

## Files

Raw data and scripts are on branch `robustness` of the pqble repo. Logs are in `logs/rob/`: per run, the PPK2
capture (.npz), the console log, per-handshake energy (.csv), `conditions.csv`, `bench_layout.md` (layout and
session notes), and `rob_summary.md/.csv`. Tools: `tools/run_rob.ps1`, `tools/summarize_rob.py`. Guide:
`ROBUSTNESS_TESTS.md`.
