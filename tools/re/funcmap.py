"""Map functions in a GL358 DLL to the MSPLOT source (needs pefile, capstone).

python -I funcmap.py DLL SRCDIR [--md OUT.md]

For every function it collects the strings it references, the functions it calls and the imports
it uses. It then names the function and classifies it:
  - name: the DDI table entry, else a GCC debug string such as "DrvEnableDriver: Start" or
    "OutHeaderExp:", else the MSPLOT C function whose format strings ("PE<=#D#D;") it uses.
  - kind: msplot  (uses MSPLOT-only #d format strings, no GCC strings)
          modified (uses MSPLOT strings and GCC strings)
          gcc     (GCC strings only: CRT %d formats or GCC debug text)
          ?       (no strings; classified by its callers in the report)
"""
import bisect
import os
import re
import struct
import sys
from collections import defaultdict

import capstone
import pefile

DDI = {0: "DrvEnablePDEV", 1: "DrvCompletePDEV", 2: "DrvDisablePDEV", 3: "DrvEnableSurface",
       4: "DrvDisableSurface", 7: "DrvResetPDEV", 8: "DrvDisableDriver", 12: "DrvRealizeBrush",
       13: "DrvDitherColor", 14: "DrvStrokePath", 15: "DrvFillPath", 16: "DrvStrokeAndFillPath",
       17: "DrvPaint", 18: "DrvBitBlt", 19: "DrvCopyBits", 20: "DrvStretchBlt", 23: "DrvTextOut",
       24: "DrvEscape", 32: "DrvSendPage", 33: "DrvStartPage", 34: "DrvEndDoc", 35: "DrvStartDoc",
       37: "DrvGetGlyphMode", 57: "DrvStartBanding", 58: "DrvNextBand"}

# Addresses identified while decoding the protocol (GL358_MER.dll only).
KNOWN = {0x410bf4: "MerOutHeader", 0x410e10: "MerOutRasterSetup", 0x410e84: "MerRasterPass",
         0x410ddd: "MerSelectPen", 0x411338: "MerOutVectorsAndEnd", 0x40afb2: "MerWriteRow",
         0x40aeda: "MerRleRow", 0x40a4c7: "MerRunwayPixels", 0x40ce0f: "MerFrequencies",
         0x40ca03: "ClusterGap", 0x40f3bb: "ExpOutHeader", 0x410292: "ExpRasterPass",
         0x4100dd: "ExpBandOutput", 0x4115d0: "DbgPrint(nop)", 0x407f8f: "FlushOutBuf(WritePrinter)",
         0x4086d3: "OutputFormatStr", 0x407fed: "OutputBytes"}

sys.stdout.reconfigure(encoding="utf-8", errors="replace")
dll, srcdir = sys.argv[1], sys.argv[2]
md_out = sys.argv[sys.argv.index("--md") + 1] if "--md" in sys.argv else None

pe = pefile.PE(dll)
base = pe.OPTIONAL_HEADER.ImageBase
img = pe.get_memory_mapped_image()
text = [s for s in pe.sections if s.Name.startswith(b".text")][0]
tva = base + text.VirtualAddress
code = text.get_data()
md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
md.skipdata = True
insns = list(md.disasm(code, tva))

# imports: IAT address -> name
iat = {}
for imp in pe.DIRECTORY_ENTRY_IMPORT:
    for f in imp.imports:
        iat[f.address] = (f.name or b"#%d" % f.ordinal).decode()

exports = {base + e.address: e.name.decode() for e in pe.DIRECTORY_ENTRY_EXPORT.symbols if e.name}


def cstr(va, maxlen=200):
    off = va - base
    if not (0 <= off < len(img)):
        return None
    end = img.find(b"\0", off, off + maxlen)
    if end <= off:
        return None
    s = img[off:end]
    if len(s) < 3 or any(c < 0x20 and c not in (0x1b, 0x0a, 0x0d, 0x09) or c > 0x7e for c in s):
        return None
    if off > 0 and img[off - 1] != 0:
        return None
    return s.replace(b"\x1b", b"<ESC>").decode("latin1")


def wstr(va, maxlen=200):
    off = va - base
    if not (0 <= off < len(img) - 1) or off % 2:
        return None
    out = []
    while len(out) < maxlen:
        c = struct.unpack_from("<H", img, off + 2 * len(out))[0]
        if c == 0:
            break
        if not (0x20 <= c < 0x7f):
            return None
        out.append(chr(c))
    return "".join(out) if len(out) >= 3 else None


