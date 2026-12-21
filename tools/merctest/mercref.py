"""Reference encoder for the GCC Mercury stream, checked against the golden captures.

python -I mercref.py CAPTURE.prn [...]    extract a job spec from each capture, re-encode it,
                                          and compare byte for byte (prints the first difference)
python -I mercref.py --spec CAPTURE.prn   print the extracted spec (the format merctest.exe reads)

The spec holds only what a driver knows before writing: settings, the start point, rows as
(y, left edge, direction, object bytes without runway), and vectors as absolute points.
Everything else (runway padding, RLE, row reversal, head moves, frequencies, the end move)
is computed by encode(), so a byte-exact match validates those rules.
"""
import re
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "gccview"))
import gccview as g  # noqa: E402

ESC = b"\x1b"
BITREV = bytes(int(f"{i:08b}"[::-1], 2) for i in range(256))


class Spec:
    def __init__(self):
        self.name = ""
        self.pens = []            # 16 x (speed in 0.1 %, power %)
        self.ppi = "Auto"         # int or "Auto"
        self.dpi = 500
        self.home = False         # True: start with PA (Home), end with the park move
        self.start = (0, 0)
        self.park = None          # Home only: absolute park point (POS_HOME_END = RightTop).
                                  # Park at (12991, 1) at 500 DPI: bed right edge 635 mm + the 25 mm Home X offset, minus 1 dot
        self.depth = 1            # 1 = ESC%A, 8 = ESC%D
        self.raster_pen = 1
        self.rows = []            # (y, left, dir, objbytes, pen) with objbytes left-to-right
        self.vectors = []         # (pen, [(x, y), ...]) absolute dots
        self.vector_pen0 = None   # pen selected before ESC%E in vector-only jobs
        self.nopark = False       # Home "Without Home": no park move at the end
        self.scale_y = None       # rotary: SC Y value (diameter_um * dpi // 88973); Home jobs then skip the park move


def rle_row(data):
    """u16 big-endian unpacked length, (count, byte) runs of at most 128, then 00 00."""
    out = bytearray(len(data).to_bytes(2, "big"))
    i = 0
    while i < len(data):
        j = i
        while j < len(data) and data[j] == data[i] and j - i < 128:
            j += 1
        out += bytes([j - i, data[i]])
        i = j
    return bytes(out + b"\0\0")


def encode(s):
    o = bytearray()
    w = o.extend
    w(ESC + b"%N" + s.name.encode("latin1") + ESC + b"IN;")
    for sp, pw in s.pens:
        w(b"VS%d;FS%d;" % (sp, pw))
    w(b"RS65535;PI%s;" % str(s.ppi).encode())
    w(b"IP0,0,2032,2032;SC0,%d,0,%d;" % (s.dpi, s.scale_y or s.dpi))
    move = b"PA" if s.home else b"PR"
    sx, sy = s.start
    # The head starts at the job origin (0,0). The driver always counts the PR1,0 nudge after the
    # start move, even in vector-only jobs where it never sends it.
    if s.rows:
        w(move + b"%d,%d;SP%d;PR1,0;" % (sx, sy, s.raster_pen))
    hx, hy = sx + 1, sy
    R, V, F = g.expected_freqs(s.ppi, s.pens[0][0])
    w(ESC + b"*t%dR;" % s.dpi + ESC + b"*U%dR;" % R + ESC + b"*U%dV;" % V + ESC + b"*M%dF;" % F + ESC + b"*b1M;")
    if s.rows:
        pad = g.expected_pad_bytes(s.pens[0][0], s.dpi, s.depth)
        w(ESC + (b"%A;" if s.depth == 1 else b"%D;"))
        prev_y = None
        cur = s.raster_pen
        for k, (y, left, d, obj, pen) in enumerate(s.rows):
            if pen != cur:                  # Manual Color Fill: next pen's pass
                w(b"SP%d;" % pen)
                cur = pen
            data = bytes(pad) + obj + bytes(pad)
            px = len(data) * 8 // s.depth
            if k:
                tx = left if d > 0 else left + px
                w(b"PR%d,%d;" % (tx - hx, y - prev_y))
                hx, hy = tx, y
            if d < 0:
                data = data[::-1].translate(BITREV) if s.depth == 1 else data[::-1]
            p = rle_row(data)
            w(ESC + b"*b%dW" % len(p) + p)
            w(b"PR%d,0;" % (px * d))
            hx += px * d
            prev_y = y
        w(ESC + b"%E;")
    else:
        pen0 = s.vector_pen0 or (s.vectors[0][0] if s.vectors else 1)
        w(b"PU;" + move + b"%d,%d;SP%d;" % (sx, sy, pen0) + ESC + b"%E;")
    cur_pen = None
    for pen, pts in s.vectors:
        pr = False
        if pen != cur_pen:
            pr = cur_pen is None
            w(b"SP%d;" % pen + (b"PR;" if pr else b""))
            cur_pen = pen
        x0, y0 = pts[0]
        if (x0, y0) != (hx, hy):            # PR; before every pen-up move (once after the first SP)
            w((b"" if pr else b"PR;") + b"PU%d,%d;" % (x0 - hx, y0 - hy))
        hx, hy = x0, y0
        for x, y in pts[1:]:
            w(b"PD%d,%d;" % (x - hx, y - hy))
            hx, hy = x, y
    if s.vectors:
        w(b"PU;")
    if s.home and (s.scale_y or s.nopark):
        pass                          # rotary, Without Home: no park move
    elif s.home:
        w(b"PR%d,%d;" % (s.park[0] - hx, s.park[1] - hy))
    else:
        w(b"PR%d,%d;" % (-hx, -hy))   # back to the job origin
    w(b"PG;")
    return bytes(o)


