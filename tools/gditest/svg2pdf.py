"""Convert the simple test-design SVGs in this folder to one-page PDFs.

python -I svg2pdf.py DESIGN.svg [...]   -> DESIGN.pdf next to each

CorelDRAW 12 opens these SVGs at the right size but in the wrong place (off the page), while a PDF page
opens with every shape where it belongs. Only what the test designs use is supported: <rect>, <circle>,
<polygon> and the full-circle ring <path> in stamp.svg, with RGB hex fills and strokes. Units are mm.
Strokes are written as 0.076 mm lines (CorelDRAW's hairline width).
"""
import math
import re
import sys
import xml.etree.ElementTree as ET

PT = 72 / 25.4          # points per mm
HAIRLINE = 0.076        # mm
K = 0.5522847498        # Bezier circle constant


def rgb(c):
    c = c.lstrip("#")
    return tuple(int(c[i:i + 2], 16) / 255 for i in (0, 2, 4))


def circle(cx, cy, r, H):
    """PDF path ops for a circle (y flipped to PDF's bottom-left origin)."""
    x, y = cx * PT, (H - cy) * PT
    r *= PT
    k = K * r
    return (f"{x + r:.3f} {y:.3f} m "
            f"{x + r:.3f} {y + k:.3f} {x + k:.3f} {y + r:.3f} {x:.3f} {y + r:.3f} c "
            f"{x - k:.3f} {y + r:.3f} {x - r:.3f} {y + k:.3f} {x - r:.3f} {y:.3f} c "
            f"{x - r:.3f} {y - k:.3f} {x - k:.3f} {y - r:.3f} {x:.3f} {y - r:.3f} c "
            f"{x + k:.3f} {y - r:.3f} {x + r:.3f} {y - k:.3f} {x + r:.3f} {y:.3f} c h ")


def ring_path(d, H):
    """stamp.svg's ring: 'M x y a r r 0 1 0 dx 0 Z' sub-paths, each a full circle from its top point."""
    ops = ""
    for m in re.finditer(r"M\s*([-\d.]+)\s+([-\d.]+)\s*a\s*([-\d.]+)\s+[-\d.]+\s+0\s+1\s+[01]\s+[-\d.]+\s+0\s*Z", d):
        x, top, r = map(float, m.groups())
        ops += circle(x, top + r, r, H)
    if not ops:
        sys.exit(f"unsupported path: {d}")
    return ops


def convert(src):
    root = ET.parse(src).getroot()
    W = float(root.get("width").rstrip("m"))
    H = float(root.get("height").rstrip("m"))
    body = []
    for el in root.iter():
        tag = el.tag.split("}")[-1]
        if tag == "svg":
            continue
        fill, stroke = el.get("fill", "none"), el.get("stroke", "none")
        if tag == "rect":
            x, y, w, h = (float(el.get(a)) for a in ("x", "y", "width", "height"))
            geo = f"{x * PT:.3f} {(H - y - h) * PT:.3f} {w * PT:.3f} {h * PT:.3f} re "
        elif tag == "circle":
            geo = circle(float(el.get("cx")), float(el.get("cy")), float(el.get("r")), H)
        elif tag == "polygon":
            pts = [tuple(map(float, p.split(","))) for p in el.get("points").split()]
            geo = " ".join(f"{px * PT:.3f} {(H - py) * PT:.3f} {'m' if i == 0 else 'l'}"
                           for i, (px, py) in enumerate(pts)) + " h "
        elif tag == "path":
            geo = ring_path(el.get("d"), H)
        else:
            sys.exit(f"{src}: unsupported element <{tag}>")
        evenodd = el.get("fill-rule") == "evenodd"
        if fill != "none" and stroke == "none":
            body.append("%.4f %.4f %.4f rg %s%s" % (*rgb(fill), geo, "f*" if evenodd else "f"))
        elif stroke != "none" and fill == "none":
            body.append("%.4f %.4f %.4f RG %.4f w %sS" % (*rgb(stroke), HAIRLINE * PT, geo))
        else:
            sys.exit(f"{src}: <{tag}> needs exactly one of fill or stroke")
    content = ("\n".join(body) + "\n").encode("ascii")
    objs = [
        b"<< /Type /Catalog /Pages 2 0 R >>",
        b"<< /Type /Pages /Kids [3 0 R] /Count 1 >>",
        (f"<< /Type /Page /Parent 2 0 R /MediaBox [0 0 {W * PT:.3f} {H * PT:.3f}] "
         f"/Contents 4 0 R /Resources << >> >>").encode("ascii"),
        b"<< /Length %d >>\nstream\n" % len(content) + content + b"endstream",
    ]
    out = bytearray(b"%PDF-1.4\n")
    offs = []
    for i, o in enumerate(objs, 1):
        offs.append(len(out))
        out += b"%d 0 obj\n" % i + o + b"\nendobj\n"
    xref = len(out)
    out += b"xref\n0 %d\n0000000000 65535 f \n" % (len(objs) + 1)
    out += b"".join(b"%010d 00000 n \n" % o for o in offs)
    out += b"trailer\n<< /Size %d /Root 1 0 R >>\nstartxref\n%d\n%%%%EOF\n" % (len(objs) + 1, xref)
    dst = re.sub(r"\.svg$", ".pdf", src)
    open(dst, "wb").write(out)
    print(f"{dst}: {W:g} x {H:g} mm, {len(body)} shapes")


if __name__ == "__main__":
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    for f in sys.argv[1:]:
        convert(f)
