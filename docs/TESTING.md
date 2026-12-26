# Testing

Design item 6. Every test, how to run it, and what passing means.

## Unit tests

```sh
sh tests/run.sh               # macOS or Linux; ASan + UBSan, ThreadSanitizer for the histogram
SAN=undefined sh tests/run.sh # Raspberry Pi 4: AddressSanitizer can't start on its 39-bit address space
```

Covers the shared C code: SPEC Appendix A packets byte for byte, validation rules, the TLV index, the timeline (11 rates × 2 timebases × ±500 ppm, 8 simulated hours each), the clock loop (settling, freeze, underrun pause, cap), every format conversion, the test signal, histograms under a concurrent writer, config parsing and atomic state saves. Each suite prints `all passed`; any failure exits non-zero.

**Mac only:**

```sh
make -C eta-sender/mac test-driver       # the Core Audio plug-in, loaded in-process (no coreaudiod)
make -C eta-sender/mac test-etad         # etad sender cycle, interface scan + JSON, pairing bookkeeping
```

## Loopback test (Linux)

```sh
sh tests/ci_loopback.sh       # not root: runs itself in a user + network namespace, no sudo needed
SECS=5 PAIRS="S32_LE:44100" SIZES=1500 sh tests/ci_loopback.sh   # one quick run
PPM=80 SECS=30 sh tests/ci_loopback.sh                           # simulated DAC 80 ppm fast
```

`eta-send` streams the test signal to `eta-rx --no-alsa --verify` over a veth pair, for every format/rate pair in the design (16-bit at 44.1/48 kHz, 32-bit at 44.1–768 kHz and 1,411.2 kHz, packed 24-bit at 192 kHz), each at `max_packet` 1500 and 8960. **Pass:** every run prints `verify: PASS` (0 mismatched samples, 0 missing frames, 0 gaps, 0 underruns) and the script ends with `all runs bit-perfect`. It also prints arrival spacing (target: p99.9 within 500 ± 50 µs; met even without real-time priority on a Pi 4).

## Verify mode

`eta-rx --verify [--seconds n]` checks every sample after the test-signal preamble before it enters the receive ring, and exits 0 only when nothing mismatched and nothing was missing. Use it with any sender that plays the test signal: `eta-send` (default source), `eta play --testsignal 1 --format S24 --rate 96000` on the Mac, or a file from `eta-mkfile`.

## Test files

```sh
make -C linux                          # builds tools/eta-mkfile
tools/eta-mkfile --format S24 --rate 192000 --seconds 60 --out test.wav   # play it through any player in exclusive mode
tools/eta-mkfile --format S16 --rate 48000 --seconds 10 --raw --out test.raw
```

The test signal is full-scale noise: **never play it through speakers or headphones at volume.**

## End to end by hand

1. Receiver running (`eta-rx --status` shows the DAC), Mac installed (`eta status` READY).
2. `eta play --testsignal 1 --format S16 --rate 44100 --seconds 20` with the receiver run as `eta-rx --verify --seconds 30` (stop the service first) → `verify: PASS`.
3. Choose the ETA output, play music, watch `eta-tui` on both ends: gaps, late, underruns stay 0; level stays near 50 ms.

## Milestone exit tests

| Milestone | Exit test | State |
|---|---|---|
| M1 Linux receiver | CI loopback passes; 1 hour of Redbook from `eta-send` on reference hardware with 99.9% of arrivals within 500 ± 50 µs and `--verify` passing | Loopback passes; the 1-hour reference-hardware run awaits a `PREEMPT_RT` receiver |
| M2 Mac sender | `eta play --testsignal` for 1 hour → `eta-rx --verify` exits 0 | Short runs pass; 1-hour run not yet recorded |
| M3 plug-in | 10-minute test-signal WAV through a player in exclusive mode verifies, also on an `S32_LE`-only DAC | Not yet run |
| M4 clock loop | 8 hours on two DACs, one ≥100 ppm off, within Goals 1 and 6 | Not yet run |

## Feasibility (M0) results

[docs/spikes/M0.md](spikes/M0.md): BPF send path, Mac → Pi arrival timing, and the first Wi-Fi measurement.
