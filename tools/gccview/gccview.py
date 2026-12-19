"""Decode, lint and preview GCC Mercury LaserPro print streams (.prn).

Usage: python -I gccview.py FILE.prn [--png OUT.png] [--dump]

Stream layout as observed in captures from the original GL358 v3.58 driver
(Mercury machine group, MACH_TYPE=0):

    ESC%N<jobname>            job name
    ESC IN;                   HP-GL/2 init
    VS<speed>;FS<power>; x16  pens 1..16: speed in 0.1 % (770 = 77 %), power in %
    RS<mask>; PI<ppi|Auto>;   per-pen flag bitmask; PPI (30..1500, else "Auto")
    IP0,0,2032,2032; SC0,<dpi>,0,<dpi>;   user unit = 1 dot at job DPI
    PA<x>,<y> | PR<dx>,<dy>;  start: absolute (Home) or relative (Relative/Center)
    SP<pen>; PR1,0;
    ESC*t<dpi>R ESC*U<f>R ESC*U<f>V ESC*M<f>F ESC*b<mode>M
    ESC%A; | ESC%D;           enter raster: 1-bit (B/W) | 8-bit gray (3D mode)
      ESC*b<n>W <row>  PR<dx>,0; [PR<dx>,<dy>;]   one per row, bidirectional
    ESC%E;                    leave raster
    SP<pen>;PR;PU..;PD..;     vectors, relative, in dots
    PU;PR<x>,<y>;PG;          park + end of page

Row payload (compression mode 1): u16 big-endian unpacked byte count, then
(count, byte) run pairs, terminated by a 00 00 pair. In ESC%A rows each bit is
a dot (MSB first, 1 = fire); in ESC%D rows each byte is a dot (0..255 level).
Rows printed right-to-left (followed by a negative PR) are stored in travel
order: bit-reversed for 1-bit rows, byte-reversed for 8-bit rows.

Frequencies (*U..R, *U..V, *M..F) are derived from PPI and pen 1 speed when PPI
is a number, else taken from the ini (see expected_freqs).
"""
import argparse
import re
import sys

# Machine limits from GL358_MER.ini [MACHINE] / [FIELD]
BED_W_MM, BED_H_MM = 635.0, 458.0
VS_MAX = 1000      # VS is speed in 0.1 % units
POWER_MAX = 100    # FS is power in %
# [MACHINE] in GL358_MER.ini
SPEED_MAX_MM_S = 1067  # head speed at 100 %
ACC_G = 3              # acceleration, in g
LEN_MIN_MM, LEN_MAX_MM = 3, 24
INI_FREQS = (200, 200, 4300)  # MAX_FREQ_RAST, MAX_FREQ_VECT, MIN_FREQ (PPI Auto)


