# Open-GCCLaser

A 64-bit Windows printer driver for the **GCC Mercury LaserPro I** CO2 laser, to replace GCC's
32-bit-only GL358 v3.58 driver (Windows 2000/XP era). The same source also builds for 32-bit.

GL358 is a GDI plotter driver built on Microsoft's MSPLOT sample, so this project starts from
MSPLOT (MIT-licensed, `src/LICENSE-MSPLOT.txt`) and adds GCC's laser protocol on top.

> **Not ready for the laser yet.** The test package now includes a first **GCC Mercury LaserPro I**
> model that writes the Mercury job format, but its output hasn't been checked against the GCC
> driver yet. It prints to a file on purpose. Don't send its files to the machine until they've
> been compared side by side (Phase 6).

## Progress

| Phase | What | Status |
|---|---|---|
| 0 | Decode the protocol from captures, build a decoder/linter | **Done** |
| 1 | Stock MSPLOT on 64-bit Windows (and 32-bit) | **Done** |
| 2 | Map the original driver's functions onto the MSPLOT source | **Done**: [docs/function_map.md](docs/function_map.md) |
| 3 | Renderer: Mercury output (header, pens, raster, vectors, 3D, stamp) | In progress |
| 4 | Properties UI: pen table and job options like the GCC dialogs | Planned |
| 5 | Signed installer for Win10/11 x64 | Planned (test-signed packages exist) |
| 6 | Side-by-side validation against the original driver, then real cuts | Planned |

Details: [docs/OPTION_B_NATIVE_DRIVER_PLAN.md](docs/OPTION_B_NATIVE_DRIVER_PLAN.md).

**Required in the finished driver:** the **rotary fixture** (GL358's "Rotary Fixture" option with
its diameter setting) as well as the flat bed. The job format is now done and verified (see
"Rotary fixture" under Phase 3); the property page that sets the rotary page size is Phase 4.

### Phase 1 results (Dec 2026)

- Builds with VS 2022 Build Tools + Windows SDK only (no WDK), 0 warnings, for x64 and x86.
- 64-bit fixes in the MSPLOT source: SEH keywords in `cachegpc.c`, pointer arithmetic in `plotgpc.c`
  (the PCD compiler now produces byte-identical `.pcd` files on x64 and x86).
- **Windows 11 x64:** installs test-signed without test-signing mode; a GDI test page prints correct
  HP-GL/2 vectors, fills and RTL raster (`tests/phase1/msplot64-dj750c-gdi-test.prn`).
- **Windows 7 32-bit with CorelDRAW:** installs with `install-win7.cmd`; CorelDRAW prints outlines,
  fills and text through the driver (`tests/phase1/msplot-x86-win7-coreldraw.prn`).
  Designs outside the page are clipped, so the laser driver needs forms matching the bed.

### Phase 3 progress

- **Encoder done and proven:** `src/gcc/merc.c` writes the Mercury stream (header, frequencies,
  runway, RLE rows both ways, head moves, vectors, end move). Rebuilding every golden capture from its
  decoded content gives **byte-identical output for all 16 captures** (x64 and x86 builds):
  `tools\merctest\run.ps1`. A Python reference (`tools/merctest/mercref.py`) holds the same rules.
- **Driver integration, first cut, printing on Windows 11:** a new "Open-GCCLaser GCC Mercury
  LaserPro I" model (`src/mini/mercury/mercury.pcd`, bed 635 × 458 mm, no margins) switches the
  renderer to `src/plotter/mercury.c`:
  - GDI draws each page into a banded 24-bit surface at the job DPI;
  - the drawing hooks record each object's bounds (rows span object bounds, as in GL358);
  - cosmetic (hairline) strokes become vector cuts for the nearest pen colour instead of being drawn;
  - each band is converted to rows (B/W dithered as GL358 does, or 3D levels), then `merc.c`
    writes the job.
- **First real prints (Dec 18):** `tools/gditest` drew test designs through the installed driver.
  gccview decodes all three outputs with no lint errors: frequencies and runway as expected, a
  20 × 10 mm box gives exactly 197 rows at y = 10.0 mm, filled shapes and text come out as raster,
  red and blue hairlines as vector cuts on pens 2 and 5, and the job name comes through. Files:
  `tests/phase3/win11-gditest-*.prn`, preview `tests/phase3/win11-gditest-basic.png`.
