#!/usr/bin/env python3
"""talk.py C_RECEIVER BLOOD_RECEIVER CARDS.so [SEED...]

2.8.1's receiver and 2.B's hear the same random conversation at the same time: up to seven senders that say anything, broken packets included,
and commands on the status socket. Every answer and every line of the log must be the same. Needs root, or `unshare -rn`.
CARDS.so is oracle/c/rx_pretend_alsa.c, built with -DPRELOAD: two sound cards to switch between."""
import concurrent.futures, difflib, itertools, json, os, random, re, socket, struct, subprocess, sys, tempfile, time

STEPS, GAP = 1000, 0.0197   # 19.7 ms: no timeout is a multiple of it
AUDIO, HELLO, OPEN, CLOSE, PROBE, SET, SYNC, UPDATE, STATUS, NACK = 1, 0x10, 0x12, 0x14, 0x15, 0x17, 0x18, 0x19, 0x20, 0x21
SIZE = {0x01: 4, 0x02: 6, 0x03: 8, 0x04: 8, 0x10: 8, 0x11: 8}   # a frame's bytes, by format
CARDS = ['hw:CARD=Card0,DEV=0', 'hw:CARD=Card11,DEV=0']
MAC = [bytes([2, 0, 0, 0, 1, k]) for k in range(7)]
ID = [bytes([k + 1]) * 16 for k in (0, 1, 2, 3, 0, 1, 4)]       # 4 and 5 are 0 and 1 at another address
HOST = [None, b'h' * 16, b'h' * 16, None, None, b'h' * 16, None]
NAME = [b'Mac', 'Alice’s "Mac"'.encode(), b'', b'bad\xff\x01name', b'Mac', b'x' * 200, 'Café box'.encode()]
NAMED = [i for i, name in zip(ID, NAME) if name]
SAY = ['status', 'buffer 20', 'buffer 1.5', 'buffer x', 'outputs', 'output ' + CARDS[1], 'output ' + CARDS[0], 'output ' + ' '.join(CARDS),
       f'latency {CARDS[0]} 3000', f'latency {CARDS[1]} -7', 'latency nope 1', 'latency', 'pair ' + ID[3].hex(), 'pair zz',
       'unpair ' + ID[1].hex(), 'unpair ' + ID[0].hex(), 'unpair', '', 'nonsense', 'remote off']
# who speaks, and how often each kind of packet comes: everybody at once; a few who open streams and take over; mostly sound
MIXES = [
    dict(who=[0, 0, 0, 1, 1, 2, 3, 4, 5, 6], hello=12, open=18, close=6, probe=4, set=12, sync=8, update=3, broken=5, sound=25, say=7),
    dict(who=[0, 0, 1, 1, 2], hello=12, open=30, close=2, probe=2, set=6, sync=8, update=3, broken=5, sound=25, say=7),
    dict(who=[0, 1, 1, 2], hello=5, open=30, close=5, sync=5, sound=50, say=5),
]

u16 = lambda v: struct.pack('<H', v & 0xffff)
u32 = lambda v: struct.pack('<I', v & 0xffffffff)
def tlvs(*fields): return b''.join(bytes([tag, len(v)]) + v for tag, v in fields)
def packet(kind, body, epoch=7): return b'WF' + bytes([1, kind]) + u16(epoch) + u16(len(body)) + body


