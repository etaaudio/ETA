# Multi-receiver output (groups): design

*   **Status:** accepted with the decisions at the end of this note
*   **Date:** 2026-12-15
*   **Protocol:** revision 1.9 (on top of 1.8, after the 2.4 MAX_PACKET rule in PR #21)

One sender plays the same audio to two or more receivers, and their DACs play each frame at the same moment.

## 1. Sessions: one unicast stream per receiver

*   The sender keeps a full revision 1.8 session with each group member: HELLO/CAPS, its own PROBE and `max_packet`, its own OPEN, generation, sequence and T_STATUS. Each member is an ordinary pairing on both sides, so nothing in Sections 2–9 changes.
*   **The audio is the same:** each cycle the sender reads the source once and sends the frames to every member that is streaming. Packets per cycle may differ with each member's `max_packet`. The cycle-start packets of all members go out back to back at the same deadline.
*   **Positions are per stream:** each member's stream starts at position 0 at its own OPEN_OK. The sender keeps `base_i` (group position at that member's OPEN_OK) and writes `group_pos − base_i`. A member that joins late or returns after a drop gets a normal new stream; the others are not touched.
*   **Send order rotates** every cycle (A,B then B,A), so neither member is always a packet behind. Over a second this averages out the bias, about 10–20 µs per packet ahead of it on 1 GbE.
*   **Why not multicast:** it would need group addressing on both bindings, a shared generation and `max_packet`, and new peer-filtering rules. Multicast over Wi-Fi is slow and lossy. For 2–4 receivers, unicast costs only bandwidth: DSD1024 is about 90 Mbit/s per member, which fits on GbE. Multicast can come later as an optimisation without changing the sync rules.

## 2. Play time: leader clock, followers align by lag

The DACs run on separate crystals, typically 10–100 ppm apart. Without resampling, only one DAC can set the speed.

*   **Leader:** one member, first in the user's list by default. The sender's clock loop follows the leader's PLAYED_POS exactly as today, so the leader stays bit-perfect.
*   **Lag** (new, measured by every 1.9 receiver): on each cycle-start AUDIO packet with position `p` that arrives at local time `t`:

    ```text
    lag = p − played_pos(t)        (frames; played_pos(t) = committed − OUTPUT_DELAY, moved to t at the DAC rate)
    ```

    The result is averaged (EMA, τ ≈ 0.5 s), converted to ns, and the configured `dac_latency_us` is added. Lag is the time between a frame arriving and the DAC playing it. Every member sees the same arrival front at the same moment. So if two members have equal lag, they play each frame at the same time. This works whatever their positions, `base_i` or packet sizes.
*   **Sender relay:** members report lag in STATUS (new TLV `SYNC_LAG`). About every 100 ms, the sender sends each follower a new SYNC message carrying `TARGET_LAG` = the leader's lag. When the sender speeds up or slows down, the lag of every member changes in the same way. So the relay only has to track the difference between the two DACs, which is a few µs per 100 ms. That makes 100 ms often enough.
*   **Follower start:** a follower that has a target starts output when `ring_ahead + fill ≥ target`. If the ring holds more than the target, it drops the extra frames first. Its first sound is then already aligned. Without a target, it waits up to 1 s and then starts normally.
*   **Follower drift: single-frame slips.** If `lag − target` is beyond ±0.75 frame, the follower drops one frame when it plays late, or plays the previous frame again when it plays early. It then moves its lag estimate by exactly one frame, so it does not correct twice. DoP streams slip two frames at a time (deadband 1¾ frames) so the 0x05/0xFA markers keep alternating. At 100 ppm and 48 kHz that is about 5 slips/s. Followers are **not bit-perfect** while slipping, and they count every slip. If the error is above 20 ms (after an underrun, for example), the follower realigns using the start rule.
*   **Buffer level:** the sender aims the leader at the largest BUFFER_MS among the members, so a Wi-Fi follower still has its cushion.
*   **Calibration:** each receiver has a `dac_latency_us` setting (default 0) for the DAC's own latency after the driver, which ALSA does not report. Real DACs differ, so this knob is needed.

## 3. A member that drops or is slow

