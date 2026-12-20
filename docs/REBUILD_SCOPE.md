# Mercury LaserPro I — 64-bit driver rebuild: reverse-engineering findings & scope

Started 2026-10-29 as a static analysis of the v3.58 driver files; kept up to date since with real captures from the original driver (`tests/golden/`, `tests/rotary/`) and Windows 7 side-by-side prints.

How to read it:
- **§1** describes GL358.
- **§2** is the current reference for the wire protocol and GL358's rendering rules, with the addresses they came from. Code changes that follow a new rule go here too.
- **§3–§4** are the original options and plan, kept for history. Option B (a native driver) was chosen; its plan and status are in [OPTION_B_NATIVE_DRIVER_PLAN.md](OPTION_B_NATIVE_DRIVER_PLAN.md) and [PROGRESS.md](PROGRESS.md).
- **§5** lists risks.

---

## 1. What the original driver is

| File | What it is |
|---|---|
| `GL358_MER.dll` | **Rendering DLL.** 32-bit (i386) *user-mode* GDI printer driver (exports `DrvEnableDriver`, `DrvQueryDriverInfo`, `DrvDisableDriver`; imports `Eng*`/`PATHOBJ_*`/`CLIPOBJ_*` from GDI32 and `WritePrinter` from winspool). Built 2007-01-25. |
| `GL358_MERUI.dll` | **UI DLL.** Property sheets: pen table, DPI, modes, position, etc. (`DrvDocumentPropertySheets`, `DrvDeviceCapabilities`, `DrvConvertDevMode`…). Reads/writes `.MER` parameter files. |
| `GL358.PCD` | Plotter characterization data. Magic `Plot`, model name "GCC Mercury (Laser)", init string `;BP;IN;SP0;`, paper sizes. This is the binary format made by Microsoft's **`plotgpc.exe`**. |
| `GL358_MER.ini` | Machine profile: DPI list, 16-pen defaults, bed size, compression, frequency limits, shoulder table (see §3). |
| `GL358LNG.ini`, `GL358MLNG.ini` | UTF-16 UI string tables (multi-language). |
| `GL358.inf` | Win2000/XP plotter-class INF. **x86 only** (`SourceDisksNames.x86`). |

**Key conclusion:** GCC took Microsoft's **MSPLOT** sample driver (`plotter.dll` + `plotui.dll` + `plotgpc`) from the old DDK and modified it. They added GCC's own PCL-style raster path, dithering and vector sorting, plus an `ESC !` command set for the laser parameters that only the Explorer machines use (§2). The PCD file format, DLL export set and debug strings all match MSPLOT.

It does not run on 64-bit Windows because the spooler only loads print drivers built for the OS architecture. Nothing in it is specific to the parallel port: it hands bytes to `WritePrinter`, and it never reads back from the device. **Any port that accepts a raw byte stream will work**, including LPT1 (onboard or PCIe card) and USB-to-parallel printer adapters (USB00x port).

## 2. The wire protocol

**Confirmed against real captures** (`tests/golden/`, decoded by `tools/gccview/gccview.py`). The driver has two output paths, chosen by `MACH_TYPE` in the machine ini:

- **Mercury group (`MACH_TYPE=0`, our machine):** HP-GL/2 with PCL-style raster rows embedded in it. Described below; both captures use it.
- **Explorer group (`MACH_TYPE=1`):** a PJL/PCL stream with GCC `ESC!` pen tables (`OutHeaderExp` @ `0x40f3bb`). This path **is not used for the Mercury** and is out of scope. An earlier draft of this doc described it as the Mercury format by mistake.

Function addresses refer to `GL358_MER.dll`, image base `0x400000`.