# DDI table: find DrvEnableDriver's "mov [eax+8], table"
ddi = {}
ede = ([a for a, n in exports.items() if n == "DrvEnableDriver"] or [None])[0]
for i in (insns if ede else []):
    if ede <= i.address < ede + 0x80 and i.mnemonic == "mov" and "+ 8]" in i.op_str:
        tbl = int(i.op_str.split(",")[1], 16)
        cnt_ins = [j for j in insns if ede <= j.address < i.address and "+ 4]" in j.op_str]
        cnt = int(cnt_ins[-1].op_str.split(",")[1], 16)
        for k in range(cnt):
            ix, fn = struct.unpack_from("<II", img, tbl - base + 8 * k)
            ddi[fn] = DDI.get(ix, "DDI_%d" % ix)
        break

# function starts: prologues, call targets, DDI entries, exports
starts = set(ddi) | set(exports)
for n, i in enumerate(insns):
    if i.mnemonic == "push" and i.op_str == "ebp" and n + 1 < len(insns) \
            and insns[n + 1].mnemonic == "mov" and insns[n + 1].op_str == "ebp, esp":
        starts.add(i.address)
    if i.mnemonic == "call" and i.op_str.startswith("0x"):
        t = int(i.op_str, 16)
        if tva <= t < tva + len(code):
            starts.add(t)
starts = sorted(starts)


def func_of(a):
    k = bisect.bisect_right(starts, a) - 1
    return starts[k] if k >= 0 else 0


# import thunks: a function that is just "jmp dword ptr [IAT]"
thunk = {}
by_addr = {i.address: i for i in insns}
for f in starts:
    i = by_addr.get(f)
    if i is not None and i.mnemonic == "jmp":
        m = re.match(r"dword ptr \[(0x[0-9a-f]+)\]", i.op_str)
        if m and int(m.group(1), 16) in iat:
            thunk[f] = iat[int(m.group(1), 16)]

startset = set(starts)
addr_taken = defaultdict(list)   # function -> [(site function, instruction text)]
strs = defaultdict(list)
calls = defaultdict(set)
imps = defaultdict(set)
callers = defaultdict(set)
for i in insns:
    f = func_of(i.address)
    if i.mnemonic == "call":
        m = re.match(r"dword ptr \[(0x[0-9a-f]+)\]", i.op_str)
        if m and int(m.group(1), 16) in iat:
            imps[f].add(iat[int(m.group(1), 16)])
        elif i.op_str.startswith("0x"):
            t = int(i.op_str, 16)
            calls[f].add(t)
            callers[t].add(f)
    if i.mnemonic in ("mov", "push", "lea"):
        for m in re.finditer(r"0x([0-9a-f]{6,8})", i.op_str):
            v = int(m.group(1), 16)
            if v in startset and v != f:
                addr_taken[v].append((f, "%s %s" % (i.mnemonic, i.op_str)))
    for m in re.finditer(r"0x([0-9a-f]{6,8})", i.op_str):
        v = int(m.group(1), 16)
        s = cstr(v) or wstr(v)
        if s and s not in strs[f]:
            strs[f].append(s)

# MSPLOT source: format strings and debug names -> C function
src_fn_of = {}
func_hdr = re.compile(r"^(?:\w[\w\s\*]*?\s)?\**(\w+)\s*\(", re.M)
for dp, _, fs in os.walk(srcdir):
    for fn in fs:
        if not fn.endswith((".c", ".h")):
            continue
        txt = open(os.path.join(dp, fn), encoding="latin1").read()
        txt = re.sub(r"/\*.*?\*/", lambda m: re.sub(r"[^\n]", " ", m.group(0)), txt, flags=re.S)
        txt = re.sub(r"//[^\n]*", lambda m: " " * len(m.group(0)), txt)
        # crude: record function name for each top-level definition, then each string literal
        defs = []
        for m in re.finditer(r"^(\w+)\s*\(", txt, re.M):
            rest = txt[m.end():m.end() + 2000]
            b, sc = rest.find("{"), rest.find(";")
            if b >= 0 and (sc < 0 or b < sc) and m.group(1) not in ("if", "while", "for", "switch", "return"):
                defs.append((m.start(), m.group(1)))
        for m in re.finditer(r'"((?:[^"\\\n]|\\.)*)"', txt):
            lit = m.group(1)
            if len(lit) < 3:
                continue
            k = bisect.bisect_right([d[0] for d in defs], m.start()) - 1
            owner = defs[k][1] if k >= 0 else "?"
            src_fn_of.setdefault(lit, set()).add("%s:%s" % (fn, owner))

