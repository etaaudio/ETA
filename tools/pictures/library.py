#!/usr/bin/env python3
"""The made-up music library in ETA's pictures: library.py <folder>

Nothing in it is real: the artists, the albums and the songs are invented, the covers are drawn here, and the songs are silence.
Needs Pillow. SPDX-License-Identifier: MIT
"""
import math, os, random, struct, sys
from concurrent.futures import ThreadPoolExecutor
from PIL import Image, ImageDraw, ImageFilter, ImageFont

S = 1200   # drawn at this size, saved at half

# title, artist, year, genre, BPM, sample rate, bits, cover, its colours: ground, then what is drawn on it
ALBUMS = [
    ("Red Clay Radio", "Marlow Finch Trio", 1976, "Folk", 109, 44100, 16, "dunes", "#2a0f0a #f2b134 #e4572e #c1331f #7a1d12"),
    ("Atlas of Small Rooms", "Bright Cartography", 2014, "Indie", 104, 96000, 24, "rooms", "#efe3cb #c96f4a #3e6259 #e0b354 #26343a"),
    ("Letters to a Lighthouse", "Hana Orlov", 2009, "Classical", 96, 96000, 24, "lighthouse", "#0f2f5e #f6efe0 #d94f3d #2b6cb0 #f7d774"),
    ("Slow Neon", "Velvet Parallax", 1984, "Synthwave", 112, 44100, 16, "neon", "#120722 #ff3d9a #7b2ff7 #21d4fd #ffd166"),
    ("Green Room", "Nine Lantern Street", 1968, "Jazz", 107, 192000, 24, "circles", "#0e3b2e #1f7a54 #74c69d #d8f3dc #f4a259"),
    ("Room at the Harbour", "Odalys Verne", 1959, "Jazz", 101, 96000, 24, "stairs", "#d8c3a5 #8e8d8a #e98074 #e85a4f #3b3a39"),
    ("Paper Moonrise", "Paper Comets", 1998, "Electronic", 118, 44100, 16, "moon", "#1d2338 #f4e9cd #8d99ae #c9ada7 #4a4e69"),
    ("Citrus Hours", "Sol Aveline", 1972, "Soul", 98, 44100, 16, "citrus", "#ffb703 #fb8500 #fff3b0 #e85d04 #606c38"),
    ("Weather for Two", "Juniper Static", 2017, "Indie", 115, 48000, 24, "rain", "#8fb8c9 #f1faee #e63946 #457b9d #1d3557"),
    ("Pink Noise White Sand", "Tessellate Kids", 2020, "Electronic", 122, 44100, 16, "noise", "#f7c6d9 #ef5d92 #fff7f0 #c2185b #f9a8c4"),
    ("Kaleido", "The Quiet Engines", 2003, "Electronic", 126, 88200, 24, "kaleido", "#3a0ca3 #f72585 #4cc9f0 #ffd60a #7209b7"),
    ("Lattice", "Ivory Meridian", 2011, "Classical", 90, 96000, 24, "lattice", "#f2f0ea #1c1c1c #bdb8ad #8a8478 #d9d4c7"),
    ("Ultramarine", "Copper Fable", 2001, "House", 123, 44100, 16, "waves", "#0a1a6b #1f3fd1 #3f6bff #8fb2ff #f4f7ff"),
    ("North Window", "Odalys Verne", 1961, "Jazz", 106, 96000, 24, "window", "#20262e #f2d388 #a3b8c8 #556270 #dfe7ec"),
    ("Parallax", "Velvet Parallax", 1987, "Synthwave", 120, 44100, 16, "arcs", "#07323a #0fa3a3 #7ae0d6 #f2efe6 #e4572e"),
    ("Blue Shift", "The Quiet Engines", 2006, "Electronic", 128, 44100, 16, "shift", "#081c4b #1746c8 #4f86ff #a9c5ff #ffffff"),
    ("Harbour Lights Off", "Juniper Static", 2019, "Indie", 110, 48000, 24, "harbour", "#0b0d14 #f3c969 #26304a #d98e4a #4a5a86"),
    ("Rope and Tide", "Marlow Finch Trio", 1974, "Folk", 103, 44100, 16, "rope", "#1f5fa8 #f0e2c4 #c98f4e #123b6d #7db3e6"),
    ("Stairwell", "Nine Lantern Street", 1965, "Jazz", 99, 192000, 24, "spiral", "#e9e4d8 #2f2a26 #a63d2f #7c7468 #cbbfa9"),
    ("The Map Room", "Bright Cartography", 2016, "Indie", 116, 96000, 24, "contours", "#e7d8b1 #4f772d #90a955 #bc6c25 #31572c"),
]
# The album of all the pictures, and the song that plays in them.
FRONT = ["North Window", "Signal at the Quarry", "Ochre Afternoon", "Long Wave Lullaby", "Kiln Weather", "Two Dials, One Valley", "Dust on the Transmitter", "Red Clay Radio"]
SONGS = ["North Window", "Stairwell", "The Map Room", "Ultramarine", "Parallax", "Undertow", "Blue Shift", "Harbour Lights Off", "Rope and Tide", "Lantern Inventory", "Eleven Quiet Doors",
         "A Compass for Marigold", "Ferry Without a Bell", "Salt on the Ledger", "Orchard Telegraph", "Half a Meridian", "Borrowed Umbrella Waltz", "Cartographer's Tea", "Slow Tram to Verity", "Ink Before Rain"]