### Job header — `0x410bf4`
```
ESC%N<jobname>                    job name (the CorelDRAW document name)
ESC IN;                           HP-GL/2 init
VS<speed>;FS<power>;  × 16        pens 1..16 in order. Speed in 0.1 % (VS770 = 77 %), power in % (FS80 = 80 %)
RS<mask>;                         16-bit mask, bit i = pen i+1's **Ramp** checkbox (pen+0x20; GL358 labels the control Ramp for the Mercury, Blow in its dialog template). All on = 65535 (default). Checked: Win7 capture with Ramp off on pens 1-2 gives RS65532, the only byte that changes
PI<ppi>;                          PPI 30..1500 → the number; anything else → "Auto"
IP0,0,2032,2032; SC0,<dpi>,0,<dpi>;   user unit = 1 dot at job DPI (rotary mode scales the Y value by diameter)
PA<x>,<y>;  |  PR<dx>,<dy>;       start: Home = absolute PA; Relative / Center = PR from the head's current position
SP<pen>; PR1,0;                   (raster jobs)
```
**Vector-only jobs** (no raster objects, or all raster pens switched off) skip `SP1;PR1,0;`. The raster setup (`*t`, `*U`, `*M`, `*b1M`) is still sent, then `PU;PR<start>;SP<pen>;ESC%E;SP<pen>;PR;` follows, so `%E` is sent with no matching `%A`.

**Mirror** negates every X move: the start, the raster passes and the vectors. In the captures the start goes from `PR-234,-220` to `PR232,-220` (center mode, rounding differs by 2), and the end move from `PR233,220` to `PR-233,220`.

**A pen with Raster unticked** drops every raster object mapped to that pen; nothing is sent for them. A grayscale gradient maps to pen 1.

Captured examples:
- 500 DPI, default pens, Home: `VS500;FS50;`×16 `RS65535;PIAuto;…SC0,500,0,500;PA545,191;`
- 250 DPI, pen 1 at 77 % / 80 %, PPI 700, Relative: `VS770;FS80;VS500;FS50;`… `RS65535;PI700;…SC0,250,0,250;PR12,221;`
- Center mode: `PR-626,-194;`. The whole job ends up centred on the head (the captured extent is −498…498 × −227…226 dots).

Air assist is not part of the stream. It's a manual compressor plug on this machine.

