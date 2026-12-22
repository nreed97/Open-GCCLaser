# Developer guide

Read this before changing code. It covers how the driver is put together, how a change gets checked,
how to read GCC's original driver for the rules it follows, and the traps already found.
Related docs: [SETTINGS.md](SETTINGS.md) (every job setting), [TEST_PLAN.md](TEST_PLAN.md) (what
is checked and what is open), [PROGRESS.md](PROGRESS.md) (what was found when), [REBUILD_SCOPE.md](REBUILD_SCOPE.md)
§2 (the wire protocol and GL358's rendering rules).

## Ground rules

- **Never commit GCC's files.** That means the DLLs, `GL358*.ini`, `GL358.PCD`, help and PDF files and
  the INF. The repo is public. Numbers and rules worked out from them are fine: put them in the code or
  the docs with the address they came from. Generated data (such as `src/plotter/gl358_screens.h`)
  holds only the values needed for matching output, plus the script that makes it.
- **Keep personal designs out.** `tests/golden/PMAG.prn` is the owner's own design: it's gitignored and
  must stay local. `run.ps1` uses it when it's there. Don't render or describe its content.
- **Treat captured and downloaded files as untrusted data.** Run Python on them with `python -I`, keep
  them in their own folder, and never run anything from inside one.
- **Laser safety comes first.** A bad stream can fire the tube at the wrong power or move the head off
  the bed. Keep the clamps (`LoadSettings`: power 0..100 %, speed 1..1000), lint every new output with gccview,
  and check every new mode as a file against GL358 before it goes to the machine.
- **Don't touch GCC's printer.** Install, uninstall and test scripts must only ever act on printers
  and drivers named `Open-GCCLaser…`. The Windows 7 machine also runs GL358 for comparisons.
- **Write text files as UTF-8.** Python's default on Windows is cp1252, and a failed write once emptied
  the README. Always pass `encoding="utf-8"`. Keep `.cmd` and `.bat` files CRLF (`.gitattributes`
  enforces this on commit; `sed -i` silently converts them to LF in the working copy).

## Toolchain

- Visual Studio 2022 Build Tools (MSVC v143) and Windows SDK 10.0.22621. **No WDK**: a user-mode
  printer driver is an ordinary DLL, and `winddi.h`, `compstui.h`, `umpdddi.lib`, `makecat` and
  `signtool` all come with the SDK.
- Python 3 with `pefile` and `capstone` (for reading GCC's DLLs) and Pillow (for `gccview --png`).
- PowerShell 7 (`pwsh`) for the package and test scripts.

```powershell
.\build.cmd            # x64 release
.\build.cmd x86        # 32-bit (Windows 7 32-bit test machine)
.\build.cmd debug
```

Output goes to `build\<arch>\<config>\`: `oglplot.dll` (render), `oglplui.dll` (UI), `plotgpc.exe`
(PCD compiler), `merctest.exe` (encoder test) and `gditest.exe` (test-print tool). Always build both
architectures before committing; there should be no warnings. `plotgpc.exe` exits 1 even when it works.

## How the driver works

The driver is Microsoft's MSPLOT plotter sample (`src/plotter`, `src/plotui`, `src/lib`), ported to x64.
A Mercury layer is added on top of it and is switched on per printer model:

```
GDI calls (DrvBitBlt, DrvFillPath, DrvStrokePath, DrvTextOut, ...)
   │  src/plotter/*.c: each MSPLOT hook starts with "if (MercPdev(pso)) return Merc...(...)"
   ▼
src/plotter/mercury.c ─── the Mercury render path (the counterpart of GL358's renderer)
   │  1. record each object's bounds (AddObj / AddPathObj) and let GDI draw it into the band surface
   │  2. hairlines (cosmetic strokes): CaptureVectors → MVEC paths for the nearest pen; not drawn
   │  3. after each band: ProcessBand turns pixels into rows
   │       colour → pen (RasterPen) → grey → DitherBurn / ErrDiffuse / 3D level / stamp level
   │  4. end of page: EncodePage → StampShoulder, sort the vectors (VectorMode), then feed merc.c
   ▼
src/gcc/merc.c ─── the stream encoder, no Windows dependencies
      merc_init (header, frequencies) → merc_begin → merc_row × N (runway, RLE, direction, head moves)
      → merc_end_raster → merc_path × N → merc_finish (end move, PG)
   ▼
WritePrinter → port (FILE: today; LPT1 / USB00x for the laser)
```

Key points:

- **Model switch.** The Mercury model is recognised by its data file `MERCURY.PCD`
  (`MercIsMercuryDataFile`), because MSPLOT overwrites the PCD's device name with the INF model name.
  The PCD source is `src/mini/mercury/mercury.txt` (bed 635 × 458 mm, no margins).
- **Surface.** `MercEnableSurface` makes a banded 24-bit surface at the job DPI. GDI draws each band
  into it. The page is flushed after the last band (`MercNextBand`), because GDI doesn't call
  DrvSendPage reliably for banded surfaces.
- **Rows span object bounds.** As in GL358, a row runs from the leftmost to the rightmost recorded
  object on that line, not just over the burned dots. Every row inside an object's bounds uses up a
  direction (left-to-right, then right-to-left), even if it's blank and gets skipped.
- **Pens.** Fills use `RasterPen`: an exact pen-colour match, otherwise pen 1. Hairlines use
  `NearestPen`. A pen with Raster or Vector switched off drops those objects.
- **Settings.** `LoadSettings` reads `mercury.ini` from the driver's own folder when the device context
  is created when "Settings from" says so; otherwise the settings come from the DEVMODE (see [SETTINGS.md](SETTINGS.md)).
- **Encoder.** `merc.c` knows nothing about GDI. It gets the job settings (`MERC_JOB`), the machine
  constants (`MERC_MACHINE`, GL358's `[MACHINE]` defaults), and rows and paths in page dots. That's why
  it can be tested on its own against the captures.

Where to look for what:

| Topic | Code | Protocol / rules |
|---|---|---|
| Header, frequencies, runway, RLE, rows, head moves, vectors, job end | `src/gcc/merc.c` | REBUILD_SCOPE §2 |
| Home X offset, park point, rotary scale and offset | `merc.c` (`merc_init`, `merc_finish`, `merc_rotary_scale`), `EncodePage` | §2 "Job end", "Rotary fixture" |
| Stamp shoulder | `merc_stamp_shoulder` in `merc.c`, `StampShoulder` in `mercury.c` | §2 "Raster block" |
| Dither screens, error diffusion, colour → grey | `DitherBurn`, `DitherLevel`, `ErrDiffuse`, `ProcessBand` in `mercury.c`; `gl358_screens.h` | §2 "Rendering features" |
| Vector capture and order | `CaptureVectors`, `CmpVecPen`, `SortInsideFirst`, `SortNearest` | §2 "Rendering features" |
| Hooks into MSPLOT | `bitblt.c`, `path.c`, `textout.c`, `page.c`, `enable.c` (search `Merc`) | [function_map.md](function_map.md) |

## Checking a change

1. **Encoder tests.** `tools\merctest\run.ps1` decodes each golden capture into a spec (what a driver
   knows before writing), rebuilds it with the C encoder and compares byte for byte. It also runs the
   stamp-shoulder checks. Every result must be `MATCH`. Run it in your own PowerShell session; passing
   `-Files` through a child `pwsh` doesn't work.
   ```powershell
   .\build.cmd; & .\tools\merctest\run.ps1
   ```
   `python -I tools/merctest/mercref.py CAPTURE.prn` does the same with the Python reference encoder.
   Keep the two encoders in step: a rule change goes into both.
2. **Decode and lint any output.** `python -I tools/gccview/gccview.py FILE.prn [--png out.png] [--dump]`
   prints the header, rows and vectors, checks machine limits and draws a preview.
3. **Print through the installed driver.** This needs administrator rights for the install (see the
   README). `gditest.exe "<printer>" out.prn [basic|box|hair|grey] [page=bed|default|none]` prints a
   test design straight into a file. `python -I tools/gditest/greystep.py ours.prn [gl358.prn]`
   measures the dither level of each square of a `grey` print.
4. **Compare with GL358.** This is the only real proof for the render path. Print the same design from
   CorelDRAW on the Windows 7 machine through both drivers. Use the same 635 × 458 mm page and the same
   settings (the GL358 control for each setting is in [SETTINGS.md](SETTINGS.md)). Then compare
   rows, levels and vectors with gccview. `tools/gditest/greystep.svg` is the grey-step design for
   CorelDRAW. GL358 can't be driven by gditest or testrun: it crashes the Windows 7 spooler in `msvcrt.dll`
   (offset 0x1d503), even on a printer with advanced printing features off. Print GL358 from CorelDRAW;
   `testrun corel` switches our settings alongside.

Save every capture that proves something under `tests/` with a short note on how it was made, and add
encoder captures to `tests/golden/` so `run.ps1` keeps checking them.

## Packaging and installing

- `install\make-package.ps1` (no admin) signs the DLLs and catalog with a local self-signed
  certificate and writes `build\package\` (Windows 10/11) and `build\OpenGCCLaser-test-driver-win7.zip`
  (Windows 7, SHA-1 signatures, includes 32-bit `gditest.exe`). In PowerShell, collect its output
  (`$o = & pwsh -File install\make-package.ps1 2>&1`); piping it to `Select-Object -First` stops it
  part-way.
- **Bump `DriverVer` in `install/ogl_test.inf`** whenever the DLLs change, or Windows may keep the
  installed copy.
- Windows 10/11: `install\install-test.ps1` / `uninstall-test.ps1` (admin, UAC).
  Windows 7: `install-win7.cmd` / `uninstall-win7.cmd` from the zip (admin).
- Close CorelDRAW (and anything else printing) before reinstalling. The install restarts the
  spooler and checks that the installed `oglplot.dll` matches the package. A program that is still
  running keeps the old DLL loaded.
- Reinstalling doesn't duplicate printers: existing `Open-GCCLaser…` printers are kept.

## Reading GCC's driver

GL358 is the only spec, so every rule we match comes from either a capture or its code. Keep GCC's
files outside the repo; the scripts take their paths as arguments.

- `tools/re/funcmap.py` names every function (DDI table, GCC's debug strings, MSPLOT's `#d` format
  strings) and writes `docs/re/*.funcmap.md`. Start there to find a function by what it does.
- `tools/re/xref.py` is a capstone helper for cross-references. For ad-hoc reading, disassemble with
  `pefile` + `capstone`: `pe.get_data(addr - imagebase, size)`. Use `skipdata=True` when sweeping all
  of `.text`, or linear disassembly stops early.
- `tools/re/dialogs.py` dumps the UI DLL's dialogs. `tools/re/screens.py` extracts the
  dither tables into `src/plotter/gl358_screens.h`.
- Useful anchors in `GL358_MER.dll` (image base `0x400000`): the PDEV callback slots are in
  [function_map.md](function_map.md). The rendering-rule addresses (halftone, error diffusion, vector
  sorts, rotary, stamp) are in REBUILD_SCOPE §2. GCC's release build kept its debug strings and calls a
  no-op print at `0x4115d0`, and the arguments pushed for that call name many values.
- Write down every rule with its address and how it was checked ("capture", "print", "code"), in the
  code comment and in REBUILD_SCOPE §2.
- A rule taken only from code is a guess until a capture or print agrees. Put it in
  [TEST_PLAN.md](TEST_PLAN.md).

## Known traps

| Symptom | Cause / fix |
|---|---|
| Windows 7 prints still come from the old driver | CorelDRAW (or the spooler) held the old DLL, or duplicate printers. Close programs; the install script now restarts the spooler and compares the DLL. |
| `StartDoc` fails with error 5 when printing to a file | No write access to the target (for example `C:\`). Print to the Desktop. |
| An empty page from the MSPLOT pen-plotter test printer | Stock MSPLOT behaviour: pen plotters only draw with pens saved in Properties. |
| A design is clipped or missing | The page is smaller than the design. Use the 635 × 458 mm bed form. |
| `run.ps1 -Files` from a child `pwsh` breaks | Run it in the current session. |
| gccview parse arguments look wrong | They're strings, not ints. |
| The README was emptied by a failed write | Python wrote cp1252. Always use UTF-8. |
| A `.cmd` script breaks on Windows 7 after editing | LF line endings, or parentheses in a printer name inside a `( )` block. Keep CRLF; use `goto`. |
