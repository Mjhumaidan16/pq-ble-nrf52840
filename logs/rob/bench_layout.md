Bench layout (all runs from 2026-12-23, photo bench_layout_2026-12-23.jpg): obstructed indoor path, not 1.5 m line of sight.
Peripheral (PPK2-powered, measured) on top of the desk, at the left end; central on a cardboard box on the floor under the desk,
next to the metal PC case, about 1.5 m apart in a straight line. The desk top (and possibly the PC case) is between them.
The "1.5 m" in each run's note means this layout. The layout was kept unchanged for all runs so they stay comparable.
A phone lies on the desk next to the peripheral. From 2026-12-23 05:15 UTC it stays there for every run, in airplane mode
(Wi-Fi and Bluetooth off) during quiet runs. Its state during the first four runs (weak20, weak20_wifi, weak40, weak40_wifi) is unknown.

Session 2026-12-27 (base, weak40_r2, weak40_wifi_r2), same layout, nothing moved:
- Run order changed from the plan: wifi and base_end will run before the last weak40 / weak40_wifi repeats.
- Mohammed sat near the boards during weak40_r2 (unlike 2026-12-23, as far as known); time near the boards in weak40_wifi_r2 is being checked.
- The link was weaker than on 2026-12-23. base (0 dBm): connection RSSI about -60 to -66 dBm, advertising RSSI -57 dBm.
  On 2026-12-23 weak20 (-20 dBm) already gave -67 to -70 dBm, i.e. about 10 dB less path loss. At -40 dBm the
  advertising RSSI was -88 to -92 dBm (2026-12-23: -85 to -88), at or below what the radio can receive.
- weak40_r2: no advertisement heard for 660 s. Then 3 handshake attempts (runs 0-2), each started (PPK2 window,
  keygen done) and failed when the link dropped (0x08 supervision timeout; code 6 = send failed), so 0/3. Between
  attempts several connections failed to establish (0x3e) before any handshake, which do not count as attempts.
  The 900 s capture limit ended the run after 3 attempts.
- weak40_wifi_r2: no connection at all in 900 s. 13 advertisements heard (-90 to -92 dBm), every connection request
  timed out (Zephyr "Connection creation timeout", 3 s), so no handshake started (0 PPK2 windows). Not a script or
  firmware fault: the same firmware build path gave 30/30 in base the same day, and RSSI/radio logging works.
- "40 Mbit/s" in the weak40_wifi_r2 note may be an example value, not a measurement (being checked). Wi-Fi channel unknown.
- Plan change made after seeing the -40 dBm results above: after wifi and base_end, repeats of weak20 and weak20_wifi
  replace the last two weak40 / weak40_wifi repeats (at -40 dBm the link was at or below the receiver's limit that day,
  so it could not show a Wi-Fi effect).
- weak40_wifi_r3: Mohammed's extra retry after weak40_wifi_r2 failed to connect; same layout and note. 30/30, connection
  RSSI -83 dBm (min -87), so the -40 dBm link was usable again. Both r2 and r3 stay in the data. Whether Mohammed was
  out of the room for r3, and whether 40 Mbit/s was measured, is being checked.
- Plan changed again after seeing r3: one quiet weak40 next, then wifi and base_end; the weak20 pair repeats are optional.
- weak40_wifi_r3: Mohammed was outside the room. He mentioned a "test of 200MB"; whether that is file size or speed is
  open, so 40 Mbit/s stays unconfirmed. Whether the download lasted the whole run is unknown.
- weak40_r3 (quiet, retry): 30/30, PER 25.4%, -83 dBm, same signal as weak40_wifi_r3 (PER 36.5%).
- Per-channel errors (only CRC errors per channel are logged, not packets per channel, so rates assume even hopping):
  weak40_wifi_r3 has its densest 20 MHz block of errors at 2416-2436 MHz (38% of errors, 27% if even; p~0.001 vs even),
  which would fit Wi-Fi channels 3-5. But the quiet weak40_r3 also has a cluster, at 2460-2478 MHz (39%, p~0.005),
  so clusters also appear without our download (frequency-selective fading on the blocked path, or other Wi-Fi nearby).
  The p values are optimistic (errors come in bursts). The channel pattern is weak evidence the download was active,
  not proof.
- Final runs 2026-12-27, in this order: weak40_r3 (quiet, 04:01), wifi (0 dBm, 04:07), weak40_wifi_r4 (04:10),
  base_end (04:19), weak40_r4 (quiet, 04:23). All 30/30. Mohammed was outside the room for weak40_wifi_r3; for the
  other runs of the day, where he was is not recorded beyond the notes above.
- Download speed, Wi-Fi channel, and whether the download lasted through weak40_wifi_r3, wifi and weak40_wifi_r4 are
  not confirmed (notes say "40 Mbit/s" or "?", "ch unknown"; a "200MB" test was mentioned, unclear if size or speed).
- Table checked against the raw logs on 2026-12-27: OK/FAIL lines, firmware SUMMARY, PPK2 window counts and e2e all match.
- No more runs planned.
- Phone airplane mode during quiet runs was the plan but is not confirmed for any run (asked for weak40_r2, no answer).
- 2026-12-27T03:11Z: randomised 0 dBm Wi-Fi test planned before running; plan, order (seed 651609) and analysis fixed in
  advance in plan_wifi0_randomised_2026-12-27.md. Earlier base/wifi/base_end = exploratory.
- Randomised 0 dBm runs done 06:12-06:38 local with deviations (order, missing base_r5, extra weak40_r5, wifi_r5 looks
  quiet); see plan_wifi0_randomised_2026-12-27.md.
- Added beside conditions.csv (whose notes are left as written: "phone 5 GB download 2.4 GHz, speed not shown"):
  for wifi_r2..wifi_r5 Mohammed reports, from memory and not logged, that the download was restarted for each run
  and ran at 20 to 45 Mbit/s. wifi_r5 is a normal Wi-Fi run with no slowdown, cause unknown.