BUSY = {"rooms", "circles", "lattice", "spiral", "noise", "kaleido", "contours"}   # their names stand on a plain strip


def draw(kind, c, seed):
    """A square picture: `kind` drawn in the colours `c`, the first its ground."""
    r, im = random.Random(seed), Image.new("RGB", (S, S), c[0])
    d, m = ImageDraw.Draw(im), S // 2
    disc = lambda x, y, q, **k: d.ellipse((x - q, y - q, x + q, y + q), **k)
    if kind == "dunes":
        for q, col in ((330, "#6b2413"), (270, "#b5531c"), (205, c[1])): disc(790, 400, q, fill=col)
        for base, high, wide, off, col in ((640, 70, 520, 0, c[2]), (800, 90, 700, 2, c[3]), (980, 70, 620, 4, c[4])):
            d.polygon([(0, S)] + [(x, base + high * math.sin(x / wide * math.pi + off)) for x in range(0, S + 1, 8)] + [(S, S)], fill=col)
        d.line((300, 760, 300, 420), fill="#f6e7c8", width=10)   # the mast, and what it sends
        for q in (60, 115, 170): d.arc((300 - q, 420 - q, 300 + q, 420 + q), 200, 340, fill="#f6e7c8", width=9)
        disc(300, 420, 18, fill="#f6e7c8")
    elif kind == "rooms":
        def split(x, y, w, h, n):
            if n == 0 or min(w, h) < 170:
                d.rectangle((x + 9, y + 9, x + w - 9, y + h - 9), fill=r.choice(c[:4]), outline=c[4], width=9)
                q = min(w, h) * .45
                if r.random() < .7: d.pieslice((x + 9 - q, y + 9 - q, x + 9 + q, y + 9 + q), 0, 90, outline=c[4], width=7)
            elif w > h: k = int(w * r.uniform(.35, .65)); split(x, y, k, h, n - 1); split(x + k, y, w - k, h, n - 1)
            else: k = int(h * r.uniform(.35, .65)); split(x, y, w, k, n - 1); split(x, y + k, w, h - k, n - 1)
        split(70, 70, S - 140, S - 140, 4)
    elif kind == "lighthouse":
        d.polygon([(640, 330), (S, 90), (S, 470)], fill="#31598f"); d.polygon([(560, 330), (0, 190), (0, 430)], fill="#23497e")
        d.polygon([(530, 400), (670, 400), (720, 960), (480, 960)], fill=c[1])
        for y in (480, 660, 840): d.polygon([(530 - (y - 400) * .09, y), (670 + (y - 400) * .09, y), (670 + (y - 310) * .09, y + 90), (530 - (y - 310) * .09, y + 90)], fill=c[2])
        d.rectangle((545, 290, 655, 400), fill=c[4]); d.polygon([(525, 290), (675, 290), (600, 215)], fill=c[2])
        for i in range(5): d.polygon([(0, S)] + [(x, 930 + i * 58 + 16 * math.sin(x / 60 + i * 1.7)) for x in range(0, S + 1, 6)] + [(S, S)], fill=("#2b6cb0", "#235a96")[i % 2])
    elif kind == "neon":
        glow = Image.new("RGB", (S, S)); g = ImageDraw.Draw(glow)
        for i in range(7): q = 110 + i * 68; g.rounded_rectangle((m - q, m - q * .8, m + q, m + q * .8), 60, outline=c[1 + i % 4], width=14)
        im = Image.blend(im, Image.composite(glow.filter(ImageFilter.GaussianBlur(28)), im, Image.new("L", (S, S), 255)), .75)
        im.paste(glow, mask=glow.convert("L").point(lambda v: 255 if v > 20 else 0))
    elif kind == "circles":
        for y in range(4):
            for x in range(4):
                X, Y = 187 + x * 275, 187 + y * 275
                for q, col in ((125, c[1]), (88, c[2]), (50, c[3])): disc(X, Y, q, fill=c[4] if (x, y) == (2, 1) and q == 88 else col)
    elif kind == "stairs":
        for i in range(8): d.rectangle((i * 150, S - 130 - i * 125, S, S - i * 125), fill=(c[2], c[3], c[1])[i % 3])
        disc(290, 300, 135, fill=c[4])
    elif kind == "moon":
        for _ in range(130): x, y = r.randrange(S), r.randrange(S); disc(x, y, r.choice((2, 3, 5)), fill=c[1])
        disc(m, 560, 330, fill=c[1])
        for x, y, q in ((480, 470, 62), (700, 620, 90), (570, 720, 45), (690, 400, 38)): disc(x, y, q, fill="#e2d4b0")
        for i, col in enumerate((c[2], c[3], c[4])): d.polygon([(0, S)] + [(x, 800 + i * 120 + (55 if (x // 100 + i) % 2 else -25)) for x in range(0, S + 1, 100)] + [(S, S)], fill=col)
    elif kind == "citrus":
        for x, y, q, col in ((420, 430, 330, c[1]), (880, 880, 270, c[3]), (980, 260, 160, c[4]), (200, 980, 150, c[1])):
            disc(x, y, q, fill=col); disc(x, y, q * .88, fill=c[2])
            for i in range(9): d.pieslice((x - q * .8, y - q * .8, x + q * .8, y + q * .8), i * 40 + 4, i * 40 + 36, fill=col)
    elif kind == "rain":
        for _ in range(190): x, y = r.randrange(S), r.randrange(S); d.line((x, y, x - 22, y + 75), fill=c[1], width=5)
        for x, col in ((410, c[2]), (790, c[4])):
            d.line((x, 560, x, 940), fill=c[4], width=16); d.pieslice((x - 270, 360, x + 270, 900), 180, 360, fill=col)
            for k in (-180, 0, 180): d.pieslice((x + k - 90, 585, x + k + 90, 675), 180, 360, fill=c[0])
    elif kind == "noise":
        for y in range(24):
            for x in range(24): disc(25 + x * 50, 25 + y * 50, 3 + 21 * r.random() * (1 - y / 34), fill=c[1] if r.random() < .8 else c[3])
        d.polygon([(0, S)] + [(x, 850 + 60 * math.sin(x / 210)) for x in range(0, S + 1, 8)] + [(S, S)], fill=c[2])
    elif kind == "kaleido":
        for ring in range(6, 0, -1):
            for i in range(12):
                a, b, q = math.tau * (i - .5) / 12, math.tau * (i + .5) / 12, ring * 145
                d.polygon([(m, m), (m + q * math.cos(a), m + q * math.sin(a)), (m + q * 1.12 * math.cos((a + b) / 2), m + q * 1.12 * math.sin((a + b) / 2)), (m + q * math.cos(b), m + q * math.sin(b))], fill=c[(i % 2 * 2 + ring) % 5])
    elif kind == "lattice":
        for i in range(-12, 26): d.line((i * 100, 0, i * 100 + S, S), fill=c[1] if i % 3 == 0 else c[2], width=22); d.line((i * 100, S, i * 100 + S, 0), fill=c[1] if i % 4 == 0 else c[3], width=12)
    elif kind == "waves":
        for i in range(13): d.polygon([(0, S)] + [(x, 150 + i * 85 + (60 - i * 2) * math.sin(x / (150 + i * 9) + i * .8)) for x in range(0, S + 1, 6)] + [(S, S)], fill=(c[1], c[2], c[0], c[1], c[3])[i % 5])
        disc(890, 210, 92, fill=c[4])
    elif kind == "window":
        d.rectangle((330, 190, 870, 930), fill=c[2]); d.polygon([(330, 930), (330, 600), (560, 460), (870, 720), (870, 930)], fill=c[3]); disc(690, 360, 70, fill=c[4])
        for b in ((330, 190, 870, 930), (330, 190, 600, 560), (600, 560, 870, 930), (330, 560, 600, 930)): d.rectangle(b, outline=c[1], width=22)
        d.polygon([(330, 990), (870, 990), (1060, S), (140, S)], fill="#8d7a4c")
    elif kind == "arcs":
        for i in range(9): q = 1010 - i * 110; disc(S - 150, S - 100, q, fill=c[(1, 0, 2, 0)[i % 4]])
        disc(S - 150, S - 100, 110, fill=c[4]); disc(260, 270, 85, fill=c[3])
    elif kind == "shift":
        for i in range(26): w = 6 + i * 1.7; x = 30 + i * 45; d.rectangle((x, 120 + 90 * math.sin(i / 3), x + w, 1080 + 90 * math.sin(i / 3 + 1)), fill=c[1 + i * 3 // 26] if i != 17 else c[4])
    elif kind == "harbour":
        for i in range(14):
            x, h = i * 90, r.randrange(150, 420); d.rectangle((x, 640 - h, x + 84, 640), fill=c[2])
            for y in range(640 - h + 24, 620, 48):
                for k in (14, 50):
                    if r.random() < .22: d.rectangle((x + k, y, x + k + 18, y + 24), fill=c[1])
        for i in range(24): y = 665 + i * 22; w = r.randrange(60, 330); x = r.randrange(0, S - w); d.line((x, y, x + w, y), fill=r.choice((c[3], c[4], c[2])), width=8)
    elif kind == "rope":
        for k in range(3):
            for i in range(60): t = i / 59; x, y = 130 + 940 * t, 330 + k * 260 + 110 * math.sin(t * math.tau * 1.5 + k); d.ellipse((x - 46, y - 30, x + 46, y + 30), fill=c[1] if i % 2 else c[2], outline=c[3], width=5)
    elif kind == "spiral":
        for i in range(40, 0, -1): a, q = i * 24, i * 21; d.pieslice((m - q, m - q, m + q, m + q), a, a + 250, fill=(c[1], c[4], c[3], c[2])[i % 4])
        disc(m, m, 34, fill=c[0])
    elif kind == "contours":
        for X, Y, col, n in ((400, 420, c[1], 9), (850, 830, c[3], 8)):
            for i in range(n, 0, -1):
                pts = [(X + (i * 52 + 20 * math.sin(3 * a + i * .4) + 14 * math.sin(5 * a)) * math.cos(a), Y + (i * 46 + 18 * math.cos(2 * a + i * .3)) * math.sin(a)) for a in (math.tau * k / 180 for k in range(181))]
                d.polygon(pts, fill=c[2] if i == 1 else None); d.line(pts, fill=col, width=9)
        d.line((400, 420, 640, 560, 700, 740, 850, 830), fill=c[4], width=12)
    return im


def cover(a, i):
    im = draw(a[7], a[8].split(), i)
    if a[7] in BUSY: ImageDraw.Draw(im).rectangle((0, 0, S, 180), fill=a[8].split()[0])
    d, big, small = ImageDraw.Draw(im), ImageFont.load_default(58), ImageFont.load_default(38)
    ground = im.crop((40, 40, 760, 170)).resize((1, 1)).getpixel((0, 0))
    light = "#fbf6ea" if sum(ground) < 390 else "#1b1b1b"
    d.text((56, 44), a[0], font=big, fill=light); d.text((58, 114), a[1], font=small, fill=light)
    return im.resize((S // 2, S // 2), Image.LANCZOS)


def crc(data, poly, bits):
    c, top, mask = 0, 1 << (bits - 1), (1 << bits) - 1
    for b in data:
        c ^= b << (bits - 8)
        for _ in range(8): c = (c << 1 ^ poly if c & top else c << 1) & mask
    return c.to_bytes(bits // 8, "big")


def silence(path, rate, bits, seconds, tags):
    """A FLAC file of two silent channels: each frame says "all the same, 0", so that hours of it are written in a moment."""
    size, frames = 65535, max(1, rate * seconds // 65535)
    info = struct.pack(">HH", size, size) + bytes(6) + (rate << 44 | 1 << 41 | (bits - 1) << 36 | size * frames).to_bytes(8, "big") + bytes(16)
    said = [f"{k}={v}".encode() for k, v in tags.items()]
    notes = struct.pack("<I", 3) + b"ETA" + struct.pack("<I", len(said)) + b"".join(struct.pack("<I", len(x)) + x for x in said)
    with open(path, "wb") as f:
        f.write(b"fLaC" + b"\0" + len(info).to_bytes(3, "big") + info + b"\x84" + len(notes).to_bytes(3, "big") + notes)
        for n in range(frames):
            head = b"\xff\xf8\x70\x10" + chr(n).encode() + struct.pack(">H", size - 1)   # n as FLAC numbers its frames: like UTF-8
            frame = head + crc(head, 0x07, 8) + (b"\0" + bytes(bits // 8)) * 2
            f.write(frame + crc(frame, 0x8005, 16))


def album(i, a, to):
    """One folder: the cover, and silent songs with tags."""
    title, artist, year, genre, bpm, rate, bits = a[:7]
    r, folder = random.Random(title), os.path.join(to, artist, title)
    os.makedirs(folder); cover(a, i).save(os.path.join(folder, "cover.jpg"), quality=92)
    for n, song in enumerate(FRONT if i == 0 else r.sample(SONGS, 7), 1):
        silence(os.path.join(folder, f"{n:02} {song}.flac"), rate, bits, r.randrange(165, 420),
                dict(TITLE=song, ARTIST=artist, ALBUM=title, DATE=year, GENRE=genre, TRACKNUMBER=n, BPM=bpm + r.choice((0, 0, 0, 1, -1))))


if __name__ == "__main__":
    to = sys.argv[1]
    os.makedirs(to)
    with ThreadPoolExecutor(os.cpu_count()) as pool: list(pool.map(lambda x: album(x[0], x[1], to), enumerate(ALBUMS)))
    print(os.path.join(to, ALBUMS[0][1], ALBUMS[0][0]))
