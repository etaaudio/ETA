#!/usr/bin/env python3
"""Revision 1.9 group sync check (SPEC 10.3): two eta-rx --no-alsa --verify receivers play one
sender's group. Each reports, in `status`, which test-signal frame its simulated DAC plays at a
CLOCK_MONOTONIC_RAW time (sim_play). The offset between them must stay within BOUND_US from
START s to END s after both play, and the follower's slips must match the clocks' difference.
Revision 1.10 (SPEC 10.1): with --dacs, the same between the first two simulated DACs of one receiver.
usage: group_offset.py <leader.sock> <follower.sock> <rate> <ppm difference> [START END BOUND_US]
       group_offset.py --dacs <receiver.sock> <rate> <ppm difference> [START END BOUND_US]"""
import json, socket, sys, time

def status(path):
    s = socket.socket(socket.AF_UNIX)
    s.settimeout(2)
    s.connect(path)
    s.sendall(b"status\n")
    b = b""
    while not b.endswith(b"\n"):
        c = s.recv(65536)
        if not c:
            break
        b += c
    s.close()
    return json.loads(b)

DACS = sys.argv[1] == "--dacs"
if DACS:
    sys.argv[1] = sys.argv[2]   # the same socket for both: dacs[0] leads, dacs[1] follows

def playing(st, i):
    p = st.get("sim_play") if not DACS else (st.get("dacs") or [{}, {}])[i].get("sim_play")
    return p if p and p.get("signal") is not None else None

def slips_now(sa, sb):
    """Whoever is ready first leads, now and then the second one: the leader never slips, so the sum is the follower's."""
    return follower(sb).get("slips", 0) + (0 if DACS else follower(sa).get("slips", 0))

def follower(st):
    return (st.get("dacs") or [{}, {}])[1] if DACS else (st.get("sync") or {})

def main():
    a, b, rate, dppm = sys.argv[1], sys.argv[2], float(sys.argv[3]), float(sys.argv[4])
    start, end, bound = (float(x) for x in (sys.argv[5:8] if len(sys.argv) > 5 else (5, 30, 100)))
    t0 = time.monotonic()
    while not (playing(status(a), 0) and playing(status(b), 1)):
        if time.monotonic() - t0 > 20:
            sys.exit("group: FAIL: the receivers never both played the test signal")
        time.sleep(0.1)
    t0 = time.monotonic()
    worst, n, slips0, sa, sb = 0.0, 0, None, None, None
    while time.monotonic() - t0 < end:
        sa = status(a)
        sb = sa if DACS else status(b)
        pa, pb = playing(sa, 0), playing(sb, 1)
        if not (pa and pb):
            sys.exit("group: FAIL: a receiver stopped playing %.1f s in" % (time.monotonic() - t0))
        # b's signal frame at a's sampling time, then the difference in microseconds
        sig_b = pb["signal"] + (pa["raw_ns"] - pb["raw_ns"]) * rate / 1e9
        off = (pa["signal"] - sig_b) / rate * 1e6
        if slips0 is None and time.monotonic() - t0 >= start:
            slips0 = slips_now(sa, sb)
        if time.monotonic() - t0 >= start:
            worst = max(worst, abs(off))
            n += 1
        time.sleep(0.2)
    slips = slips_now(sa, sb) - (slips0 or 0)
    want = dppm * 1e-6 * rate * (end - start)
    ok = n > 10 and worst <= bound and 0.5 * want - 5 <= slips <= 1.5 * want + 5
    print("group: %s: worst offset %.1f us over %d samples (%g..%g s, bound %g us); follower %d slips, expected about %.0f"
          % ("PASS" if ok else "FAIL", worst, n, start, end, bound, slips, want))
    sys.exit(0 if ok else 1)

main()
