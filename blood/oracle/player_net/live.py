#!/usr/bin/env python3
"""The live way to the internet (web/curl.blood) with the real curl, against a server on this computer alone: python3 oracle/player_net/live.py, in blood/.

It needs openssl, for a certificate that is thrown away."""
import http.server, os, shutil, ssl, subprocess, sys, tempfile, threading
from pathlib import Path

BIG = b"x" * 300_000


class Server(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    asked = []

    def log_message(self, *a): pass

    def answer(self, code, body=b"", **headers):
        self.send_response(code)
        for k, v in headers.items(): self.send_header(k.replace("_", "-"), v)
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        self.asked.append(dict(self.headers))
        path = self.path[1:]
        if path == "big": self.answer(200, BIG, Content_Length=str(len(BIG)))
        elif path == "moved": self.answer(302, b"gone", Location="/big", Content_Length="4")
        elif path == "http": self.answer(302, b"", Location=f"http://localhost:{plain.server_port}/big", Content_Length="0")
        elif path == "round": self.answer(302, b"", Location="/round", Content_Length="0")
        elif path == "cut": self.answer(200, BIG[:1000], Content_Length=str(len(BIG))); self.close_connection = True
        elif path == "endless":
            self.answer(200, Connection="close")
            try:
                while True: self.wfile.write(BIG)
            except OSError: pass
            self.close_connection = True
        elif path == "limit": self.answer(429, b"no", Retry_After="60", Content_Length="2")
        elif path == "nothing": self.close_connection = True
        else: self.answer(404, b"?", Content_Length="1")


def serve(tls):
    s = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Server)
    if tls: s.socket = tls.wrap_socket(s.socket, server_side=True)
    threading.Thread(target=s.serve_forever, daemon=True).start()
    return s


with tempfile.TemporaryDirectory() as d:
    key, cert = f"{d}/key.pem", f"{d}/cert.pem"
    subprocess.run(["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-keyout", key, "-out", cert, "-days", "1", "-subj", "/CN=localhost",
                    "-addext", "subjectAltName=DNS:localhost"], check=True, stderr=subprocess.DEVNULL)
    tls = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    tls.load_cert_chain(cert, key)
    good, plain = serve(tls), serve(None)
    at = f"https://localhost:{good.server_port}"
    want = {"big": "200 big 300000 whole", "moved": "200 big 300000 whole", "http": "NoAnswer", "round": "NoAnswer", "cut": "NoInternet", "endless": "too large",
            "limit": "429 limit 2 whole", "nothing": "NoInternet", "none": "404 none 1 whole"}
    urls = [f"{at}/{p}" for p in want]
    # no such name; nobody listens; not https; another name than the certificate's
    urls += ["https://nowhere.invalid/x", "https://localhost:1/x", f"http://localhost:{plain.server_port}/big", f"https://127.0.0.1:{good.server_port}/big"]
    expect = list(want.values()) + ["NoInternet", "NoAnswer", "NoAnswer", "NoAnswer"]
    # by itself: the whole workspace needn't be finished for it
    here, work = Path(__file__).parent, Path(d, "work")
    shutil.copytree(here.parent.parent / "web", work / "web")
    (work / "live").mkdir()
    shutil.copy(here / "live.blood", work / "live")
    (work / "workspace.blood").write_text('Workspace { members: ["web", "live"], toolchain: "0.0.30" }\n')
    (work / "live/package.blood").write_text('Package { name: "oracle.player_net", caps: [.Clock, .Env, .Process, .Stdio], deps: [Dep { name: "web", caps: [.Clock, .Process] }] }\n')
    subprocess.run(["blood", "build", "oracle.player_net.live.main", "-o", f"{d}/live"], cwd=work, check=True)
    env = {k: v for k, v in os.environ.items() if "proxy" not in k.lower()}
    run = lambda **more: subprocess.run([f"{d}/live", *urls], env=env | more, capture_output=True, text=True).stdout.splitlines()
    got = run(CURL_CA_BUNDLE=cert)
    bad = 0
    for u, g, w in zip(urls, got + [""] * len(urls), expect):
        ok = g.endswith(w)
        bad += not ok
        print("ok  " if ok else "FAIL", u.rsplit("/", 1)[1], "|", g, "" if ok else f"| not {w}")
    # what the server learns
    told = {k for h in Server.asked for k in h}
    ok = told == {"Host", "User-Agent", "Accept", "Accept-Language"} and all(h["User-Agent"] == "ETA-Player/2.8.1 ( https://github.com/etaaudio/ETA )" for h in Server.asked)
    print("ok  " if ok else "FAIL", "the server learns", sorted(told))
    # a certificate that this computer doesn't trust
    n = len(Server.asked)
    strangers = run()
    ok2 = all(s.startswith("Broken.") for s in strangers) and len(strangers) == len(urls) and len(Server.asked) == n
    print("ok  " if ok2 else "FAIL", "an unknown certificate: nothing is asked")
    sys.exit(bool(bad or not ok or not ok2))