- **Bugs fixed during bring-up:**
  - MSPLOT overwrites the PCD's DeviceName with the INF model name, so the Mercury model is now
    recognised by its data file (`MERCURY.PCD`).
  - GDI doesn't call DrvSendPage reliably for a banded surface, so the page is flushed after the
    last band.
  - The spooler resets the DC before each page, so the job name is carried across ResetDC.
- **Trace for debugging:** create an empty `C:\Windows\Temp\ogl-merc.log` (writable by everyone)
  and the driver appends what it does; delete the file to stop.
- **Side-by-side with GL358 on Windows 7 (Dec 18):** the same CorelDRAW design on the same
  635 × 458 mm page through both drivers (`tests/phase3/win7-compare/`). Header, frequencies, runway,
  all 3293 rows (y, count, direction) and the ink size matched. Differences found and handled:
  - GL358 adds **25 mm to X in Home mode**. That also explains its park point. Now done: after the
    fix, the start point and every row's left edge match GL358 exactly.
  - GL358 pads **1-bit rows to a multiple of 32 dots**. Now done, though GL358 sometimes adds one
    more 32-dot block (blank travel only, not yet predictable).
  - GL358 **dithers** CorelDRAW's black outline (2 of every 8 dots dropped), because its CMYK black
    isn't pure RGB black. Ours burned it solid; dithering is now done (below).
- **Dithering, matching GL358's defaults (Dec 18):** GL358's default is ordered dither on an 8 × 8
  "Dot" screen, a dot that grows from the cell centre over 64 levels. Read from its code:
  - grey level → screen level: level = darkness × 1000 / 3984 (0..64), shifted by the Contrast
    setting (no change at the default 0);
  - the screen is anchored to the page, not to each object: cell = ((x + 1) mod 8, y mod 8) in dots.
  - Checks: the screen and phase reproduce every dot of GL358's outline in the Windows 7 capture
    (64 of 64), and our 50 % grey test box prints at 48.6 % coverage (level 31 of 64) with every
    dot where the screen puts it.
  - Colour → darkness, settled by a grey-step print from CorelDRAW through both drivers on
    Windows 7 (`tests/phase3/win7-grey/`): darkness = 255 − (31 R + 59 G + 10 B) / 100 reproduces
    all 25 of GL358's squares. (CorelDRAW sends 50 % grey as 127 to both drivers.)
  - Fills whose colour isn't exactly a pen colour are engraved as grey with **pen 1**, as GL358
    does (it put every grey and muted-colour square on pen 1; we had used the nearest pen).
  - **Confirmed on Windows 7 with driver 0.3.0.9:** the same CorelDRAW document through our driver
    now matches GL358 on all 25 squares, all on pen 1 (`tests/phase3/win7-grey/ogl-corel-grey-0309.prn`).
    Tip: close CorelDRAW before reinstalling, or it keeps using the old driver.
  - `mercury.ini`: `Halftone=DITHER` (default) or `THRESHOLD`, and `Contrast`.
  - **All of GL358's screens:** `Matrix=2..8` and `Pattern=DOT|BAYER|CORNER` use GL358's own tables
    (`src/plotter/gl358_screens.h`, generated by `tools/re/screens.py` from a local GL358_MER.dll)
    and its level formula for each size. Only the default 8 × 8 Dot is checked against output so far.
  - **Error diffusion:** `Halftone=ERRDIF` with `Diffusion=FLOYD|STUCKI|JARVIS` follows GL358's
    kernels: signed-byte error rows, burn at error + darkness ≥ 127, each weight truncated
    (Floyd /16, Stucki /42, Jarvis /48). Taken from its code; not yet compared with a GL358 print.
    One known difference: error doesn't carry across rows that have nothing on them.
- **Vector modes (Dec 18), from GL358's code** (`[VECTOR] VECT_DEF`; no captures of the non-default
  modes yet): `VectorMode=NORMAL` (default: cuts grouped by pen, drawing order kept), `ALLRASTER`
  (hairlines engraved instead of cut), `VECTOR` (a shape inside another is cut before it) and
  `OPTIMIZED` (nearest-first from where the raster leaves the head, reversing paths when their end
  is nearer).