def msplot_hits(slist):
    hits = set()
    for s in slist:
        key = s.replace("<ESC>", "\\033")
        for cand in (key, key.replace("\\033", "\\x1b")):
            if cand in src_fn_of:
                hits |= src_fn_of[cand]
    return hits

gcc_debug = re.compile(r"^([A-Za-z_]\w{3,})\s*:")


def classify(f):
    sl = strs[f]
    ms = msplot_hits(sl)
    gcc = [s for s in sl if ("%d" in s or "%s" in s or "%x" in s or gcc_debug.match(s)) and not msplot_hits([s])]
    name = ddi.get(f) or exports.get(f) or (("[%s]" % thunk[f]) if f in thunk else None) or (KNOWN.get(f) if "MER" in os.path.basename(dll).upper() else None)
    if not name:
        for s in sl:
            m = gcc_debug.match(s)
            if m:
                name = m.group(1)
                break
    if not name and ms:
        name = "~" + sorted(ms)[0].split(":")[1]
    kind = "modified" if ms and gcc else "msplot" if ms else "gcc" if gcc else "?"
    return name or "sub_%x" % f, kind, ms


rows = []
for f in starts:
    name, kind, ms = classify(f)
    if f in thunk:
        kind = "import"
    rows.append((f, name, kind, ms))

by_kind = defaultdict(int)
for r in rows:
    by_kind[r[2]] += 1

lines = ["# Function map: %s" % os.path.basename(dll), "",
         "Generated by `tools/re/funcmap.py`. %d functions: %s." % (
             len(rows), ", ".join("%s %d" % kv for kv in sorted(by_kind.items()))),
         "", "Kinds: **msplot** = only MSPLOT format strings; **modified** = MSPLOT and GCC strings; "
         "**gcc** = GCC strings only; **?** = no strings (see callers).", "",
         "| Address | Name | Kind | MSPLOT match | Calls | Imports | Strings |",
         "|---|---|---|---|---|---|---|"]
names = {r[0]: r[1] for r in rows}
for f, name, kind, ms in rows:
    if kind == "import":
        continue
    sl = strs[f]
    show = "; ".join(s.replace("|", "\\|") for s in sl[:6]) + (" …" if len(sl) > 6 else "")
    cl = ", ".join(sorted(names.get(c, "%x" % c) for c in calls[f]))
    if len(cl) > 120:
        cl = cl[:117] + "…"
    lines.append("| %08x | %s | %s | %s | %s | %s | `%s` |" % (
        f, name, kind, ", ".join(sorted(ms))[:80], cl, ", ".join(sorted(imps[f]))[:80], show[:160]))

def tree(f, depth, seen, pad=""):
    out = []
    for c in sorted(calls[f], key=lambda c: names.get(c, "")):
        if names.get(c, "").startswith("DbgPrint") or c in seen:
            continue
        nm, kd = names.get(c, "%x" % c), kinds.get(c, "?")
        out.append("%s- `%08x` %s (%s)" % (pad, c, nm, kd))
        if depth > 1:
            out += tree(c, depth - 1, seen | {c}, pad + "  ")
    return out

kinds = {r[0]: r[2] for r in rows}
lines += ["", "## Function pointers (address taken)", "",
          "Functions whose address is stored or pushed, e.g. into `PlotInfo` callback slots.", ""]
for f in sorted(addr_taken):
    if f in ddi or f in thunk:
        continue
    for site, ins in addr_taken[f][:3]:
        lines.append("- `%08x` %s <- in %s: `%s`" % (f, names.get(f), names.get(site, "%x" % site), ins))
lines += ["", "## Call trees of the laser path", ""]
for root in ("MerOutHeader", "MerRasterPass", "MerOutVectorsAndEnd", "DrvStartBanding", "DrvNextBand", "DrvStrokePath", "DrvEndDoc", "DrvSendPage", "DrvEnableSurface"):
    for f, nm in names.items():
        if nm == root:
            lines += ["### %s `%08x`" % (nm, f), ""] + tree(f, 3, {f}) + [""]

out = "\n".join(lines) + "\n"
if md_out:
    open(md_out, "w", encoding="utf-8").write(out)
    print("wrote", md_out, dict(by_kind))
else:
    print(out)
