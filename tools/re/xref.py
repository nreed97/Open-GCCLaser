"""Disassembly helpers for the 32-bit GL358 driver DLLs (needs pefile, capstone).

python -I xref.py DLL strrefs           functions that reference command strings
python -I xref.py DLL dis ADDR COUNT    disassemble COUNT instructions at hex ADDR
"""
import bisect
import re
import sys

import capstone
import pefile

sys.stdout.reconfigure(encoding="utf-8", errors="replace")
pe = pefile.PE(sys.argv[1])
base = pe.OPTIONAL_HEADER.ImageBase
text = [s for s in pe.sections if s.Name.startswith(b".text")][0]
code = text.get_data()
tva = base + text.VirtualAddress
img = pe.get_memory_mapped_image()
md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
md.skipdata = True  # .text starts with merged rdata strings
insns = list(md.disasm(code, tva))
idx = {i.address: n for n, i in enumerate(insns)}
starts = [i.address for n, i in enumerate(insns)
          if i.mnemonic == "push" and i.op_str == "ebp" and n + 1 < len(insns)
          and insns[n + 1].mnemonic == "mov" and insns[n + 1].op_str == "ebp, esp"]


def cstr(va):
    off = va - base
    return img[off:img.find(b"\0", off)].replace(b"\x1b", b"<ESC>").decode("latin1")


def is_str_start(va):
    return tva <= va < tva + len(code) and img[va - base - 1] == 0


def func_of(a):
    k = bisect.bisect_right(starts, a) - 1
    return starts[k] if k >= 0 else 0


if sys.argv[2] == "strrefs":
    out = {}
    for i in insns:
        for m in re.finditer(r"0x([0-9a-f]{6,8})", i.op_str):
            v = int(m.group(1), 16)
            if is_str_start(v):
                s = cstr(v)
                if "<ESC>" in s or re.match(r"^[A-Z]{2}[%;#]", s):
                    out.setdefault(func_of(i.address), []).append(s)
    for f in sorted(out):
        print("FUNC %08x:" % f, " | ".join(out[f]))
elif sys.argv[2] == "dis":
    k = idx[int(sys.argv[3], 16)]
    for i in insns[k:k + int(sys.argv[4])]:
        note = ""
        for m in re.finditer(r"0x([0-9a-f]{6,8})", i.op_str):
            v = int(m.group(1), 16)
            if is_str_start(v):
                s = cstr(v)
                if s and all(32 <= ord(c) < 127 for c in s):
                    note = '  ; "%s"' % s[:60]
        print("%08x  %-6s %s%s" % (i.address, i.mnemonic, i.op_str, note))
