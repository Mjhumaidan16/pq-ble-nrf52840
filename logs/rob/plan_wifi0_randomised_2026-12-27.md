# Pre-registered plan: randomised Wi-Fi test at 0 dBm (written 2026-12-27T03:11Z, before any of these runs)

Purpose: test the 0 dBm Wi-Fi slowdown seen in the exploratory runs (base, wifi, base_end on 2026-12-27:
398.7 / 450.4 / 398.7 ms) with a randomised, paired design.

- 8 runs x 30 handshakes, setting C, TX 0 dBm, same bench layout (blocked path, about 1.5 m), Mohammed outside the room.
- Four pairs, each one quiet + one Wi-Fi run; order within each pair drawn at random (Python random, seed 651609):
  pair 1: base, wifi | pair 2: wifi, base | pair 3: base, wifi | pair 4: base, wifi
- Run names as saved by run_rob.ps1: base_r2..base_r5 and wifi_r2..wifi_r5, in run order:
  base_r2, wifi_r2, wifi_r3, base_r3, base_r4, wifi_r4, base_r5, wifi_r5.
- Fixed in advance:
  - All eight runs are kept, whatever they show.
  - Main comparison: mean handshake time (central e2e, successful runs) per run, quiet against Wi-Fi, within pairs.
  - Secondary: energy per handshake and RX timeouts.
  - The earlier base, wifi and base_end runs are reported separately, as the exploratory test that prompted this one.
- Commands (Mohammed runs them; same conditions/notes style as before):
  .\tools\run_rob.ps1 -Cond base -Tx 0 -Note "1.5 m, Wi-Fi quiet, randomised pair N"
  .\tools\run_rob.ps1 -Cond wifi -Tx 0 -Note "1.5 m, phone download 2.4 GHz, ch ?, ? Mbit/s, randomised pair N"

## What was actually run (recorded 2026-12-27T03:45Z, from conditions.csv and the console logs)

| Start (local, +03:00) | Run | Planned slot | Result |
|---|---|---|---|
| 06:12 | base_r2 | pair 1 base | 30/30, 398.7 ms, 0 RX timeouts, 2.088 mJ, RSSI -46.5 |
| 06:18 | wifi_r2 | pair 1 wifi | 30/30, 457.1 ms (18 of 30 slower), 57 RX timeouts, 2.105 mJ, RSSI -44 |
| 06:20 | base_r3 | (plan: pair 2 wifi) | 30/30, 398.7 ms, 0 RX timeouts, 2.088 mJ, RSSI -47 |
| 06:25 | weak40_r5 | not in plan (-40 dBm quiet) | 30/30, 1152 ms, PER 33.9%, 2.530 mJ, RSSI -84 |
| 06:29 | wifi_r3 | | 30/30, 452.1 ms (19 slower), 59 RX timeouts, 2.110 mJ, RSSI -46 |
| 06:31 | wifi_r4 | | 30/30, 445.4 ms (15 slower), 48 RX timeouts, 2.102 mJ, RSSI -47 |
| 06:34 | base_r4 | | 30/30, 398.7 ms, 0 RX timeouts, 2.089 mJ, RSSI -48 |
| 06:38 | wifi_r5 | | 30/30, 398.7 ms (0 slower), 0 RX timeouts, 2.089 mJ, RSSI -46.5 |
| - | base_r5 | planned | not run (may still be run) |

Deviations from the plan:
- Order: actual quiet/Wi-Fi sequence was Q W Q (−40 dBm extra) W W Q W, not the drawn Q W | W Q | Q W | Q W.
  From run 3 on the order no longer follows the draw, so the set is not fully randomised as planned.
- Only 3 of 4 quiet runs so far (base_r5 missing). One extra unplanned -40 dBm quiet run (weak40_r5) in the middle.
- Notes say "randomised" without the pair number. Wi-Fi notes: "phone 5 GB download 2.4 GHz, speed not shown".
- wifi_r5 looks exactly like a quiet run (all 30 at 398.7 ms, 0 RX timeouts, 510 packets received like every quiet
  run). Whether the download was still running is being asked. Not excluded or relabelled. (A 5 GB download started
  around 06:18 could have finished by 06:38 at a few tens of Mbit/s; that is a possibility, not a finding.)
- Every check of the raw logs matches: OK/FAIL lines, PPK2 windows (30 each), e2e and energy.

Preliminary numbers (final analysis waits for base_r5 / Mohammed's answer):
- Quiet runs base_r2..r4: 398.7 ms each, 0 RX timeouts.
- All Wi-Fi runs wifi_r2..r5 (main, as fixed in advance): run means 457.1, 452.1, 445.4, 398.7 -> mean 438.3 ms, +9.9%.
- Sensitivity check, without wifi_r5 (labelled, not the main result): 451.5 ms, +13.3%.
- Energy: quiet 2.088-2.089 mJ, Wi-Fi 2.089-2.110 mJ (at most +1%).

Update 2026-12-27T03:46Z: base_r5 run last (06:42 local), after the other results had been seen and on request: 30/30,
398.7 ms mean, 400.4 max, 0 RX timeouts, 0/510 CRC errors, 2.089 mJ, RSSI -48 (checked against raw logs).
Final: quiet 398.7 ms (all 4); Wi-Fi all 4 = 438.3 ms (+9.9%, permutation p 5/70 = 0.07, main); without wifi_r5 =
451.5 ms (+13.3%, p 1/35 = 0.03, sensitivity check only). wifi_r5 download status unknown. Report updated.
Correction 03:48Z: the plan named no test or direction; permutation test added afterwards. Main two-sided p = 10/70 = 0.14
(one-sided 5/70 = 0.07); sensitivity (no wifi_r5) p = 1/35 = 0.03 both ways.

Update 2026-12-27T03:56Z: Mohammed reports (own observation, not logged) that they restarted the download for every
Wi-Fi run, including wifi_r5, and that the speed was 20 to 45 Mbit/s. wifi_r5 therefore counts as a normal Wi-Fi run
that showed no slowdown, cause unknown. The sensitivity check without wifi_r5 is dropped. Main result unchanged:
438.3 ms, +9.9%, two-sided p = 0.14 (one-sided 0.07).
