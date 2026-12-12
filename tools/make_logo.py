"""Pixel-block logo for the README: docs/images/logo.svg (our own artwork, no game graphics).

Usage: python tools/make_logo.py
"""
import os

FONT = {
    "A": ["01110", "10001", "10001", "11111", "10001", "10001", "10001"],
    "B": ["11110", "10001", "10001", "11110", "10001", "10001", "11110"],
    "L": ["10000", "10000", "10000", "10000", "10000", "10000", "11111"],
    "S": ["01111", "10000", "10000", "01110", "00001", "00001", "11110"],
    "T": ["11111", "00100", "00100", "00100", "00100", "00100", "00100"],
    "H": ["10001", "10001", "10001", "11111", "10001", "10001", "10001"],
    "I": ["11111", "00100", "00100", "00100", "00100", "00100", "11111"],
    "P": ["11110", "10001", "10001", "11110", "10000", "10000", "10000"],
    "O": ["01110", "10001", "10001", "10001", "10001", "10001", "01110"],
    "R": ["11110", "10001", "10001", "11110", "10100", "10010", "10001"],
    "E": ["11111", "10000", "10000", "11110", "10000", "10000", "11111"],
    "C": ["01110", "10001", "10000", "10000", "10000", "10001", "01110"],
    "M": ["10001", "11011", "10101", "10101", "10001", "10001", "10001"],
    " ": ["00000"] * 7,
}

W, H = 840, 270


def cells(text, x0, y0, size, gap=1):
    """(x, y) of every lit cell, plus a set of (col, row) for neighbour tests"""
    out = []
    grid = set()
    col0 = 0
    for ch in text:
        g = FONT[ch]
        for r, row in enumerate(g):
            for c, bit in enumerate(row):
                if bit == "1":
                    out.append((x0 + (col0 + c) * size, y0 + r * size, col0 + c, r))
                    grid.add((col0 + c, r))
        col0 += len(g[0]) + gap
    return out, grid, col0 - gap


def text_width(text, size, gap=1):
    return (sum(len(FONT[ch][0]) for ch in text) + gap * (len(text) - 1)) * size


def rects(cs, dx, dy, w, h):
    return "".join(f'<rect x="{x + dx}" y="{y + dy}" width="{w}" height="{h}"/>' for x, y, *_ in cs)


def word(svg, text, y0, size, fill, outline, shadow, highlight=True):
    x0 = (W - text_width(text, size)) // 2
    cs, grid, _ = cells(text, x0, y0, size)
    pad = max(2, size // 5)
    svg.append(f'<g fill="{shadow}">{rects(cs, pad * 2 - pad, pad * 2 - pad, size + pad * 2, size + pad * 2)}</g>')
    svg.append(f'<g fill="{outline}">{rects(cs, -pad, -pad, size + pad * 2, size + pad * 2)}</g>')
    svg.append(f'<g fill="{fill}">{rects(cs, 0, 0, size, size)}</g>')
    if highlight:
        top = [c for c in cs if (c[2], c[3] - 1) not in grid]
        svg.append(f'<g fill="#ffffff" fill-opacity="0.55">{rects(top, 0, 0, size, max(2, size // 4))}</g>')


def skyline(svg, ground):
    """a pixel city skyline with a few lit windows (our own shapes)"""
    blocks = [(0, 60, 40), (54, 40, 70), (90, 70, 30), (156, 34, 84), (186, 76, 50), (258, 46, 24),
              (300, 38, 76), (334, 84, 36), (414, 44, 62), (454, 66, 26), (516, 36, 88), (548, 80, 42),
              (624, 46, 68), (666, 64, 30), (726, 40, 60), (762, 78, 96)]
    out, lit = [], []
    for i, (x, w, h) in enumerate(blocks):
        out.append(f'<rect x="{x}" y="{ground - h}" width="{w}" height="{h}"/>')
        for wy in range(ground - h + 8, ground - 8, 12):
            for wx in range(x + 6, x + w - 8, 12):
                if (wx * 7 + wy * 13 + i * 5) % 5 == 0:
                    lit.append(f'<rect x="{wx}" y="{wy}" width="4" height="6"/>')
    svg.append(f'<g fill="#1c1030">{"".join(out)}</g>')
    svg.append(f'<g fill="#f2c14e">{"".join(lit)}</g>')


def moon(svg, cx, cy, r, s):
    out = []
    for y in range(-r, r + 1):
        for x in range(-r, r + 1):
            if x * x + y * y <= r * r:
                out.append(f'<rect x="{cx + x * s}" y="{cy + y * s}" width="{s}" height="{s}"/>')
    svg.append(f'<g fill="#fff4cc">{"".join(out)}</g>')


def main():
    svg = [f'<svg xmlns="http://www.w3.org/2000/svg" width="{W}" height="{H}" viewBox="0 0 {W} {H}" role="img" aria-label="Battle Beast Recomp">',
           "<title>Battle Beast Recomp</title>",
           "<defs>",
           '<linearGradient id="toxic" gradientUnits="userSpaceOnUse" x1="0" y1="40" x2="0" y2="120">'
           '<stop offset="0" stop-color="#efff8a"/><stop offset="0.45" stop-color="#8ae043"/><stop offset="1" stop-color="#2f9a3a"/></linearGradient>',
           '<linearGradient id="ember" gradientUnits="userSpaceOnUse" x1="262" y1="0" x2="578" y2="0">'
           '<stop offset="0" stop-color="#ffc36b"/><stop offset="1" stop-color="#e0612a"/></linearGradient>',
           "</defs>"]
    skyline(svg, 262)
    svg.append('<rect x="0" y="262" width="840" height="4" fill="#7fe040"/>')
    moon(svg, 70, 175, 4, 6)
    word(svg, "BATTLE BEAST", 40, 11, "url(#toxic)", "#0e1a0a", "#0e1a0a")
    word(svg, "RECOMP", 160, 9, "url(#ember)", "#2a0f08", "#2a0f08", highlight=False)
    svg.append("</svg>")
    path = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "docs", "images", "logo.svg")
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(svg) + "\n")
    print("written", path)


if __name__ == "__main__":
    main()