def extract(data):
    """Build a Spec from a capture, keeping only what a driver would know."""
    job = g.interpret(data)
    s = Spec()
    s.name = job.name
    s.pens = job.pens
    s.ppi = job.ppi
    s.dpi = job.dpi
    s.home = job.absolute
    # start point: the first PA/PR after SC (before SP or ESC%E)
    toks = list(g.parse(data))
    seen_sc = False
    for kind, val in toks:
        if kind == "hpgl":
            cmd, a = val
            if cmd == "SC":
                seen_sc = True
                if len(a) >= 4 and int(a[3]) != int(a[1]):
                    s.scale_y = int(a[3])
            elif seen_sc and cmd in ("PA", "PR") and a:
                s.start = (int(a[0]), int(a[1]))
                break
    for kind, val in toks:
        if kind == "hpgl" and val[0] == "SP" and val[1]:
            s.raster_pen = int(val[1][0])
            s.vector_pen0 = int(val[1][0])
            break
    if job.rows:
        s.depth = job.rows[0][4]
        pad = g.expected_pad_bytes(s.pens[0][0], s.dpi, s.depth)
        # raster pen of each row: SP between ESC%A/%D and ESC%E switches it (Manual Color Fill)
        rpens, pen, inr = [], s.raster_pen, False
        for kind, val in toks:
            if kind == "hpgl" and val[0] == "SP" and val[1] and inr:
                pen = int(val[1][0])
            elif kind == "row":
                inr = True
                rpens.append(pen)
            elif kind == "esc" and val.startswith(b"%E"):
                inr = False
        for (x, y, d, row, depth), rp in zip(job.rows, rpens + [s.raster_pen] * len(job.rows)):
            ltr = row if d > 0 else (row[::-1].translate(BITREV) if depth == 1 else row[::-1])
            px = len(row) * 8 // depth
            left = x if d > 0 else x - px
            s.rows.append((y, left, d, ltr[pad:len(ltr) - pad], rp))
    # gccview tracks the head as sent; the driver's frame is one dot right in vector-only jobs
    dx = 0 if job.rows else 1
    s.vectors = [(pen, [(x + dx, y) for x, y in pts]) for pen, pts in job.vectors]
    if s.home and not s.scale_y and not re.search(rb"PR-?\d+,-?\d+;PG;\s*$", data):
        s.nopark = True
    if s.home and not s.scale_y and not s.nopark:
        # park point = head position before the last PR + that PR
        s.park = (0, 0)
        tmp = Spec()
        tmp.__dict__.update(s.__dict__)
        tmp.home = False
        enc = encode(tmp)                       # ends with PR<-hx>,<-hy>;PG;
        tail = enc[enc.rfind(b"PR"):-3].decode()[2:-1].split(",")
        hx, hy = -int(tail[0]), -int(tail[1])
        last = None
        for kind, val in toks:
            if kind == "hpgl" and val[0] == "PR" and val[1]:
                last = (int(val[1][0]), int(val[1][1]))
        s.park = (hx + last[0], hy + last[1])
    return s


def dump_spec(s, out):
    p = out.write
    p("name %s\n" % s.name)
    for sp, pw in s.pens:
        p("pen %d %d\n" % (sp, pw))
    p("ppi %s\ndpi %d\n" % (s.ppi, s.dpi))
    p("start %s %d %d\n" % ("home" if s.home else "rel", *s.start))
    if s.scale_y:
        p("scaley %d\n" % s.scale_y)
    if s.nopark:
        p("nopark\n")
    if s.home and s.park:
        p("park %d %d\n" % s.park)
    p("depth %d\nrasterpen %d\n" % (s.depth, s.raster_pen))
    if not s.rows and s.vector_pen0:
        p("vectorpen0 %d\n" % s.vector_pen0)
    cur = s.raster_pen
    for y, left, d, obj, pen in s.rows:
        if pen != cur:
            p("rpen %d\n" % pen)
            cur = pen
        p("row %d %d %d %s\n" % (y, left, d, obj.hex()))
    for pen, pts in s.vectors:
        p("vec %d %d %s\n" % (pen, len(pts), " ".join("%d %d" % xy for xy in pts)))
    p("end\n")


def main():
    if sys.argv[1] == "--spec":
        dump_spec(extract(open(sys.argv[2], "rb").read()), sys.stdout)
        return
    bad = 0
    for f in sys.argv[1:]:
        data = open(f, "rb").read()
        out = encode(extract(data))
        name = os.path.basename(f)
        if out == data:
            print("MATCH  %-40s %7d bytes" % (name, len(data)))
            continue
        bad += 1
        i = next((k for k in range(min(len(out), len(data))) if out[k] != data[k]), min(len(out), len(data)))
        print("DIFF   %-40s at byte %d (ours %d, capture %d bytes)" % (name, i, len(out), len(data)))
        print("   capture: %r" % data[max(0, i - 40):i + 40])
        print("   ours:    %r" % out[max(0, i - 40):i + 40])
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