def expected_pad_bytes(speed, dpi, bpp):
    """Blank runway at each end of a raster row, as computed by GL358_MER.dll @ 0x40a4c7."""
    v = SPEED_MAX_MM_S * speed // 1000
    mm = (v * v * 10 // (ACC_G * 19600) + 5) // 10 + 2
    mm = min(max(mm, LEN_MIN_MM), LEN_MAX_MM)
    px = (mm * dpi * 1000 // 2540 + 5) // 10
    return (px * bpp + 7) >> 3


def leading_zero_bytes(data):
    n = 0
    while n < len(data) and data[n] == 0:
        n += 1
    return n


def expected_freqs(ppi, speed):
    """(*U..R, *U..V, *M..F) as computed by GL358_MER.dll @ 0x40ce0f."""
    if not isinstance(ppi, int) or not 30 <= ppi <= 1500:
        return INI_FREQS
    if speed < 40:
        return 600, 600, 600  # R takes the same 600 path in the driver
    f = 3000000 // speed // 42 * 1000 // ppi
    if f > 6000:
        m = f
    elif f <= 300:
        m = 3000000 // ((3000000 // f * 1000 - 10000000) // 30000 + 500)
    else:
        m = 6000
    r = 3000000 // speed // 42 * 1000 // 500 if ppi < 500 else f
    return r, f, m

ESC = 0x1B
RE_ESC = re.compile(rb"\x1b(%N|IN;|%A;|%E;|\*b(\d+)W|[%*&!][a-zA-Z]?-?\d*[A-Za-z];?)")
RE_HPGL = re.compile(rb"([A-Z]{2})([^;\x1b]*);")


def unpack_row(payload):
    n = payload[0] << 8 | payload[1]
    out = bytearray()
    i = 2
    while i + 1 < len(payload):
        count, value = payload[i], payload[i + 1]
        i += 2
        if count == 0:
            break
        out += bytes([value]) * count
    if len(out) != n:
        raise ValueError(f"row unpacked to {len(out)} bytes, header says {n}")
    return bytes(out)


def parse(data):
    """Yield (kind, value) tokens: ('esc', bytes), ('hpgl', (cmd, args)), ('row', bytes), ('name', str)."""
    i, n = 0, len(data)
    while i < n:
        if data[i] == ESC:
            if data.startswith(b"\x1b%N", i):
                end = data.find(b"\x1b", i + 3)
                yield "name", data[i + 3:end].decode("latin1")
                i = end
                continue
            m = re.compile(rb"\x1b\*b(\d+)W").match(data, i)
            if m:
                ln = int(m.group(1))
                yield "row", data[m.end():m.end() + ln]
                i = m.end() + ln
                continue
            m = RE_ESC.match(data, i)
            if not m:
                raise ValueError(f"unknown escape at {i}: {data[i:i+12]!r}")
            yield "esc", m.group(0)[1:]
            i = m.end()
            continue
        m = RE_HPGL.match(data, i)
        if not m:
            raise ValueError(f"unparsed bytes at {i}: {data[i:i+20]!r}")
        args = [a for a in m.group(2).decode("latin1").split(",") if a != ""]
        yield "hpgl", (m.group(1).decode(), args)
        i = m.end()


class Job:
    def __init__(self):
        self.name = None
        self.pens = []          # [(speed, power)] in pen order 1..16
        self.dpi = None
        self.ppi = None
        self.esc = []           # raw ESC commands, for --dump
        self.freqs = None       # (*U..R, *U..V, *M..F)
        self.rows = []          # (x, y, direction, data, depth)
        self.absolute = False   # start given with PA (Home) rather than PR
        self.vectors = []       # (pen, [(x, y), ...])
        self.pen_used = set()
        self.warnings = []


def interpret(data):
    job = Job()
    x = y = 0
    pen = 1
    pen_down_path = None
    pending_row = None
    in_raster = False
    depth = 1
    speed = None
    freqs = {}
    for kind, val in parse(data):
        if kind == "name":
            job.name = val
        elif kind == "esc":
            job.esc.append(val)
            s = val.decode("latin1")
            if s in ("%A;", "%D;"):
                in_raster, depth = True, 1 if s == "%A;" else 8
            elif s == "%E;":
                in_raster = False
            elif m := re.fullmatch(r"\*t(\d+)R;?", s):
                job.dpi = int(m.group(1))
            elif m := re.fullmatch(r"\*([UM])(\d+)([RVF]);?", s):
                freqs[m.group(3)] = int(m.group(2))
                if len(freqs) == 3:
                    job.freqs = (freqs["R"], freqs["V"], freqs["F"])
        elif kind == "row":
            pending_row = unpack_row(val)
            job.pen_used.add(pen)
        elif kind == "hpgl":
            cmd, a = val
            nums = [int(v) for v in a] if cmd in ("PA", "PR", "PU", "PD", "SP", "VS", "FS") else []
            if cmd == "VS":
                speed = nums[0]
            elif cmd == "FS":
                job.pens.append((speed, nums[0]))
            elif cmd == "PI":
                job.ppi = (int(a[0]) if a[0].isdigit() else a[0]) if a else None
            elif cmd == "SC" and len(a) == 4:
                job.dpi = job.dpi or int(a[1])
            elif cmd == "SP":
                pen = nums[0] if nums else 0
                pen_down_path = None
            elif cmd == "PA":
                x, y = nums[0], nums[1]
                job.absolute = True
            elif cmd in ("PR", "PU", "PD"):
                # PR with no args switches to relative mode; PU/PD here are relative too
                for k in range(0, len(nums) - 1, 2):
                    dx, dy = nums[k], nums[k + 1]
                    if pending_row is not None and in_raster and dy == 0 and dx != 0:
                        job.rows.append((x, y, 1 if dx > 0 else -1, pending_row, depth))
                        pending_row = None
                    if cmd == "PD":
                        if pen_down_path is None:
                            pen_down_path = [(x, y)]
                            job.vectors.append((pen, pen_down_path))
                            job.pen_used.add(pen)
                        pen_down_path.append((x + dx, y + dy))
                    else:
                        pen_down_path = None
                    x, y = x + dx, y + dy
                if cmd == "PU":
                    pen_down_path = None
    return job


def lint(job):
    w = job.warnings
    if len(job.pens) != 16:
        w.append(f"expected 16 pen VS/FS pairs, found {len(job.pens)}")
    for i, (s, p) in enumerate(job.pens, 1):
        if p is None or not 0 <= p <= POWER_MAX:
            w.append(f"pen {i}: power {p} outside 0..{POWER_MAX}")
        if s is None or not 0 < s <= VS_MAX:
            w.append(f"pen {i}: speed {s} outside 1..{VS_MAX}")
    if job.freqs and job.pens and job.freqs != expected_freqs(job.ppi, job.pens[0][0]):
        w.append(f"frequencies {job.freqs} differ from expected {expected_freqs(job.ppi, job.pens[0][0])}")
    if job.rows and job.dpi and job.pens:
        need = expected_pad_bytes(job.pens[0][0], job.dpi, job.rows[0][4])
        have = min(min(leading_zero_bytes(r[3]), leading_zero_bytes(r[3][::-1])) for r in job.rows)
        if have < need:
            w.append(f"raster rows have {have} blank bytes of runway, need {need} for pen 1 speed")
    if job.dpi and job.absolute:
        xs, ys = bounds(job)
        if xs:
            mm = 25.4 / job.dpi
            if xs[0] < 0 or ys[0] < 0 or xs[1] * mm > BED_W_MM or ys[1] * mm > BED_H_MM:
                w.append(f"geometry leaves the {BED_W_MM:.0f}x{BED_H_MM:.0f} mm bed: "
                         f"x {xs[0]*mm:.1f}..{xs[1]*mm:.1f} mm, y {ys[0]*mm:.1f}..{ys[1]*mm:.1f} mm")
    return w


def bounds(job):
    xs, ys = [], []
    for x, y, d, data, depth in job.rows:
        w = len(data) * 8 // depth
        xs += [x, x + d * w]
        ys.append(y)
    for _, pts in job.vectors:
        for px, py in pts:
            xs.append(px)
            ys.append(py)
    if not xs:
        return None, None
    return (min(xs), max(xs)), (min(ys), max(ys))


def render(job, path):
    from PIL import Image, ImageDraw
    xs, ys = bounds(job)
    pad = 10
    w, h = xs[1] - xs[0] + 2 * pad + 1, ys[1] - ys[0] + 2 * pad + 1
    img = Image.new("RGB", (w, h), "white")
    px = img.load()
    for x, y, d, data, depth in job.rows:
        if depth == 8:
            dots = enumerate(data)
        else:
            dots = ((bi * 8 + k, 255) for bi, byte in enumerate(data) for k in range(8) if byte & (0x80 >> k))
        for off, level in dots:
            if level:
                cx = x + off if d > 0 else x - 1 - off
                g = 255 - level
                px[cx - xs[0] + pad, y - ys[0] + pad] = (g, g, g)
    draw = ImageDraw.Draw(img)
    colors = {1: (0, 0, 0), 2: (220, 0, 0), 3: (0, 160, 0), 4: (200, 160, 0), 5: (0, 0, 220)}
    for pen, pts in job.vectors:
        draw.line([(a - xs[0] + pad, b - ys[0] + pad) for a, b in pts], fill=colors.get(pen, (255, 0, 255)), width=2)
    img.save(path)


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("file")
    ap.add_argument("--png")
    ap.add_argument("--dump", action="store_true", help="list escape commands")
    args = ap.parse_args()
    job = interpret(open(args.file, "rb").read())
    lint(job)
    dpi = job.dpi or 0
    xs, ys = bounds(job)
    print(f"job       {job.name!r}")
    print(f"dpi       {dpi}   ppi {job.ppi}")
    print("pens      " + " ".join(f"{i}:{s/10:g}%/{p}%" for i, (s, p) in enumerate(job.pens, 1)) + "   (speed/power)")
    print(f"start     {'absolute (PA)' if job.absolute else 'relative to head (PR)'}")
    print(f"freqs     {job.freqs}   expected {expected_freqs(job.ppi, job.pens[0][0]) if job.pens else None}")
    print(f"used      pens {sorted(job.pen_used)}")
    print(f"raster    {len(job.rows)} rows, {'8-bit 3D' if job.rows and job.rows[0][4] == 8 else '1-bit'}")
    if job.rows and job.dpi and job.pens:
        have = min(min(leading_zero_bytes(r[3]), leading_zero_bytes(r[3][::-1])) for r in job.rows)
        print(f"runway    {have} bytes min, expected {expected_pad_bytes(job.pens[0][0], job.dpi, job.rows[0][4])}")
    print(f"vectors   {len(job.vectors)} paths, {sum(len(p) - 1 for _, p in job.vectors)} segments")
    if xs and dpi:
        mm = 25.4 / dpi
        print(f"extent    {(xs[1]-xs[0])*mm:.2f} x {(ys[1]-ys[0])*mm:.2f} mm "
              f"at ({xs[0]*mm:.2f}, {ys[0]*mm:.2f}) mm")
    if args.dump:
        print("escapes   " + " ".join(e.decode("latin1") for e in dict.fromkeys(job.esc)))
    for w in job.warnings:
        print("WARNING   " + w)
    if args.png:
        render(job, args.png)
        print(f"preview   {args.png}")
    return 1 if job.warnings else 0


if __name__ == "__main__":
    sys.exit(main())
