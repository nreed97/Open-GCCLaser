"""Measure the halftone level of each square in a gditest "grey" print.

python -I greystep.py OUTPUT.prn [OTHER.prn]

For each square it counts the burned dots in 8 x 8 windows inside the square. With an
8 x 8 ordered dither every such window holds exactly `level` dots (0..64) whatever its
alignment, so the median count is the screen level. With two files it prints them side by side.
The squares are found automatically, so the design may be moved or scaled (e.g. from CorelDRAW).
"""
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "merctest"))
import mercref as m  # noqa: E402

TINT = [(200, 100, 50), (50, 100, 200), (100, 200, 50), (150, 150, 50), (50, 150, 150), (150, 50, 150)]


def squares():
    for i in range(9):
        p = 10 * (i + 1); g = 255 - int(2.55 * p + 0.5)
        yield f"grey {p:2d}% ({g},{g},{g})", 10 + 20 * i, 10, (g, g, g)
    for i in range(10):
        p = 10 * i + 5; g = 255 - int(2.55 * p + 0.5)
        yield f"grey {p:2d}% ({g},{g},{g})", 10 + 20 * i, 30, (g, g, g)
    for i, c in enumerate(TINT):
        yield f"tint {c}", 10 + 20 * i, 50, c


def levels(path):
    s = m.extract(open(path, "rb").read())
    if s.depth != 1:
        sys.exit(f"{path}: not a 1-bit raster job")
    pad = m.g.expected_pad_bytes(s.pens[0][0], s.dpi, s.depth) * 8
    home = round(25 * s.dpi / 25.4) if s.home else 0
    ink = {}
    for y, left, d, obj in s.rows:
        bits = "".join(f"{v:08b}" for v in obj)
        ink[y] = {left + pad + i - home for i, b in enumerate(bits) if b == "1"}
    found = find_squares(s, ink)
    names = list(squares())
    if len(found) != len(names):
        print(f"{path}: found {len(found)} squares, expected {len(names)}", file=sys.stderr)
    out = []
    for (name, _x, _y, rgb), (x0, y0, x1, y1) in zip(names, found):
        x1 -= 8; y1 -= 8
        counts = []
        for wy in range(y0, y1, 13):
            for wx in range(x0, x1, 11):
                counts.append(sum(1 for yy in range(wy, wy + 8) for xx in range(wx, wx + 8)
                                  if xx in ink.get(yy, ())))
        counts.sort()
        out.append((name, rgb, counts[len(counts) // 2], counts[0], counts[-1]))
    return out


def find_squares(s, ink):
    """Locate the squares wherever they are (any position or scale): 1 mm occupancy cells,
    connected components, then rows top to bottom and squares left to right."""
    cell = max(1, round(s.dpi / 25.4))
    occ = set()
    for y, xs in ink.items():
        for x in xs:
            occ.add((x // cell, y // cell))
    seen, boxes = set(), []
    for c in occ:
        if c in seen:
            continue
        stack, comp = [c], []
        seen.add(c)
        while stack:
            cx, cy = stack.pop()
            comp.append((cx, cy))
            for n in ((cx + 1, cy), (cx - 1, cy), (cx, cy + 1), (cx, cy - 1)):
                if n in occ and n not in seen:
                    seen.add(n)
                    stack.append(n)
        if len(comp) >= 25:
            xs = [q[0] for q in comp]; ys = [q[1] for q in comp]
            boxes.append(((min(xs) + 2) * cell, (min(ys) + 2) * cell,
                          (max(xs) - 1) * cell, (max(ys) - 1) * cell))
    boxes.sort(key=lambda b: b[1])
    rows, cur = [], []
    for b in boxes:
        if cur and b[1] - cur[0][1] > (cur[0][3] - cur[0][1]) // 2:
            rows.append(sorted(cur)); cur = []
        cur.append(b)
    if cur:
        rows.append(sorted(cur))
    return [b for r in rows for b in r]


def predicted(rgb):
    r, g, b = rgb
    return min(64, (255 - (r * 30 + g * 59 + b * 11) // 100) * 1000 // 3984)


def main():
    runs = [levels(p) for p in sys.argv[1:3]]
    if not runs:
        sys.exit(__doc__)
    hdr = "  ".join(f"{os.path.basename(p)[:16]:>16}" for p in sys.argv[1:3])
    print(f"{'square':32} {'ours-formula':>12}  {hdr}   (median level, min..max over windows)")
    for k, (name, rgb, *_r) in enumerate(runs[0]):
        cols = "  ".join((f"{r[k][2]:>6} ({r[k][3]}..{r[k][4]})" if k < len(r) else "-").rjust(16)
                         for r in runs)
        print(f"{name:32} {predicted(rgb):>12}  {cols}")


if __name__ == "__main__":
    main()