- **Stamp shoulder (Dec 18):** the ramp on every edge of a stamp is GL358's: width floor(pitch in
  dots) − 1, levels from the 16-step Shoulder Level curve, measured as chessboard distance from the
  edge (so top, bottom and corners too). Starting from rows flattened to full power, the C code
  rebuilds all four stamp captures byte for byte (`tools/merctest/run.ps1`). Settings: `[Stamp]
  Pitch` and `Level1..16` in `mercury.ini`.
- **Rotary fixture (Dec 18):** three GL358 captures (50 mm, 75 mm, 75 mm with a 10 mm offset,
  `tests/rotary/`) plus GL358's code give the whole rule. With rotary on, GL358:
  - sends `SC0,<dpi>,0,<diameter × dpi / 88973>` (diameter in 0.001 mm, rounded down: 280 for 50 mm,
    421 for 75 mm at 500 DPI). The design itself is still sent in plain dots; the machine scales Y;
  - uses the rotary Offset as the X offset (offset × dpi / 25400) instead of the 25 mm Home offset;
  - ends the job without the park move;
  - sets the page (in its UI) to 440 mm (`DEFAULT_X`) wide by π × diameter tall, so a centred design
    sits at half the circumference.
  - Our encoder rebuilds all three rotary captures byte for byte (and still all 16 flat ones).
    The driver reads `[Rotary] Enable / Diameter / Offset` from `mercury.ini`; until the Phase 4
    property page exists, set the page size in the application yourself.
- **Row direction rule found:** every row inside an object's bounds uses up a direction even when
  it's blank and skipped; rows outside every object don't (PMAG.prn versus the 5 × 1.5 captures).
- **Settings for now:** `mercury.ini` in the driver folder (DPI, PPI, mode, position, mirror,
  runway, halftone/contrast/threshold, Home park point, per-pen speed/power/raster/vector/colour). Defaults are GL358's.
  Phase 4 replaces it with property pages.
- **Not done yet:**
  - GL358's Enhance option (a finer level scale, up to 255 levels on a matrix);
  - geometric thin lines as vectors (only cosmetic hairlines count);
  - multi-pen raster blocks;
  - rotary page size set by the driver (for now set it in the application; Phase 4).