### Raster block — `0x410e10` + row writer `0x40afb2` (mode 1) + RLE `0x40aeda`
```
ESC*t<dpi>R;
ESC*U<R>R; ESC*U<V>V; ESC*M<F>F;              pulse frequencies (see formula below)
ESC*b1M;                                      compression mode 1
ESC%A;  |  ESC%D;                             enter raster: 1-bit (B/W)  |  8-bit gray (3D mode)
  ESC*b<n>W <payload>  PR<±w>,0; [PR<dx>,<dy>;]   one per row
ESC%E;                                        leave raster
```
- **Row payload:** u16 big-endian unpacked byte count, then `(count, byte)` run pairs, terminated by `00 00`. Runs are greedy and capped at 128 bytes (a run of 207 zeros is `80 00 4F 00`).
  - `ESC%A` rows: 1 bit per dot, MSB first, 1 = fire.
  - `ESC%D` rows: 1 byte per dot, a power level. **3D mode:** `level = g × P / 100` (integer), where P is pen 1 power in % and g is the pixel's darkness on a 0–199 scale (black = 199, white = 0; `3DSTAMP_LEVEL = 200` levels). Black at 80 % → 159; at 1 % → 1. Verified on the same gradients at 80 % (-boxes) and 1 % (-9): every pixel with level ≥ 80 at 80 % (g ≥ 100) fires at 1 %, and almost nothing below it does. **g is linear in the CorelDRAW black %:** g ≈ 2 × K%, capped at 199. Confirmed at 100 % power with gradients from white to 100 % / 70 % / 20 % black (-boxes3d): darkest levels 199 / 140 / 40.
  - **Stamp mode** (same `ESC%D` stream, same header): every non-white pixel is burned at full level (199 at 100 %), so gradients become solid. The design is **not** inverted: black burns and white text inside a black circle stays unburned (-stamp1 vs -9, same design). **Shoulder ramp** (Stamp tab: *Pitch* in mm, plus the 16-step *Shoulder Level* curve set by the two "Adjusting bar" sliders, default = `[SHOULDER] LEVEL_1..16` = 0,6,13,…,93,100 %): every edge of a burned area gets a ramp N = floor(P) − 1 pixels wide, measured as **chessboard distance** (8-neighbour steps to the nearest unburned pixel, so top/bottom edges and corners too; every pixel of both captures fits, row-only or Euclidean distance don't), where P = pitch in **whole** dots, pitch_µm × DPI / 25400 truncated (0x40c7f9, stored at `+0x1bdc`). Pixel k (k = 1..N, counted from the outside) gets `full × LEVEL[k × 14 / P + 1] / 100` (integer division; LEVEL[0..15] is the curve), from GL358's per-row shoulder routine 0x40f189 (called through 0x40f2df from the stamp band rasteriser 0x40b276). Until Dec 19 this was a fitted rule (largest entry ≤ (k + 0.6) / P × 100 %), which matched the 250 DPI captures but not 500 DPI. Checked: the four 250 DPI captures and the Win7 3b (0.3 mm) and 3c (1.0 mm) prints at 500 DPI all come back byte for byte. The 250 DPI captures:
    - 0.30 mm (P = 2.95, N = 1): `105` (53 %).
    - 1.00 mm (P = 9.84, N = 8): `25 51 65 91 105 131 145 171` (13 26 33 46 53 66 73 86 %), then 199. Exact match on both.
    - `merc_stamp_shoulder()` (src/gcc/merc.c) flattens nothing itself; `merctest --shoulder` flattens a capture's rows to full power and re-applies it: all four stamp captures come back byte for byte (`run.ps1`).
    - Changing the Adjusting-bar curve presumably changes the 16 table values; not captured. At 1 % power the same rule gives the 1-pixel edge of 1 vs full 2 (stamp appears to round where 3D truncates).
  - Every captured row decodes to exactly its stated length.
- **Bidirectional:** `PR±width,0` after each row is the burn pass. Rows burned right-to-left are stored in travel order: bit-reversed for 1-bit rows, byte-reversed for 8-bit rows.
- **Direction sequence:** the first row runs left to right. Every row that lies inside some object's bounds uses up a direction, even when it has no ink and is skipped; rows outside every object do not. PMAG.prn (blank rows inside a design) keeps y-parity across its gaps; the 5 × 1.5 captures (gaps between separate objects) alternate strictly per emitted row.
- **Acceleration runway** (`0x40a4c7`; verified exactly in all 7 raster captures): each row has blank bytes at both ends, so the head is at speed before the first dot. `speed` is pen 1's VS value, and `ACC`, `LEN_MIN`, `LEN_MAX` and `SPEED_MAX` come from [MACHINE]:
  ```
  v   = SPEED_MAX * speed / 1000                              mm/s
  L   = clamp((v*v*10 / (ACC*19600) + 5) / 10 + 2, LEN_MIN, LEN_MAX)   mm   (≈ v²/2a + 2, a = ACC·g)
  px  = (L * dpi * 1000 / 2540 + 5) / 10
  pad = (px * bpp + 7) / 8                                    bytes, bpp = 1 (B/W) or 8 (3D)
  ```
  Examples: 30 % → 4 mm, 77 % → 13 mm, 100 % → 21 mm. At 250 DPI 3D that's 39 / 128 / 207 bytes; at 500 DPI B/W and 50 % it's 18 bytes.
- **Next row:** `PR<dx>,<dy>` moves down `dy` rows, skipping blank ones, and shifts `x` to the next row's start.

**Frequency formula** (`0x40ce0f`, integer division throughout; verified against all four captures). `ppi` is the job PPI and `s` is pen 1's VS value:
```
if PPI is Auto or outside 30..1500:  R, V, F = MAX_FREQ_RAST, MAX_FREQ_VECT, MIN_FREQ   (200, 200, 4300)
elif s < 40:                         V = F = 600
else:
    V = 3000000 / s / 42 * 1000 / ppi
    F = V            if V > 6000
        6000         if 300 < V <= 6000
        3000000 / ((3000000 / V * 1000 - 10000000) / 30000 + 500)   if V <= 300
R = (3000000 / s / 42 * 1000 / 500) if ppi < 500 else V
```
Frequencies always use **pen 1's** speed, even when pen 1 draws nothing (capture -3: pen 1 at 100 % gives 101/101/2595, but only pen 2 is used). PPI is one global setting, not per pen.

The PPI value actually sent was 700 even though 750 was the intended setting. The UI may round or step PPI; this needs checking in the UI DLL.

### Vectors (after `ESC%E;`)
```
SP<pen>; PR; PU<dx>,<dy>; PD<dx>,<dy>; …      relative moves in dots, one SP per pen colour
```
Relative moves continue from wherever the last raster row left the head. The driver tracks the head position exactly.
- `PR;` follows only the **first** `SP` after `ESC%E`; later pen changes are a bare `SP<pen>;`.
- A path starts with `PU<dx>,<dy>;` only if its first point isn't where the head already is.
- `PU;` follows the last path.

### Head bookkeeping (verified by re-encoding every capture byte for byte)
- The job origin (0,0) is the head's position when the job starts (Home: the machine origin). The start move goes to the first row's left edge.
- After the start move the driver sends `SP<pen>;PR1,0;` and counts the 1-dot nudge. **Vector-only jobs don't send it but still count it**, so their coordinates are one dot right of what the stream alone implies.
- The first row starts wherever the head is (so in 8-bit jobs row 0 is burned one dot right and the next move corrects it with `PR-1,1`); every later row is preceded by `PR<to its start>,<dy>`.
- **Direction** (0x410fe0): each row starts at whichever end is nearer the head (ties: left to right), so the first row always runs left to right. Fits every row of every capture, including PMAG's one repeated direction.
- **Row extent** (row writer 0x410e84): after halftoning, GL358 keeps the bytes from the first to the last one holding a dot, on a byte grid that starts at the drawn area's left edge (1-bit: 8 dots a byte; 8-bit: one dot a byte). It adds one runway on each side, then pads the right end until the whole row (runways included) is a multiple of 8 bytes. That padding is what looked like an occasional "extra 32-dot block". Fits every row of all 25 GL358 captures; our driver's 1a and 1d replays are byte-identical to GL358's.

### Job end
`[PU;]PR<x>,<y>;PG;` (`PU;` only after vectors). The final move applies the [POSITION] end rule:
- Relative / Center (`POS_*_END = 5`, Back Origin Point): back to the job origin (0,0), **not** the start point.
- Home (`POS_HOME_END = 3`, RightTop): to a fixed park point, (12991, 1) at 500 DPI. That is the 635 mm field's right edge plus the Home X offset below (660 mm = 12992 dots), minus one dot.
- **Home X offset:** in Home jobs every absolute X is the page X plus `LEN_MAX × dpi / 25.4` + `OFFSET × dpi / 25400` (GL358_MER.ini `[MACHINE] LEN_MAX = 24` mm and `OFFSET = 1000` µm, each truncated: 0x40cb31, 0x40cb8d; added at 0x4110ea), **491 dots at 500 DPI** (472 + 19); Y has no offset. With the rotary fixture the rotary Offset replaces `OFFSET`, and `LEN_MAX` stays (CorelDRAW 3g: 472 dots). Found in the Win7 side-by-side (`tests/phase3/win7-compare/`) as 492, corrected Dec 19 by `position.pdf`: CorelDRAW drew its square at pixel 393 on both drivers (Y 392 on both), and GL358 wrote it at file x 884. GL358's ordered dither (x mod n on its own pixels) agrees. The machine's X origin sits about 25 mm left of the field. Other DPIs not checked.

`PG` ends the page. There is no PJL/UEL wrapper.

### Rotary fixture
Found from `tests/rotary/` (GL358, 500 DPI, Home) and GL358_MER.dll / GL358_MERUI.dll:
- `SC0,<dpi>,0,<Ys>` with Ys = diameter_um × dpi / 88973 (unsigned, rounded down; 0x40cf4f). 50 mm → 280, 75 mm → 421. Row and vector coordinates stay in page dots.
- Page size in dots: printable = exact size × dpi / 25.4 rounded down (bed 12500 × 9015 at 500 DPI), physical = rounded (9016); `testrun caps`, Windows 7. Rotary page height = diameter × 3.1416 rounded to µm (GL358_MERUI.dll 0x40dbf7), 157,080 µm for 50 mm → 3092 dots.
- Page: in a CorelDRAW job with Rotary on, GL358's page is 440 mm × π·d (CorelDRAW stretched its page onto our bed when we reported the bed instead). `testrun caps` always sees the bed, because it can't tick GL358's Rotary box.
- X offset (`+0x1be4`): rotary uses OFFSET_um × dpi × 10 / 254000 (0x40cb5a) instead of `[MACHINE] OFFSET`; the 24 mm `LEN_MAX` part (`+0x1bd0`) is still added. A 10 mm offset moves everything +196 dots.
- No end move: the job ends `ESC%E;PG;`.
- UI (0x40db62): page width = `DEFAULT_X` (440 mm), page height = round(diameter × 3.1416). A design centred on that page is centred on the circumference.
- `ESC!s<diameter>R` (0x40f424) is only in the Explorer header (OutHeaderExp), not in Mercury jobs.
- `[ROTARY]` in GL358_MER.ini: DEFAULT_X = 440000, OFFSET = 0, DIAMETER = 50000 (0.001 mm), SHOW = 1, SWITCH_DEF = 0.

### Confirmed along the way
- A pen with Vector unticked drops its vector paths (the pen 2 outline is absent from -6, -8 and -stamp), the same way Raster-off drops raster.
- The third frequency branch (300 < V ≤ 6000 → F = 6000) is confirmed by capture -6 (30 % → 340/340/6000).

### Still unknown (needs captures with one setting changed; see [TEST_PLAN.md](TEST_PLAN.md) §4)
- The Home X offset and park point at other DPIs (only 500 DPI captured; assumed to be 25 mm and 660 mm).
- ~~`RS` bit~~: solved Dec 19, it is the per-pen Ramp checkbox (see the header table).
- Why 750 became `PI700`.
- Stamp shoulder: rule read from the code (see the raster section) and checked at 250 and 500 DPI. Still unchecked: a non-default Adjusting-bar curve.
- Color-Fill mode, invert, Without Home, Bottom Up, and Home with other end modes.

### Rendering features the driver implements (and a rebuild must too)
Implementation status of each rule: [PROGRESS.md](PROGRESS.md) and the README's feature table. Rules marked "code" there haven't been compared with GL358's output yet.

- Halftoning: ordered dither 2×2 to 8×8 (Dot / Bayer / Corner patterns), and error diffusion (Floyd, Stucki, Jarvis), with an Enhance option. Defaults: dither, 8×8, Dot.
  - `NeedFillPattern` (0x40ddb8) looks up a table of (n²+1) levels × n² cells: burn = table[level][y mod n][x mod n] (one dword, 0 or 1, per cell). Level k turns on k cells, but not always the same cells as level k − 1 (see the table list below), so the driver keeps every level.
  - `sub_40db3c` maps the pixel value to a level; for 8×8 without Enhance it is value × 1000 / 3984, plus (−8 − contrast) / 16 (contrast ≥ 0) or (contrast + 8) / −16, clamped to 0..64.
  - Tables (sizes 2–8; patterns 0 Dot, 1 Bayer, 2 Corner; NeedFillPattern's jump table at 0x40e0a5): 2: 0x416204/0x4162a4/0x416254, 3: 0x4162f4/0x4165c4/0x41645c, 4: 0x41672c/0x416fac/0x416b6c, 5: 0x4173ec/0x41883c/0x417e14, 6: 0x419264/0x41bc04/0x41a734, 7: 0x41d0d4/0x421d64/0x41f71c, 8: 0x4243ac/0x42c5ac/0x4284ac. Pattern 3 (halved level; tables 0x4306ac/0x4308ec/0x43139c for 4/6/8) isn't offered by the UI. Size 10 (0x43349c) runs past the end of .data, and the UI offers 2–8 only. Most tables are nested; 6×6 and 8×8 Bayer and 7×7 Dot are not, so the driver keeps every level (one 64-bit mask each).
  - Drawn area for a filled path: the pixels whose centres are inside it, so left = ⌈xLeft⌉ and right = ⌈xRight⌉ exclusive. GDI's PATHOBJ_vGetBounds reports right and bottom one FIX unit past the edge, so the driver uses (xRight + 14) >> 4. One extra column here moved where error diffusion drops its error and changed 927 dots of CorelDRAW's 1a.
  - Error diffusion (band rasteriser 0x40b06c, `+0x1c20` = 1, kind `+0x1c28`): one pass over the drawn area's rectangle (`+0x1d94..+0x1da0`), every row from top to bottom, blank rows included (so error is never reset), x counted from the rectangle's left edge, and error dropped at its edges. v = pixel darkness − `+0x1c1c` (Contrast), clamped 0..255. Kernels 0x40e0cf Floyd (2 rows, /16: 7 right; 3 5 1 below), 0x40e2af Stucki (3 rows, /42: 8 4; 2 4 8 4 2; 1 2 4 2 1), 0x40e7f0 Jarvis (3 rows, /48: 7 5; 3 5 7 5 3; 1 3 5 3 1). Error buffer = signed bytes, row y mod K; at x = 0 the row furthest ahead is zeroed; burn when cell + v ≥ 127, then e −= 255; each weight truncated with idiv and added with byte wrap; neighbours off the row's ends dropped.
  - Enhance (`+0x1c2c`): sub_40db3c then gives level = (256·v + 127) / 256 (0..255 for 8×8), and NeedFillPattern's second branch spreads levels above n² over an extra table; not implemented.
  - Level divisor D per size (sub_40db3c, Enhance off): 2: 63750, 3: 28333, 4: 15937, 5: 10200, 6: 7083, 7: 5204, 8: 3984 (≈ 255000 / n²); level = value × 1000 / D, clamped to n².
  - Phase: cell = (page x mod n, page y mod n), page-anchored, as in the code. (Fitted earlier as (x + 1) mod 8 while the Home offset was taken as 492; see Home X offset.)
  - Colour → value: 255 − (31 R + 59 G + 10 B + 50) / 100, rounded. Fitted to a 25-square grey-step print (greys 5–95 % and six muted colours); the Floyd print of the same design pins the rounding (its blue square, 94.5, must be 95). With that, our error diffusion reproduces GL358's 1a print dot for dot.
  - B/W fills: a colour that isn't exactly a pen colour is engraved on pen 1.
- Modes: B/W, Color-Fill, 3D (grayscale → power), Stamp (shoulder/pitch).
- Pen mapping: 16 RGB colours → power/speed/PPI/raster/vector/air. Hairline strokes are output as vectors, everything else as raster. Vector handling modes: Normal / All Raster / Vector Sorting / Optimization Sorting.
- Vector ordering, chosen by `[VECTOR] VECT_DEF` (`+0x6f4`, 0x40cbb0): 0 Normal → 0x40b5a3, a stable insertion sort by pen (`+0x10`, set from 0x405ff3, the nearest pen colour within squared distance 0x30000); 1 All-raster → no sort, and hairlines go to the raster handler (0x408c18 instead of StrokeVector 0x408c9e); 2 Vector → 0x40b659, inside-first (a path moves in front of the first earlier path whose bounding box contains its own, edges inclusive); 3 Optimized → 0x40b76b `VectorSortNearest`: greedy from the head (`+0x1db8/0x1dbc`), take the path whose start or end is strictly nearest (squared distance, 0x40b729), reversing a path whenever its end beats the best so far (that reversal sticks even if another path wins).
- Bed 635 × 458 mm (units 0.001 mm). DPI 200–1000. Top-down/bottom-up direction. Mirror, invert, rotary (diameter), dual-head, border, position modes (Home / Without Home / Relative / Center).

## 3. Rebuild options (history: Option B was chosen)

### Option A — Standalone 64-bit job sender (recommended first)
A Windows app (Python or C#) that takes **PDF / SVG / EMF** exported from CorelDRAW, Inkscape, Illustrator etc. (or printed through "Microsoft Print to PDF"). It shows the 16-pen table and job settings, renders and dithers the raster, extracts hairline vectors, emits the byte stream above, and sends it **RAW** through `OpenPrinter`/`WritePrinter` to a "Generic / Text Only" queue on LPT1 (or writes `\\.\LPT1` directly).

- ✅ No driver signing and no spooler architecture issues. Not affected by Microsoft's third-party driver phase-out or by Windows Protected Print Mode.
- ✅ Can import/export the original `.MER` pen files.
- ❌ You can't hit Print in CorelDRAW; there's an export-then-send step. (A "print to PDF, then watched folder → auto-send" mode closes most of that gap.)

### Option B — Native x64 printer driver (port of MSPLOT + GCC changes)
Recompile Microsoft's MSPLOT sample for x64 (it shipped in WDK 7.1.0 and the Windows 8/8.1 sample archives; it was removed from the current Windows-driver-samples repo). Then re-implement GCC's additions: header, `ESC!` pen tables, raster/dither pipeline, vector sort, and a new property-sheet UI.

- ✅ Same workflow as before: pick "Mercury" in any app's Print dialog.
- ❌ About 3× the work. You'd re-implement GDI driver callbacks, and the UI DLL is a full rewrite.
- ❌ An x64 v3 driver package needs a signed catalog. For personal use that means a self-signed cert added to Trusted Root + Trusted Publishers (doable, but fiddly).
- ❌ v3 drivers are being phased out. Microsoft stops servicing third-party drivers in stages from 2025 to 2027. Existing drivers still install and work, but Windows Protected Print Mode (opt-in, Win 11 24H2+) blocks them entirely.

### Option C — Stopgap: 32-bit VM
Run Windows XP/7 32-bit in a VM with the original driver and pass through LPT (VMware/VirtualBox host parallel port). This works today with zero development, but host LPT passthrough is flaky on modern hypervisors. **We need this VM anyway** to capture reference output (see §4).

## 4. Work plan (Option A, not followed)

| # | Phase | Deliverable | Rough effort |
|---|---|---|---|
| 0 | **Reference captures** | 32-bit XP/7 VM + original driver printing to `FILE:`. Capture ~15 test jobs (single vector line, filled square at each DPI, each dither type, 3D gradient, multi-pen, each position mode). These become golden fixtures. | 1–2 days |
| 1 | Protocol completion | Decode the RLE compressor exactly; identify the unknown `ESC!` fields (`!sR`, `!rA`, `!rN`, `!rB/M`, `!mS/!sS`) by diffing captures while toggling one UI option at a time. | 2–4 days |
| 2 | Byte-stream generator | Library: header / raster band / vector / footer writer, unit-tested byte-for-byte against the captures. | 3–4 days |
| 3 | Rendering pipeline | PDF/SVG → raster at job DPI. Halftoning (ordered + 3 error-diffusion kernels), 3D and Stamp modes, colour → pen mapping, hairline → vector extraction with nearest-neighbour ordering. | 5–8 days |
| 4 | Transport | RAW send via winspool to LPT1 / USB00x; job cancel; "Generic / Text Only" queue setup helper. | 1 day |
| 5 | UI | Pen table (16 colours), job settings, `.MER` load/save, preview, send button; optional watched-folder mode. | 4–6 days |
| 6 | Hardware validation | Graduated tests on the machine: low power, small jobs, then real jobs. Confirm uncompressed vs compressed, home/position behaviour, air assist. | 2–3 days |

**Total ≈ 3–5 weeks** of focused work. Option B would add roughly 6–10 weeks on top of phases 0–2.

## 5. Risks / open questions
- **Unverified rules.** Anything taken only from GL358's code is a guess until a capture or side-by-side print agrees ([TEST_PLAN.md](TEST_PLAN.md)). The `ESC!` fields turned out to be Explorer-only and don't matter for the Mercury.
- **Laser safety.** A malformed power/speed table could fire at full power. Validate against limits before sending (power 0–100, speed ≤ `SPEED_MAX`=1067, PPI range), and test the first jobs at low power on scrap.
- **Firmware variants.** Profiles for other GCC models (Explorer, Venus, Spirit…) appear in the INF, commented out. Only Mercury is in scope.
- **Parallel hardware.** The PC needs a real LPT port (onboard or PCIe card) or a USB printer-class adapter. The driver never reads status, so one-way adapters are fine.
