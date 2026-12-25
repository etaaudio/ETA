#!/usr/bin/env python3
"""SPEC 11.8: a second receiver joins the first one's running stream. How far apart do they play?
Both report the position their simulated DAC plays at a CLOCK_MONOTONIC_RAW time (sim_play); the sender's log
says at which position the second one entered. The median of the second half counts: a stalled test machine
throws single samples off. usage: join_offset.py <first.sock> <second.sock> <sender log> <seconds> [BOUND_US]"""
import json, socket, statistics, sys, time
def st(p):
    s=socket.socket(socket.AF_UNIX); s.settimeout(2); s.connect(p); s.sendall(b"status\n"); b=b""
    while not b.endswith(b"\n"):
        c=s.recv(65536)
        if not c: break
        b+=c
    return json.loads(b)
a,b,log,end=sys.argv[1],sys.argv[2],sys.argv[3],float(sys.argv[4])
t0=time.monotonic(); rows=[]; base=None
while time.monotonic()-t0<end:
    time.sleep(.1)
    if base is None:
        for l in open(log):
            if "joining the group at frame " in l: base=int(l.split("at frame ")[1])
    try: x,y=st(a),st(b)
    except OSError as e: rows.append((time.monotonic()-t0,None,"no socket",0,0,0)); continue
    p,q=x.get("sim_play"),y.get("sim_play")
    ok=base is not None and p and q
    off=(p["pos"]+(q["raw_ns"]-p["raw_ns"])*48000/1e9-q["pos"]-base)/48 if ok else None
    g=lambda z:(z.get("counters") or {}).get("underruns")
    rows.append((time.monotonic()-t0,off,(x.get("stream") or {}).get("buffered_ms"),(y.get("sync") or {}).get("slips"),g(x),g(y)))
bound=float(sys.argv[5]) if len(sys.argv)>5 else 100
late=[abs(r[1])*1000 for r in rows if r[1] is not None and r[0]>end/2]
ok=len(late)>10 and statistics.median(late)<=bound
print("join: %s: %s us apart (median of %d samples, bound %g us); buffer %s ms, the second one slipped %s frames"
      %("PASS" if ok else "FAIL","%.0f"%statistics.median(late) if late else "never both played",len(late),bound,*rows[-1][2:4]))
sys.exit(0 if ok else 1)
