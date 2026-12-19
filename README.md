# Open-GCCLaser

A 64-bit Windows printer driver for the **GCC Mercury LaserPro I** CO2 laser, to replace GCC's
32-bit-only GL358 v3.58 driver (Windows 2000/XP era). The same source also builds for 32-bit.

GL358 is a GDI plotter driver built on Microsoft's MSPLOT sample, so this project starts from
MSPLOT (MIT-licensed, `src/LICENSE-MSPLOT.txt`) and adds GCC's laser protocol on top.

> **Not ready for the laser yet.** The test builds below are the stock MSPLOT plotter driver.
> They prove the driver builds, installs and prints on modern Windows, but they don't speak the
> Mercury's protocol. Don't send their output to the machine.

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
- **Next:** driver integration: banded page surface, object bounds, hairline vectors, colour-to-pen
  mapping, halftone / 3D / stamp levels, then a Windows 7 test package for side-by-side prints.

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
- **Job end:** Relative/Center jobs return to the job origin; Home jobs park at a fixed point
  (12991, 1 at 500 DPI). RLE runs are capped at 128 bytes.
- **Still unknown:** the `RS` mask (possibly the Blow ticks), where the Home park point comes from, why PPI 750 was sent as 700, a custom Shoulder Level curve,
  Color-Fill mode.

## Install a test build

- **Windows 10/11 x64:** `install\make-package.ps1`, then `install\install-test.ps1` as admin.
  Adds printers that write to files under `build\x64\`. Undo with `install\uninstall-test.ps1`.
- **Windows 7 (32- or 64-bit):** extract `build\OpenGCCLaser-test-driver-win7.zip`, run
  `install-win7.cmd` as administrator. It checks each step and writes `install-log.txt` on failure.
  Undo with `uninstall-win7.cmd`.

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