def conversation(seed):
    """What is said, step by step: (sender, packet) or ('socket', command). It depends on the seed alone."""
    r, mix, playing, asked, generation = random.Random(seed), MIXES[seed % len(MIXES)], {}, {}, 100
    rare = lambda often, seldom, p=.3: r.choice(seldom if r.random() < p else often)
    kinds = [k for k in mix if k != 'who']

    def hello(k):
        t = [(0x01, r.choice([b'\1', b'\1', b'\1\2', b'\2', b''])), (0x02, NAME[k]), (0x19, ID[k])]
        if HOST[k]: t.append((0x1e, HOST[k]))
        if r.random() < .08: t.pop(r.randrange(len(t)))
        return packet(HELLO, tlvs(*t))

    def opening(k):
        nonlocal generation
        if k in asked and r.random() < .15: return asked[k]                              # once more, as when the answer got lost
        generation += r.randrange(1, 3)
        fmt = rare([4, 2], [1, 2, 3, 4, 16, 17, 9])
        t = [(0x07, u16(generation)), (0x08, bytes([fmt])), (0x09, u32(rare([48000, 44100], [44100, 48000, 192000, 88200, 1411200, 12345]))),
             (0x05, u16(rare([1500], [8960, 600, 64, 0], .1))), (0x0a, bytes([rare([1], [0, 2, 4], .15)])),
             (0x0b, u16(rare([500], [250, 125, 4000, 333])))]
        if r.random() < .5: t.append((0x1d, b''))                                       # take over
        if r.random() < .25: t.append((0x2f, u32(rare([10**6, 300000], [0, 48000, 2**32 - 1]))))   # a song sent ahead
        if r.random() < .1: t.pop(r.randrange(len(t)))
        if fmt in SIZE: playing[k] = [generation, fmt, 0]
        asked[k] = packet(OPEN, tlvs(*t), rare([7], [9], .1))
        return asked[k]

    def settings():
        t = []
        if r.random() < .35: t.append((0x1a, u16(r.choice([10, 20, 120, 500, 501, 9, 0]))))
        if r.random() < .35: t.append((0x25, u32(r.choice([1000, 350, 349, 15500, 500000, 2**32 - 1]))))
        if r.random() < .3:
            for _ in range(r.choice([1, 1, 1, 2, 2, 5])): t.append((0x1c, rare([c.encode() for c in CARDS], [b'nonsense', b'', b'y' * 70])))
        if r.random() < .25: t.append((0x1f, r.choice(ID + [b'?' * 16, b'short'])))
        return packet(SET, tlvs(*t))

    def broken(k):
        p = bytearray(r.choice([opening, hello])(k))
        for _ in range(r.randrange(1, 4)): p[r.randrange(len(p))] = r.randrange(256)
        return bytes(p[:r.randrange(1, len(p) + 1)] if r.random() < .4 else p)

    def sound(k):
        g, fmt, pos = playing[k]
        playing[k][2] += 100
        return b'WF\1\1' + struct.pack('<HHIIQ', g, 100, pos // 100, 1, pos) + bytes(100 * SIZE[fmt])

    for n in range(STEPS):
        k, kind = r.choice(mix['who']), r.choices(kinds, [mix[x] for x in kinds])[0]
        if n < 3: k, kind = n, 'hello'
        g = playing.get(k, [r.randrange(300)])[0]
        if kind == 'say' or kind == 'sound' and not playing: yield 'socket', r.choice(SAY)
        elif kind == 'sound':
            k = r.choice(list(playing))
            yield k, sound(k)
        else:
            yield k, {'hello': lambda: hello(k), 'open': lambda: opening(k), 'set': settings, 'broken': lambda: broken(k),
                      'close': lambda: packet(CLOSE, tlvs((0x07, u16(g)))),
                      'probe': lambda: packet(PROBE, tlvs((0x17, u16(r.choice([1500, 64]))), (0x18, b'p' * r.randrange(200)))),
                      'sync': lambda: packet(SYNC, tlvs((0x07, u16(g)), (0x24, u32(r.choice([20000000, 50000000, 1, 0, -5, 2**31 - 1, 1000000001]))))),
                      'update': lambda: packet(UPDATE, tlvs((0x28, bytes([r.randrange(6)])), (0x2a, u32(0)), (0x2b, b'z' * 50)))}[kind]()


def text(b):
    """2.B writes ? for each byte that isn't text; 2.8.1 passes it on."""
    s = b.decode('utf-8', 'surrogateescape')
    return ''.join('?' if ord(c) < 32 or ord(c) == 127 or 0xdc80 <= ord(c) <= 0xdcff else c for c in s)


# measured, so never the same twice
LIVE = set('''uptime_s packets_per_s bytes_per_s arrival_us write_us stream counters missing_cycles cpu sync late_ms net drops error_ns drift_ppm slips
              underruns restarts repeats'''.split())
def shape(v):
    if isinstance(v, dict): return {k: '~' if k in LIVE else shape(x) for k, x in v.items()}
    return [shape(x) for x in v] if isinstance(v, list) else v


class Receiver:
    def __init__(self, program, cards, folder, name):
        self.folder, self.at, self.answers = folder, f'{folder}/socket', []
        here, self.there = f'us-{name}', f'rx-{name}'
        subprocess.run(f'ip link add {here} up type veth peer name {self.there} && ip link set {self.there} up', shell=True, check=True)
        with open(f'{folder}/device_id', 'w') as f: f.write('A' * 16)
        with open(f'{folder}/conf', 'w') as f:
            f.write(f'interface = {self.there}\nmode = sleep\ndnssd = off\nstate_dir = {folder}\nalsa_device = hw:0\nname = box\n')
        self.log = open(f'{folder}/log', 'wb')
        self.process = subprocess.Popen([program, '--config', f'{folder}/conf', '--status-socket', self.at], stdout=self.log, stderr=self.log,
                                        env={**os.environ, 'LD_PRELOAD': cards})
        self.link = socket.socket(socket.AF_PACKET, socket.SOCK_RAW, socket.htons(0x88B5))
        self.link.bind((here, 0x88B5))
        promiscuous = struct.pack('iHH8s', socket.if_nametoindex(here), 1, 0, b'')   # each sender has its own address
        self.link.setsockopt(263, 1, promiscuous)
        self.link.setsockopt(263, 23, 1)                                             # and not what we send
        self.link.setblocking(False)

    def say(self, n, who, what):
        if who != 'socket':
            self.link.send(b'\xff' * 6 + MAC[who] + b'\x88\xb5' + what.ljust(46, b'\0'))
            return
        with socket.socket(socket.AF_UNIX) as s:
            s.settimeout(5)
            s.connect(self.at)
            s.sendall(what.encode() + b'\n')
            said = b''.join(iter(lambda: s.recv(65536), b''))
        try: said = json.dumps(shape(json.loads(said)), ensure_ascii=False).encode('utf-8', 'surrogateescape')
        except ValueError: pass
        self.answers.append(f'step {n}: "{what}": {text(said)}')

    def hear(self, n):
        while True:
            try: b = self.link.recv(9000)
            except BlockingIOError: return
            p, fields, at = b[14:], [], 8
            # STATUS and NACK come on the receiver's own time; rx_tests.blood compares what a NACK says
            if p[3] in (AUDIO, STATUS, NACK): continue
            end = 8 + struct.unpack('<H', p[6:8])[0]
            while at < end:
                tag, v = p[at], p[at + 2:at + 2 + p[at + 1]]
                at += 2 + len(v)
                if tag in (0x2e, 0x2f): v = b''                         # how much memory is free
                field = v.hex()
                if tag == 0x22:
                    # a waiting sender that never says its name: 2.8.1 can give it the name of the one it pushed out of the list
                    field = v[:16].hex() + (f'({text(v[17:])})' if v[:16] in NAMED else '')
                fields.append(f'{tag:02x}:{field}')
            self.answers.append(f'step {n}: to {b[:6].hex()} {p[3]:02x} {" ".join(fields)}')

    def end(self):
        """What it answered, and its log, without the names of its own folder and network link."""
        self.process.terminate()
        self.answers.append(f'exit {self.process.wait(10)}')
        with open(f'{self.folder}/log', 'rb') as f: log = [text(x) for x in f.read().split(b'\n')]
        return [[x.replace(self.folder, 'FOLDER').replace(self.there, 'LINK') for x in lines] for lines in (self.answers, log)]


def talk(programs, cards, seed):
    with tempfile.TemporaryDirectory() as d:
        both = []
        try:
            for x, program in zip('cb', programs):
                os.mkdir(f'{d}/{x}')
                both.append(Receiver(program, cards, f'{d}/{x}', f'{x}{seed}'))
            until = time.monotonic() + 5
            while not all(os.path.exists(x.at) for x in both) and time.monotonic() < until: time.sleep(.05)
            time.sleep(.3)   # and it listens
            start = time.monotonic()
            for n, (who, what) in enumerate(conversation(seed)):
                for x in both: x.say(n, who, what)
                while (left := start + (n + 1) * GAP - time.monotonic()) > 0: time.sleep(left)
                for x in both: x.hear(n)
            (answers, log), (others, other_log) = [x.end() for x in both]
        finally:
            for x in both:
                x.process.kill()
                subprocess.run(['ip', 'link', 'del', x.there])
    # not which step it was: an answer can come just before the next one, or just after
    plain = lambda lines: [re.sub('^step [0-9]+', '', x) for x in lines]
    different = []
    for one, other in ((answers, others), (log, other_log)):
        for how, a, b, c, d in difflib.SequenceMatcher(None, plain(one), plain(other), False).get_opcodes():
            if how != 'equal': different += itertools.zip_longest(one[a:b], other[c:d], fillvalue='(nothing)')
    return different, len(answers), sum(' 13 ' in a for a in answers), len(log)


def main():
    *programs, cards = map(os.path.abspath, sys.argv[1:4])
    seeds, bad = [int(s) for s in sys.argv[4:]] or range(6), 0
    with concurrent.futures.ProcessPoolExecutor(len(seeds)) as pool:
        for seed, run in [(s, pool.submit(talk, programs, cards, s)) for s in seeds]:
            different = show(seed, *run.result())
            # A receiver that the computer holds up for 100 ms leaves an OPEN unanswered, and the sender asks again. So once more: a real
            # difference comes back.
            bad += different and show(seed, *pool.submit(talk, programs, cards, seed).result())
    sys.exit(bad > 0)


def show(seed, different, answers, streams, lines):
    """True: something is wrong."""
    print(f'seed {seed}: {answers} answers, {streams} streams opened, {lines} log lines, {len(different)} different', flush=True)
    for one, other in different[:6]:
        at = max(len(os.path.commonprefix([one, other])) - 60, 0)
        print(f'  {one[:40]} ...\n    2.8.1: {one[at:at + 160]}\n    2.B:   {other[at:at + 160]}')
    return bool(different) or streams < 10   # so few: it tested nothing


if __name__ == '__main__': main()
