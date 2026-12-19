"""Dump dialog templates and string tables from a PE file (needs pefile).

python -I dialogs.py DLL            markdown listing of every dialog and its controls
"""
import struct
import sys

import pefile

sys.stdout.reconfigure(encoding="utf-8", errors="replace")
CLASS = {0x80: "Button", 0x81: "Edit", 0x82: "Static", 0x83: "ListBox", 0x84: "ScrollBar", 0x85: "ComboBox"}
BS = {0: "PushButton", 1: "DefPushButton", 2: "CheckBox", 3: "AutoCheckBox", 4: "RadioButton",
      5: "3State", 6: "Auto3State", 7: "GroupBox", 9: "AutoRadioButton", 11: "OwnerDraw"}


def sz_or_ord(d, o):
    """Read a resource 'sz_Or_Ord' field: 0x0000, 0xFFFF+ordinal, or a NUL-terminated UTF-16 string."""
    w = struct.unpack_from("<H", d, o)[0]
    if w == 0:
        return "", o + 2
    if w == 0xFFFF:
        return struct.unpack_from("<H", d, o + 2)[0], o + 4
    end = o
    while struct.unpack_from("<H", d, end)[0]:
        end += 2
    return d[o:end].decode("utf-16-le"), end + 2


def align4(o):
    return (o + 3) & ~3


def parse_dialog(d):
    ex = struct.unpack_from("<HH", d, 0) == (1, 0xFFFF)
    if ex:
        _, _, helpid, exstyle, style, n, x, y, cx, cy = struct.unpack_from("<HHIIIHhhhh", d, 0)
        o = 26
    else:
        style, exstyle, n, x, y, cx, cy = struct.unpack_from("<IIHhhhh", d, 0)
        o = 18
    menu, o = sz_or_ord(d, o)
    cls, o = sz_or_ord(d, o)
    title, o = sz_or_ord(d, o)
    font = None
    if style & 0x40:  # DS_SETFONT
        if ex:
            pt, weight, italic, charset = struct.unpack_from("<HHBB", d, o)
            o += 6
        else:
            pt = struct.unpack_from("<H", d, o)[0]
            o += 2
        face, o = sz_or_ord(d, o)
        font = "%s %dpt" % (face, pt)
    ctrls = []
    for _ in range(n):
        o = align4(o)
        if ex:
            hid, cexs, cst, cx_, cy_, cw, ch, cid = struct.unpack_from("<IIIhhhhI", d, o)
            o += 24
        else:
            cst, cexs, cx_, cy_, cw, ch, cid = struct.unpack_from("<IIhhhhH", d, o)
            o += 18
        ccls, o = sz_or_ord(d, o)
        ctext, o = sz_or_ord(d, o)
        extra = struct.unpack_from("<H", d, o)[0]
        o += 2 + extra
        kind = CLASS.get(ccls, ccls) if isinstance(ccls, int) else ccls
        if kind == "Button":
            kind = BS.get(cst & 0xF, "Button")
        if isinstance(ctext, int):
            ctext = "#%d" % ctext
        ctrls.append((cid if cid != 0xFFFF else -1, kind, ctext, (cx_, cy_, cw, ch)))
    return title, (x, y, cx, cy), font, ctrls


pe = pefile.PE(sys.argv[1])
img = pe.get_memory_mapped_image()
strings = {}
for t in pe.DIRECTORY_ENTRY_RESOURCE.entries:
    if t.id == pefile.RESOURCE_TYPE["RT_STRING"]:
        for e in t.directory.entries:
            blk = e.directory.entries[0].data.struct
            d = pe.get_data(blk.OffsetToData, blk.Size)
            o = 0
            for k in range(16):
                ln = struct.unpack_from("<H", d, o)[0]
                o += 2
                if ln:
                    strings[(e.id - 1) * 16 + k] = d[o:o + 2 * ln].decode("utf-16-le")
                o += 2 * ln

print("# Dialogs in %s\n" % sys.argv[1].replace("\\", "/").split("/")[-1])
for t in pe.DIRECTORY_ENTRY_RESOURCE.entries:
    if t.id != pefile.RESOURCE_TYPE["RT_DIALOG"]:
        continue
    for e in t.directory.entries:
        blk = e.directory.entries[0].data.struct
        d = pe.get_data(blk.OffsetToData, blk.Size)
        title, rect, font, ctrls = parse_dialog(d)
        print("## Dialog %s \"%s\" (%d x %d dlu)\n" % (e.id if e.id is not None else e.name, title, rect[2], rect[3]))
        print("| ID | Control | Text | x, y, w, h |\n|---|---|---|---|")
        for cid, kind, text, r in ctrls:
            print("| %s | %s | %s | %d, %d, %d, %d |" % (cid, kind, str(text).replace("|", "\\|"), *r))
        print()
if strings:
    print("## String table\n\n| ID | Text |\n|---|---|")
    for k in sorted(strings):
        print("| %d | %s |" % (k, strings[k].replace("|", "\\|").replace("\n", "\\n")))
