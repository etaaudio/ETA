#!/usr/bin/env python3
"""Measure how far apart two ETA receivers play (group sync, SPEC 10.3) with a stereo ADC.

  eta-sync-measure.py signal out.wav [--seconds 60] [--rate 48000]
      A quiet noise WAV to play to the group (eta-send --file out.wav --receivers a,b):
      white noise whose peaks stay below -70 dBFS, so it is safe on any amplifier.
  eta-sync-measure.py measure rec.wav [--window 1.0]
      rec.wav: receiver 1's DAC on the left input, receiver 2's on the right, recorded together.
      Cross-correlates each window and prints the offset (right minus left, us; positive =
      receiver 2 plays later), then the median and spread. The median is what dac_latency_us
      on receiver 2 should absorb if the two DACs differ (SPEC 10.3).

Needs numpy."""
import argparse, sys, wave
import numpy as np

PEAK_DBFS = -72.0   # below the -70 dBFS ceiling for test signals through real gear


def make_signal(path, seconds, rate):
    rng = np.random.default_rng(1)
    x = rng.standard_normal(int(seconds * rate))
    x *= 10 ** (PEAK_DBFS / 20) / np.max(np.abs(x))   # peak at PEAK_DBFS
    s = np.round(x * 32767).astype("<i2")
    with wave.open(path, "wb") as w:
        w.setnchannels(2); w.setsampwidth(2); w.setframerate(rate)
        w.writeframes(np.repeat(s, 2).tobytes())   # the same noise on both channels
    print("%s: %.0f s of noise at %d Hz, peak %.1f dBFS" % (path, seconds, rate, 20 * np.log10(np.max(np.abs(s)) / 32768)))


def read_stereo(path):
    with wave.open(path, "rb") as w:
        ch, width, rate, n = w.getnchannels(), w.getsampwidth(), w.getframerate(), w.getnframes()
        raw = w.readframes(n)
    if ch != 2 or width not in (2, 3, 4):
        sys.exit("need a stereo 16-, 24- or 32-bit PCM WAV")
    if width == 3:   # 24-bit: widen to 32
        b = np.frombuffer(raw, np.uint8).reshape(-1, 3)
        a = (b[:, 0].astype(np.int32) << 8 | b[:, 1].astype(np.int32) << 16 | b[:, 2].astype(np.int32) << 24) >> 8
    else:
        a = np.frombuffer(raw, "<i2" if width == 2 else "<i4").astype(np.int64)
    a = a.reshape(-1, 2).astype(np.float64)
    return a[:, 0], a[:, 1], rate


def offset(l, r, max_lag, up=16):
    """Lag of r behind l in samples (to 1/up sample, then parabolic), and the peak's normalised height."""
    n = 1 << int(np.ceil(np.log2(2 * len(l))))
    X = np.conj(np.fft.rfft(l, n)) * np.fft.rfft(r, n)
    c = np.fft.irfft(X, n * up) * up   # band-limited interpolation: zero-padding the spectrum
    m = max_lag * up
    c = np.concatenate((c[-m:], c[:m + 1]))
    i = int(np.argmax(c))
    frac = 0.0
    if 0 < i < len(c) - 1:
        y0, y1, y2 = c[i - 1], c[i], c[i + 1]
        d = y0 - 2 * y1 + y2
        frac = 0.5 * (y0 - y2) / d if d else 0.0
    return (i - m + frac) / up, c[i] / (np.sqrt(np.dot(l, l) * np.dot(r, r)) or 1)


def measure(path, window):
    l, r, rate = read_stereo(path)
    w = int(window * rate)
    max_lag = rate // 100   # +-10 ms
    res = []
    for k in range(0, len(l) - w, w):
        a, b = l[k:k + w], r[k:k + w]
        lag, q = offset(a - a.mean(), b - b.mean(), max_lag)
        if q < 0.3:   # no shared signal in this window (silence, or a stream start)
            continue
        us = lag / rate * 1e6
        res.append(us)
        print("%7.1f s  %+8.1f us  (match %.2f)" % (k / rate, us, q))
    if not res:
        sys.exit("no window had the test signal on both channels")
    res = np.array(res)
    print("windows %d  median %+.1f us  spread (p5..p95) %+.1f .. %+.1f us  worst |offset| %.1f us"
          % (len(res), np.median(res), np.percentile(res, 5), np.percentile(res, 95), np.max(np.abs(res))))


def selftest():
    rate = 48000
    rng = np.random.default_rng(2)
    x = rng.standard_normal(rate * 3)
    shift = 7.3   # samples: 152 us
    X = np.fft.rfft(x)
    y = np.fft.irfft(X * np.exp(-2j * np.pi * np.fft.rfftfreq(len(x)) * shift), len(x))
    lag, q = offset(x[rate:2 * rate], y[rate:2 * rate], 480)
    assert abs(lag - shift) < 0.05 and q > 0.8, (lag, q)
    print("selftest ok: %.3f samples (want %.1f)" % (lag, shift))


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sp = p.add_subparsers(dest="cmd", required=True)
    g = sp.add_parser("signal"); g.add_argument("out"); g.add_argument("--seconds", type=float, default=60); g.add_argument("--rate", type=int, default=48000)
    m = sp.add_parser("measure"); m.add_argument("rec"); m.add_argument("--window", type=float, default=1.0)
    sp.add_parser("selftest")
    a = p.parse_args()
    if a.cmd == "signal": make_signal(a.out, a.seconds, a.rate)
    elif a.cmd == "measure": measure(a.rec, a.window)
    else: selftest()