*   **T_STATUS expires for a follower:** that member goes to FAULT on its own and the others play on. When it returns, it gets a new stream (with a new `base_i`) and aligns at start.
*   **T_STATUS expires for the leader:** the next member in the list becomes leader. The clock loop keeps its ppb and follows the new leader, and SYNC targets switch to that leader's lag. The new leader stops slipping (it gets no more SYNC) and becomes bit-perfect.
*   **Slow member (underruns, late packets):** this is local to that member. It refills by the start rule and realigns. The sender shows its counters.
*   **BUSY at a member** (another sender has it) or **no common format:** that member is left out and the sender reports why; the rest of the group plays. The group format is the source's pair if every member lists it, otherwise the best pair all members list (`eta_choose_wire` over the intersection of their CAPS).
*   **A pre-1.9 member** drops SYNC as an unknown type. It plays in sync at start (within the arrival jitter) but drifts. The sender marks it "not synced (receiver older than 1.9)".

## 4. SPEC.md changes (revision 1.9)

*   **1.3 Terms:** group, leader, follower, lag.
*   **6.3 Tags:** `0x23` SYNC_LAG (STATUS: lag ns as signed 4 bytes, then slips as unsigned 4 bytes) and `0x24` TARGET_LAG (signed 4 bytes, ns).
*   **7.1 Type:** `0x18` SYNC, sender → receiver: GENERATION and TARGET_LAG.
*   **7.2:** STATUS optional SYNC_LAG (a 1.9 receiver MUST send it while running); SYNC requires GENERATION and TARGET_LAG.
*   **New 10.3 Group sync:** how lag is measured; slips allowed only on a receiver that has a TARGET_LAG for its current generation, at most one frame at a time, counted; the follower start rule; a receiver with no SYNC (leader or solo) never slips.
*   **New 11.4 Groups:** sessions per member, rotating order, `base_i`, choosing and replacing the leader, buffer target = max, format intersection, joining and leaving.
*   **12.2:** a receiver row for SYNC. **Appendix A:** a SYNC example, checked in `test_proto.c`.

## 5. Picking receivers

*   **eta-send:** `--receivers <name|id>,<name|id>…` (the first is the leader), and status-socket commands `receivers` (list discovered ones, with group membership) and `group <id,id,…>`. Without it, behaviour is exactly as today (one receiver).
*   **eta-tui:** `eta-tui group <names…>` and a multi-select in the receiver view. Each member shows its role, lag error (µs) and slips.
*   **macOS:** `eta group <names…>` in the `eta` CLI (via XPC to etad). The menu-bar app gets checkboxes in its receiver list.
*   **ETA Player (Windows, being built in another session):** the same `group` socket command, so it only needs a multi-select. The other session gets the socket format when it is fixed.

## 6. Measuring sync

*   **In product:** the sender shows `lag_i − lag_leader` for each member. This is the controller's error and excludes network and DAC latency differences.
*   **CI (ground truth, no hardware):** `tests/ci_loopback.sh` gets a `group` binding. One sender and two `eta-rx --no-alsa` receivers run behind a Linux bridge in the namespace, with the simulated DACs at +60 and −40 ppm. Both run on one machine, so each simulated DAC knows exactly when it plays a given **test-signal index** (the `--verify` mapping makes this independent of `base_i`). Each receiver reports it on its status socket. The test asserts |offset| ≤ **100 µs** from 5 s to the end of a 30 s run, and checks that the follower's slips are close to the expected count (100 ppm × 30 s × rate).
*   **On hardware (acoustic):** connect both DAC outputs to the two inputs of one stereo ADC and play the test signal at **below −70 dBFS**. A small tool cross-correlates the recording and prints the offset. This is what `dac_latency_us` gets calibrated against.

    ```sh
    tools/eta-sync-measure.py signal quiet.wav --seconds 60      # white noise, peaks at -72 dBFS
    eta-send --iface <if> --file quiet.wav --receivers <rx1>,<rx2>
    # record both ADC inputs (rx1 left, rx2 right) at the same rate, then:
    tools/eta-sync-measure.py measure rec.wav                    # offset per second, median, spread
    ```

    With identical DACs the median should be near 0. A steady median is the DACs' latency difference: set `dac_latency_us` on rx2 to it (positive if rx2 plays later), restart, and measure again. The spread is what sync itself achieves.
*   **Unit tests:** `test_proto` (SYNC and SYNC_LAG bytes and Appendix A), and a new `common/eta_sync.c` with its own test for the lag estimator and the slip decision. This shared, pure logic is what eta-rx calls, so it can be tested without a network.

## Decisions (owner, 2026-12-15)

1.  Followers use single-frame slips (counted; not bit-perfect while slipping). The leader stays bit-perfect.
2.  One PR: eta-rx, eta-send (Linux and Windows), the Mac etad, the `eta` CLI and the app, plus eta-tui.
3.  Done means ≤ 100 µs in the CI two-receiver simulation.
4.  Also measured acoustically on the owner's two receivers into a stereo ADC, with the test signal below −70 dBFS.
