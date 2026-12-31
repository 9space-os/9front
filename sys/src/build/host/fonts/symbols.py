#!/usr/bin/env python3
"""Makes /lib/font/ttf/Symbols-Regular.ttf: signs for buttons and the like that neither Inter nor Go has, which ui(4)
takes from here. They are drawn below, so the font is this tree's own (MIT). Needs fontTools:

  python3 sys/src/build/host/fonts/symbols.py

A sign is a list of outlines on an em of 1000, its middle at (400, 350), its advance 800."""
import math
import os

from fontTools.fontBuilder import FontBuilder
from fontTools.pens.ttGlyphPen import TTGlyphPen

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../../../../lib/font/ttf/Symbols-Regular.ttf")
X, Y, W = 400, 350, 70  # the middle, and the width of a line


def clockwise(p):
    area = sum(a[0] * b[1] - b[0] * a[1] for a, b in zip(p, p[1:] + p[:1]))
    return p if area < 0 else p[::-1]


def poly(*p):
    return ("poly", clockwise(list(p)))


def rect(x0, y0, x1, y1):
    return poly((x0, y0), (x0, y1), (x1, y1), (x1, y0))


def hole(x0, y0, x1, y1):
    return ("poly", clockwise([(x0, y0), (x0, y1), (x1, y1), (x1, y0)])[::-1])


def line(a, b, w=W):
    d = math.hypot(b[0] - a[0], b[1] - a[1])
    nx, ny = (a[1] - b[1]) / d * w / 2, (b[0] - a[0]) / d * w / 2
    return poly((a[0] + nx, a[1] + ny), (b[0] + nx, b[1] + ny), (b[0] - nx, b[1] - ny), (a[0] - nx, a[1] - ny))


def disc(x, y, r, inside=False):
    # Off-curve points of eight arcs.
    k = r / math.cos(math.pi / 8)
    p = [(x + k * math.sin(math.pi * (2 * i + 1) / 8), y + k * math.cos(math.pi * (2 * i + 1) / 8)) for i in range(8)]
    return ("curve", p[::-1] if inside else p)


def ring(x, y, r, w=W):
    return [disc(x, y, r), disc(x, y, r - w, True)]


def frame(r=300, w=60):
    return [rect(X - r, Y - r, X + r, Y + r), hole(X - r + w, Y - r + w, X + r - w, Y + r - w)]


def star():
    # Four points, drawn in.
    p = [(X + r * math.sin(i * math.pi / 4), Y + r * math.cos(i * math.pi / 4)) for i, r in enumerate([360, 125] * 4)]
    return [poly(*p)]


def arrow(y, x0, x1):
    s = 1 if x1 > x0 else -1
    return [line((x0, y), (x1 - s * 100, y), 60), poly((x1, y), (x1 - s * 170, y + 120), (x1 - s * 170, y - 120))]


SIGNS = {
    "▾": [poly((X - 210, Y + 120), (X + 210, Y + 120), (X, Y - 170))],
    "▴": [poly((X - 210, Y - 120), (X + 210, Y - 120), (X, Y + 170))],
    "▸": [poly((X - 120, Y - 210), (X - 120, Y + 210), (X + 170, Y))],
    "◂": [poly((X + 120, Y - 210), (X + 120, Y + 210), (X - 170, Y))],
    "✕": [line((X - 240, Y - 240), (X + 240, Y + 240), 80), line((X - 240, Y + 240), (X + 240, Y - 240), 80)],
    "❚": [rect(X - 100, Y - 330, X + 100, Y + 330)],
    "☰": [rect(X - 300, y - 40, X + 300, y + 40) for y in (Y - 220, Y, Y + 220)],
    "◫": frame() + [rect(X - 30, Y - 260, X + 30, Y + 260)],
    "⊟": frame() + [rect(X - 260, Y - 30, X + 260, Y + 30)],
    "✦": star(),
    "✎": [
        poly((X - 190, Y - 110), (X + 170, Y + 250), (X + 270, Y + 150), (X - 90, Y - 210)),
        poly((X - 215, Y - 145), (X - 125, Y - 235), (X - 290, Y - 310)),
        poly((X + 195, Y + 275), (X + 240, Y + 320), (X + 340, Y + 220), (X + 295, Y + 175)),
    ],
    "◉": ring(X, Y, 320, 60) + [disc(X, Y, 170)],
    "⌕": ring(X - 60, Y + 70, 230) + [line((X + 90, Y - 80), (X + 290, Y - 280), 90)],
    "⋮": [disc(X, y, 60) for y in (Y - 240, Y, Y + 240)],
    "⇄": arrow(Y + 140, X - 320, X + 320) + arrow(Y - 140, X + 320, X - 320),
}


def draw(outlines):
    pen = TTGlyphPen(None)
    for kind, p in outlines:
        p = [(round(x), round(y)) for x, y in p]
        if kind == "poly":
            pen.moveTo(p[0])
            for q in p[1:]:
                pen.lineTo(q)
        else:
            pen.qCurveTo(*p, None)
        pen.closePath()
    return pen.glyph()


def main():
    names = {c: f"uni{ord(c):04X}" for c in SIGNS}
    order = [".notdef", "space", *names.values()]
    glyphs = {".notdef": draw(frame()), "space": draw([]), **{names[c]: draw(o) for c, o in SIGNS.items()}}
    # The times a build would put in make each file another one.
    fb = FontBuilder(1000, isTTF=True)
    fb.font.recalcTimestamp = False
    fb.setupGlyphOrder(order)
    fb.setupCharacterMap({32: "space", **{ord(c): n for c, n in names.items()}})
    fb.setupGlyf(glyphs)
    fb.setupHorizontalMetrics({n: (300 if n == "space" else 800, getattr(glyphs[n], "xMin", 0) or 0) for n in order})
    fb.setupHorizontalHeader(ascent=950, descent=-250)
    fb.setupNameTable({"familyName": "Symbols", "styleName": "Regular", "uniqueFontIdentifier": "9space Symbols",
                       "fullName": "Symbols Regular", "psName": "Symbols-Regular", "version": "Version 1.0",
                       "licenseDescription": "MIT", "copyright": "9space"})
    fb.setupOS2(sTypoAscender=950, sTypoDescender=-250, usWinAscent=950, usWinDescent=250)
    fb.setupPost()
    fb.font["head"].created = fb.font["head"].modified = 0
    fb.save(OUT)


main()
