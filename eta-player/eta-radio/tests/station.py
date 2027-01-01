# A made-up station on this computer: python3 station.py <port> <mp3> <aac> <flac>. SPDX-License-Identifier: MIT
# /mp3 with titles, cut off after 6 seconds of sound the first time; /aac and /flac; /gone, /ogg, /list.
# /mp3-404-html-mp3: one answer after the other, the last one from then on. It says who asked on its output.
import http.server, socketserver, sys, time
port, files = int(sys.argv[1]), dict(zip(("mp3", "aac", "flac"), sys.argv[2:5]))
kinds = {"mp3": "audio/mpeg", "aac": "audio/aacp", "flac": "audio/flac"}
times = {}
class Station(http.server.BaseHTTPRequestHandler):
    def log_message(self, *a): pass
    def do_GET(self):
        name = self.path[1:]
        print(name, self.headers["User-Agent"], flush=True)
        if "-" in name:
            times[name] = times.get(name, 0) + 1; all = name.split("-"); how = all[min(times[name], len(all)) - 1]
            if how.isdigit(): return self.send_error(int(how))
            self.send_response(200); self.send_header("Content-Type", "text/html" if how == "html" else kinds[how]); self.end_headers()
            if how != "html": self.wfile.write(open(files[how], "rb").read()[:16000 * 6])
            return
        if name == "gone": return self.send_error(404)
        if name == "directory":   # a slow one: ten stations in a second
            self.send_response(200); self.end_headers()
            for i in range(10): self.wfile.write(('%s{"stationuuid":"%d","name":"Station %d","url_resolved":"https://s.example/%d","codec":"MP3","bitrate":128}' % (",\n" if i else "[", i, i, i)).encode()); self.wfile.flush(); time.sleep(0.1)
            self.wfile.write(b"]"); return
        if name in ("ogg", "list"):
            self.send_response(200); self.send_header("Content-Type", "application/ogg" if name == "ogg" else "audio/x-mpegurl"); self.end_headers(); return
        d = open(files[name], "rb").read(); times[name] = times.get(name, 0) + 1
        self.send_response(200); self.send_header("Content-Type", kinds[name])
        every = 4000 if name == "mp3" and self.headers["Icy-MetaData"] == "1" else 0
        if every: self.send_header("icy-metaint", str(every)); self.send_header("icy-br", "128, 128")
        if name == "aac": self.send_header("icy-audio-info", "bitrate=48;samplerate=48000;channels=2")
        self.end_headers()
        if name == "mp3": d = d[:16000 * 6] if times[name] == 1 else d[16000 * 6:]
        try:
            for i in range(0, len(d), every or 4000):
                b = d[i:i + (every or 4000)]
                if every and len(b) == every:
                    t = ("StreamTitle='Song %d';" % times[name]).encode() if i == 0 else b""
                    n = (len(t) + 15) // 16; b += bytes([n]) + t.ljust(n * 16, b"\0")
                self.wfile.write(b)
            if name != "mp3" or times[name] > 1: time.sleep(20)
        except OSError: pass
class S(socketserver.ThreadingMixIn, socketserver.TCPServer): daemon_threads = allow_reuse_address = True   # not HTTPServer: it looks up its own name before it listens, which can take seconds
S(("127.0.0.1", port), Station).serve_forever()