- **Grey-step test:** `gditest ... grey` prints 25 squares (greys 5–95 % and six muted colours);
  `python -I tools/gditest/greystep.py ours.prn gl358.prn` reads each square's dither level from
  both files. On Windows 11 every square comes out at the level our formula predicts; the same
  print through GL358 on Windows 7 will show whether GL358 converts colour to grey the same way.
  GL358 can't be driven by gditest: on Windows 7 it crashes the spooler inside `msvcrt.dll`
  (which only GL358's DLLs use) with every page setting tried. Print `tools/gditest/greystep.svg`
  (the same squares on a 635 × 458 mm page) from CorelDRAW instead.
- **Next:** test prints on Windows 11 and on the Windows 7 + CorelDRAW machine, compared byte by byte
  with the GCC driver's output for the same designs.

## What we know about the protocol

The Mercury takes HP-GL/2 with PCL-style raster rows embedded. Everything below is verified against
real captures in `tests/golden/`; the full spec is in [docs/REBUILD_SCOPE.md](docs/REBUILD_SCOPE.md) §2.

- **Header:** `ESC%N<job>`, `IN;`, then `VS<speed>;FS<power>;` for all 16 pens
  (speed in 0.1 %, power in %), `RS65535;` (meaning unknown, always 65535), `PI<ppi>;`,
  `IP0,0,2032,2032;SC0,<dpi>,0,<dpi>;` so one unit is one dot, then the start move
  (`PA` for Home, `PR` for Relative/Center).
- **Pulse frequencies** (`ESC*U…R`, `ESC*U…V`, `ESC*M…F`) are computed from pen 1's speed and the
  global PPI. Formula is exact on all captures.
- **Raster:** `ESC%A` (1-bit) or `ESC%D` (8-bit power levels), compression mode 1. Each row is a
  big-endian u16 length, `(count, byte)` runs, `00 00`. Rows go both ways; right-to-left rows are
  bit-reversed (1-bit) or byte-reversed (8-bit).
- **Acceleration runway:** blank bytes at both ends of each row, length from pen 1's speed and the
  machine's acceleration (3 mm at low speed up to 24 mm). Exact on all 7 raster captures.
- **3D mode:** level = (2 × black %, capped at 199) × pen 1 power / 100.
- **Stamp mode:** every non-white pixel at full level, plus a shoulder ramp at every edge whose width
  comes from Pitch (mm) and whose steps come from the 16-step Shoulder Level table.
- **Vectors:** after `ESC%E;`, `SP<pen>;` then relative `PU`/`PD` moves in dots. Pens with Raster or
  Vector unticked drop those objects. Mirror negates every X move.
- **Not part of the stream:** air assist (manual on this machine).
- **How the original driver works** (Phase 2): GDI plays each page into a banded surface. A first
  pass records every object's bounds and pen and captures hairlines as vectors; then each band is
  rasterised and written as rows spanning the objects' bounds plus the runway; vectors come last,
  sorted nearest-neighbour. The pen table also has per-pen PPI, Blow and Auto Focus columns, and the
  options page has a "Use Acceleration Area" tick that switches the runway.
- **Home X offset:** in Home jobs every absolute X is page X + 25 mm (the machine's X origin is
  25 mm left of the field). Found by printing the same design through both drivers on Windows 7.
- **Job end:** Relative/Center jobs return to the job origin; Home jobs park at (12991, 1) at 500 DPI,
  which is the field's right edge (635 mm) plus that 25 mm. RLE runs are capped at 128 bytes.
- **1-bit row width:** the object part of each row is a multiple of 32 dots.
- **Still unknown:** the `RS` mask (possibly the Blow ticks), the occasional extra 32 dots at the right of 1-bit rows, why PPI 750 was sent as 700, a custom Shoulder Level curve,
  Color-Fill mode.

## Install a test build

- **Windows 10/11 x64:** `install\make-package.ps1`, then `install\install-test.ps1` as admin.
  Adds printers that write to files under `build\x64\`; "Open-GCCLaser Mercury (file)" writes
  `printout-mercury.prn`. Undo with `install\uninstall-test.ps1`.
- **Windows 7 (32- or 64-bit):** extract `build\OpenGCCLaser-test-driver-win7.zip`, run
  `install-win7.cmd` as administrator. It checks each step and writes `install-log.txt` on failure.
  It adds "Open-GCCLaser Mercury (file)" plus the two MSPLOT test printers, all on `FILE:`.
  Undo with `uninstall-win7.cmd`.
- **Mercury settings:** edit `mercury.ini` in `C:\Windows\System32\spool\drivers\x64\3`
  (or `W32X86\3` on 32-bit) as administrator. Print a design to a file, then compare it with the GCC
  driver's file for the same design: `python tools\gccview\gccview.py <file.prn>`.

Both trust a local self-signed test certificate ("Open-GCCLaser Test Signing") on that machine.

## Build

Needs Visual Studio 2022 Build Tools (MSVC v143) and Windows SDK 10.0.22621. No WDK.

```
build.cmd              # release, x64
build.cmd debug
build.cmd x86          # 32-bit (Windows 7 32-bit test machine)
```

Output goes to `build\<arch>\<config>\`: `oglplot.dll` (render), `oglplui.dll` (UI), `plotgpc.exe` (PCD compiler).

## Tools

- `tools/gccview/gccview.py FILE.prn [--png OUT] [--dump]` decodes, lints and previews a GL358 print file.
- `tools/merctest/run.ps1` replays every golden capture through the C encoder and compares byte for byte
  (`build.cmd` builds `merctest.exe`); `mercref.py CAPTURE.prn` does the same with the Python reference.
- `build\x64\release\gditest.exe "<printer>" [out.prn] [basic|box|hair|grey]` prints a GDI test design (boxes, text, hairlines, grey steps) to a printer, optionally straight into a file. The Windows 7 zip has the 32-bit build in `tools\`.
- `tools/gditest/greystep.py OURS.prn [GL358.prn]` measures the dither level of each square in a `grey` print.
- `tools/re/xref.py` is a capstone helper used to read the original DLLs.
- `tools/re/funcmap.py` maps the original DLLs' functions to the MSPLOT source; `tools/re/dialogs.py`
  dumps their dialog layouts. Output is in `docs/re/`.

## Layout

```
src/        MSPLOT source (plotter = render DLL, plotui = UI DLL, lib, plotgpc, mini = PCD sources)
install/    INF, packaging and install scripts
docs/       protocol spec and plan
tests/      golden captures from the original driver, Phase 1 outputs
tools/      decoder and reverse-engineering helpers
```

The original GCC driver files aren't in this repo.
