#!/usr/bin/env python3
"""A pretend etad for ETA's pictures: etad.py <socket> <file name of the song> <seconds>

ETA Player asks it as it asks the real one (eta-protocol/docs/status-socket.md). It says that the song plays on a receiver
called Living Room, and does nothing: no sound, no network. SPDX-License-Identifier: MIT
"""
import json, os, socket, sys

path, song, seconds = sys.argv[1], sys.argv[2], float(sys.argv[3])
DAC = {"id": "hw:CARD=DAC,DEV=0", "name": "USB DAC", "current": True, "in_use": True, "leader": True}
ROOM = {"id": "02:00:00:00:00:3f", "mac": "02:00:00:00:00:3f", "name": "Living Room"}
SAYS = {
    "status": {
        "ok": True, "version": 1, "role": "sender", "state": "STREAMING", "interface": "en7", "interface_mode": "auto", "paired": True, "receiver": "Living Room", "dac": "USB DAC",
        "device_format": "S16", "wire_format": "S16_LE", "rate": 44100, "io_running": True, "playing": True, "bit_perfect": True, "cycle_us": 500, "cycle_setting_us": 500,
        "buffer_ms": 20, "buffer_min_ms": 10, "level_ms": 20.0, "ppm": 4.2, "gaps": 0, "late_cycles": 0, "underruns": 0, "dropped": 0, "ahead": False, "dither": "auto", "crossfeed": "off", "album_queue": True, "auto_switch": True, "rx_outputs": [DAC],
        "rx": {"state": 2, "output_running": True, "gaps": 0, "late": 0, "underruns": 0, "output_delay": 882},
        "player": {"state": "playing", "track": song, "index": 1, "count": 8, "format": "16-bit", "rate": 44100, "position_s": 72.0, "duration_s": seconds, "bit_perfect": True},
    },
    "peers": {"ok": True, "paired": ROOM, "seen": [dict(ROOM, status="paired", detail="USB DAC", last_seen_s=0.1)], "group": [{"id": ROOM["id"], "name": ROOM["name"]}]},
    "interfaces": {"ok": True, "mode": "auto", "interfaces": [{"name": "en7", "kind": "ethernet", "label": "Ethernet", "mtu": 1500, "link": True, "selected": True}, {"name": "en0", "kind": "wifi", "label": "Wi-Fi", "mtu": 1500, "link": True, "selected": False}]},
}
if os.path.exists(path): os.unlink(path)
s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
s.bind(path)
s.listen(8)
while True:
    c, _ = s.accept()
    with c:
        try: c.sendall((json.dumps(SAYS.get(c.makefile().readline().strip(), {"ok": True})) + "\n").encode())
        except OSError: pass
