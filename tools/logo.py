# Run: python3 tools/logo.py docs/images/logo   (needs fonttools and the ABC Favorit fonts installed)
# The app icon: rsvg-convert eta-icon.svg into an iconset, then iconutil -c icns -> mac/App/ETAPlayer.icns.
# Builds the ETA logo SVGs: the fifth-element mark, the app icon, and the lockup with
# the lettering in ABC Favorit (licensed weights only) turned into outlines.
import sys
from fontTools.ttLib import TTFont
from fontTools.pens.svgPathPen import SVGPathPen
from fontTools.pens.transformPen import TransformPen
from fontTools.pens.boundsPen import BoundsPen

FONTS = __import__("os").path.expanduser("~/Library/Fonts/")
OUT = sys.argv[1]

def text_path(font, text, size, x, baseline, tracking=0):
    """Outlines of text at size px, left edge x, on baseline; returns (d, width)."""
    f = TTFont(FONTS + font)
    gs, cmap, upm = f.getGlyphSet(), f.getBestCmap(), f["head"].unitsPerEm
    s = size / upm
    pen = SVGPathPen(gs)
    pos = 0
    for ch in text:
        g = cmap[ord(ch)]
        gs[g].draw(TransformPen(pen, (s, 0, 0, -s, x + pos * s, baseline)))
        pos += gs[g].width + tracking * upm
    return pen.getCommands(), (pos - tracking * upm) * s

def cap_height(font):
    f = TTFont(FONTS + font)
    return f["OS/2"].sCapHeight / f["head"].unitsPerEm

OUTER = "0,-70 66.6,-21.6 41.1,56.6 -41.1,56.6 -66.6,-21.6"
INNER = "0,-35 33.3,-10.8 20.6,28.3 -20.6,28.3 -33.3,-10.8"
SPOKES = "M0 -35 L0 -70 M33.3 -10.8 L66.6 -21.6 M20.6 28.3 L41.1 56.6 M-20.6 28.3 L-41.1 56.6 M-33.3 -10.8 L-66.6 -21.6"
WAVE = "M-90 0 C-70 -22 -48 -22 -28 0 S12 22 30 0 S70 -22 90 0"

def mark(ink, gold, k=1.0):
    return (f'<g fill="none" stroke-linejoin="round" stroke-linecap="round">'
            f'<polygon points="{OUTER}" stroke="{ink}" stroke-width="{3*k}"/>'
            f'<polygon points="{INNER}" stroke="{ink}" stroke-width="{2*k}" opacity="0.7"/>'
            f'<path d="{SPOKES}" stroke="{ink}" stroke-width="{2*k}" opacity="0.7"/>'
            f'<path d="{WAVE}" stroke="{gold}" stroke-width="{4*k}"/></g>')

def svg(w, h, body):
    return f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {w} {h}" width="{w}" height="{h}">{body}</svg>\n'

THEMES = {"light": ("#2e2a6e", "#c9a23f"), "dark": ("#c7c2f5", "#e8c872")}

for name, (ink, gold) in THEMES.items():
    open(f"{OUT}/eta-mark-{name}.svg", "w").write(svg(200, 150, f'<g transform="translate(100,77)">{mark(ink, gold)}</g>'))
    # Lockup: mark, then ETA (Favorit Expanded Medium) with caps as tall as the inner pentagon
    # band, and the tagline (Favorit Book) under it.
    big = "ABCFavoritExpanded-Medium.otf"
    size = 96 / cap_height(big)
    eta, w1 = text_path(big, "ETA", size, 230, 125, tracking=0.04)
    tag, w2 = text_path("ABCFavorit-Book.otf", "aEther Transport Audio", 25, 233, 168, tracking=0.02)
    W = int(230 + max(w1, w2) + 30)
    body = (f'<g transform="translate(112,95) scale(1.1)">{mark(ink, gold, 1.15)}</g>'
            f'<path d="{eta}" fill="{ink}"/><path d="{tag}" fill="{ink}" opacity="0.75"/>')
    open(f"{OUT}/eta-lockup-{name}.svg", "w").write(svg(W, 190, body))

# App icon (same in both themes): the mark on an indigo rounded square.
icon = (f'<rect x="0" y="0" width="1024" height="1024" rx="230" fill="#1e1b4b"/>'
        f'<g transform="translate(512,525) scale(4.4)">{mark("#c7c2f5", "#e8c872", 1.2)}</g>')
open(f"{OUT}/eta-icon.svg", "w").write(svg(1024, 1024, icon))
