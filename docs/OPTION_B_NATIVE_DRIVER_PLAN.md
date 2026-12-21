# Option B — Native x64 printer driver: detailed plan

Goal: pick "GCC Mercury" in any Windows 11 x64 app's Print dialog. You get the same pen table and job options as the original v3.58 driver, and the laser receives the same byte stream. Protocol background: [REBUILD_SCOPE.md](REBUILD_SCOPE.md).

**Status (2026-12-19):**

| Phase | Status |
|---|---|
| 0 Ground truth | Done: golden captures, gccview, protocol rules (open questions in [TEST_PLAN.md](TEST_PLAN.md) §4) |
| 1 MSPLOT on x64 | Done |
| 2 Function map | Done |
| 3 Renderer | Mostly done: see the status under Phase 3 |
| 4 UI | Not started; `mercury.ini` stands in ([SETTINGS.md](SETTINGS.md)) |
| 5 Packaging | Test-signed packages for Windows 10/11 and 7 work; no release installer yet |
| 6 Validation | Windows 7 side-by-side prints done for the default B/W path; the rest is in [TEST_PLAN.md](TEST_PLAN.md) |

Things that turned out differently from this plan: the DLLs are `oglplot.dll` / `oglplui.dll` rather than `GL64_*`; the GCC layer lives in `src/gcc/merc.c` (encoder) and `src/plotter/mercury.c` (render path) rather than `src/plotter/gcc/`; and GCC's own `GL358.PCD` and ini files aren't used: the project has its own `MERCURY.PCD` and `mercury.ini`. Day-to-day detail is in [PROGRESS.md](PROGRESS.md) and [DEVELOPMENT.md](DEVELOPMENT.md).

---

## 1. Findings that shape the plan

1. **The full MSPLOT source still exists, with x64 build configs.** Microsoft's WDK 8.0 MSPLOT sample is archived at
   `github.com/microsoftarchive/msdn-code-gallery-microsoft` →
   `Official Windows Driver Kit Sample/…/WDK 8.0 Samples/MSPLOT Plotter Driver Sample/`.
   It contains the renderer (`plotter/`, ~20 files), UI (`plotui/`), shared lib (`lib/`, um + km), the PCD compiler (`tools/ntres/plotgpc.c`), an INF, and `Win7/Win8 Release|x64` project configs. About 32.5k lines of C. (A copy was pulled into the session scratchpad for analysis; it is not committed here.)

2. **GL358_MER.dll is MSPLOT plus GCC additions, and the boundary is visible.**
   - Code kept from MSPLOT uses MSPLOT's own `#d` format strings (`PC#d,#d,#d,#d;`, `IW#d,…`, `RP#d;`, `ESC*b4m#dW`, `PE<=#D#D;`). They appear verbatim in both.
   - GCC's code uses CRT `sprintf` with `%d` (`ESC!v%dP`, `ESC*p%dX`, …) and leaves debug strings such as `OutHeaderExp:`, `StrokeAllRaster`, `VectorSortNearest`, `ID_ERR_DIFF_*`.
   - The DDI hook table is MSPLOT's exactly (EnablePDEV … Escape), **plus `DrvStartBanding` / `DrvNextBand`**. GCC switched MSPLOT to a banded bitmap surface (`EngMarkBandingSurface` import): graphics are rasterised into bands, while `DrvStrokePath` hairlines are captured as vectors.

3. **`.PCD` files are the same on 32- and 64-bit** (`PLOTGPC_PCD`, `#pragma pack(4)`, no pointers). The original `GL358.PCD` loads unchanged in an x64 build.

4. **The UI DLL is MSPLOT `plotui` plus GCC pages.** Its exports are a superset of `plotui.def`. It adds 8 dialog templates (IDs 101, 102, 140–145) and 32 bitmaps, which are the pen-table and job-option pages. `.MER` parameter files are INI text (`WritePrivateProfileStringW`), so we can stay compatible with existing pen libraries.

5. **Toolchain on this PC:** VS 2022 Build Tools (MSVC 14.44), Windows SDK 10.0.22621 (`winddi.h`, `winsplp.h`, `compstui.h`, `printoem.h`, `makecat`, `signtool`). **No WDK, and none is needed.** A user-mode printer driver is an ordinary DLL. We replace the WDK `WindowsApplicationForDrivers8.0` toolset with plain v143 projects and use `makecat` in place of `Inf2Cat`.

6. **This PC has no physical parallel port.** The spooler lists LPT1–3, but no parallel-port device is present. You'll need a PCIe parallel card, a USB-to-parallel *printer* adapter (shows up as a `USB00x` port), or a different PC for the laser. The driver never reads from the device, so a one-way adapter is fine.

## 2. Architecture

```
App ─GDI/XPS→ spooler → PrintIsolationHost (x64)
                         ├─ GL64_MER.dll   (renderer: MSPLOT x64 + GCC laser layer)
                         │     ├─ MSPLOT core: PDEV, forms, PCD, brushes, paths, HP-GL/2
                         │     └─ gcc/: banding surface, halftone, pen map, vector sort,
                         │              header/band/footer writers, RLE, 3D/stamp
                         └─ GL64_MERUI.dll (UI: plotui x64 + CPSUI pages for pens/job)
                         → RAW bytes → port monitor → LPT1 / USB00x → laser
Shared: GL358.PCD, GL358_MER.ini (machine profile), GL358MLNG.ini (strings)
```

How settings reach the renderer (as planned for Phase 4; from 0.3.0.25 all job and pen settings are in the private DEVMODE, set from a settings tree, with `mercury.ini` as the fallback):
- Per-job options (DPI, mode, position, direction, dithering, …) go in the **private DEVMODE**.
- The 16-pen table (RGB → power / speed / PPI / raster / vector / air) goes in **printer data** (`SetPrinterData`), as MSPLOT does for its pen setup. That way it persists per printer and the renderer can read it with `GetPrinterData`.
- `.MER` import/export lives in the UI.

New binary names (`GL64_*`) avoid any clash with the 32-bit originals.

**Alternative considered, not chosen:** a Unidrv GPD minidriver with an OEM render plug-in (Microsoft's current sample). Unidrv is built for raster output; capturing vectors would mean hooking `DrvStrokePath` through the plug-in, and the GCC code would have to be redesigned rather than ported. Porting MSPLOT keeps a direct, function-by-function match with the binary we are reverse-engineering.

## 3. Work breakdown

### Phase 0 — Ground truth and safety tooling (≈1 week)
- **0.1 Reference VM.** Windows XP or 7 32-bit VM with the original driver installed and printing to `FILE:`. Build a test-job matrix: single hairline; filled square at each DPI; each dither and error-diffusion kernel; 3D gradient; stamp; all 16 pens; each position mode; mirror/invert; multi-page. Commit the `.prn` files under `tests/golden/`.
- **0.2 Stream decoder/previewer** (`tools/gccview/gccview.py`, Python) — **first version done.** It decodes and previews both captures. It parses the Mercury stream: the per-pen VS/FS header, embedded raster rows (RLE, bidirectional), and HP-GL/2 vectors. It renders a PNG/SVG preview and **lints against machine limits** (power ≤ 100, speed ≤ 1067, PPI range, bed 635 × 458 mm). Every driver build is checked with it before anything goes near the laser.
- **0.3 Close the protocol gaps** by diffing captures while toggling one option at a time. The open items are listed in REBUILD_SCOPE.md §2 under "Still unknown": the `RS` bit, a custom stamp shoulder curve, and Color-Fill. Already confirmed from `tests/golden/`: the row format and RLE, 3D 8-bit rows, the gray curve and power scaling, stamp mode thresholding and the pitch-based shoulder ramp, speed/power units, the PPI → frequency formula (all three branches), the acceleration runway formula, mirror, vector-only jobs, and the Home/Relative/Center starts and end moves.

### Phase 1 — Stock MSPLOT running on Win11 x64 (≈3–5 days)
- Import MSPLOT into `src/` (plotter, plotui, lib/um, plotgpc). Convert to v143 projects or CMake against SDK 22621. Fix warnings and 64-bit issues (the sample already builds x64).
- Write the x64 INF (`[Manufacturer] … NTamd64`, `DriverIsolation=2`, `CatalogFile`). Self-sign the catalog, install, and print HP-GL/2 to `FILE:`.
- **Milestone:** an unmodified HP-GL plotter driver prints from Notepad and CorelDRAW on this machine. This de-risks build, install and signing before any GCC work.
- **Status (2026-12-18), build half done:**
  - MSPLOT (WDK 8.0 sample, MIT, from `microsoftarchive/msdn-code-gallery-microsoft`) imported into `src/`: `plotter`, `plotui`, `lib`, `inc`, `plotgpc`, and `mini/hpgl2pen` as a sample PCD. `install/msplot_reference.inf` is the sample's INF, for reference only.
  - `build.cmd` builds x64 with VS 2022 Build Tools + SDK 10.0.22621 (no WDK; `umpdddi.lib`, `winddi.h`, `compstui.h` are all in the SDK). Output in `build/x64/release/`: `oglplot.dll` (render), `oglplui.dll` (UI), `plotgpc.exe`. Zero warnings at /W3, static CRT, CFG on.
  - Exports match the original GL358 DLLs' driver entry points.
  - Source fixes so far: bare `try/except/finally` → `__try/__except/__finally` in `lib/cachegpc.c` (the WDK build used to define them), and a 64-bit bug in `plotgpc.c` (`LPBYTE *pByte` made the pointer-to-offset subtraction scale by pointer size, writing heap addresses into the PCD). After the fix, `plotgpc hpgl2pen.txt` is byte-identical to the shipped `hpgl2pen.pcd`.
  - Known: `plotgpc.exe` exits 1 even on success.
  - **Install half done (same day):** `install/ogl_test.inf` (x64, `DriverIsolation=2`, catalog), `install/make-package.ps1` (self-signed cert "Open-GCCLaser Test Signing" in CurrentUser\My, signtool + makecat, no admin), `install/install-test.ps1` (admin: trusts the cert in LocalMachine Root + TrustedPublisher, `pnputil /add-driver`, adds printers on file ports under `build\x64\`), `install/uninstall-test.ps1` undoes all of it.
  - Installed and printing on Win11 x64 with no test-signing mode. Two test printers:
    - *Open-GCCLaser MSPLOT Test* (HP-GL/2 pen plotter PCD): prints a valid but empty page, because MSPLOT pen plotters draw only with pens saved from the printer's Properties dialog and none have been saved yet. Expected stock behaviour, not a 64-bit bug.
    - *Open-GCCLaser MSPLOT Test DJ* (DesignJet 750C raster PCD): a System.Drawing test page comes out as correct HP-GL/2 + RTL: PE-encoded polylines for lines and the rectangle, BR/FP fill for the ellipse, and RTL raster for the text. Saved as `tests/phase1/msplot64-dj750c-gdi-test.prn`.
  - **x86 build and Windows 7 package:** `build.cmd x86` builds 32-bit with no source changes and 0 warnings; the x86 `plotgpc` output is byte-identical too. The DLLs are now named `oglplot.dll` (render) and `oglplui.dll` (UI) for both architectures. `install/ogl_test.inf` has NTamd64 and NTx86 models, with the DLLs in `amd64\` and `x86\` subfolders. Neither architecture imports anything Windows 7 SP1 lacks. `make-package.ps1` writes `build\package\` (SHA-256 catalog signature) and `build\package-win7\` (SHA-1 catalog signature, SHA-1 file hashes, OS list 6.1–10.0), and zips the latter to `build\OpenGCCLaser-test-driver-win7.zip`; the DLLs are dual-signed. `install-win7.cmd` picks x86 or x64 itself, and uses certutil and `printui.dll` (Windows 7 has no PowerShell print cmdlets). Reinstalled on Win11 with the new layout: the test page is byte-identical to the reference. Not yet tried on the Windows 7 32-bit machine, which also runs the original GCC driver, so the same CorelDRAW job can be printed to both and compared.
  - **Windows 7 32-bit, CorelDRAW (done):** `install-win7.cmd` installed the x86 driver, and CorelDRAW printed through it: 18 PE polylines, 2 fills and 20 RTL raster blocks (text), saved as `tests/phase1/msplot-x86-win7-coreldraw.prn`. A first try came out empty because the design lay outside the test printer's Letter page; with Corel's "fit to page" it prints. The laser driver will need forms that match the bed size.
  - **Phase 1 is done.** Stock MSPLOT builds, installs and prints on Win11 x64 and on Windows 7 x86 from CorelDRAW.

### Phase 2 — Binary-to-source mapping (≈1 week)
- Match every function in `GL358_MER.dll` to its MSPLOT counterpart. Use the shared `#d` strings, the DDI table, call-graph shape, and import usage.
- Output a table in `docs/function_map.md` with three categories: *identical*, *modified*, and *GCC-new*. Disassemble only the modified and new functions in detail, using Ghidra or the existing capstone scripts.
- Do the same for `GL358_MERUI.dll` against `plotui`. Dump the 8 dialog templates and the string table so the UI can be rebuilt with the same layout.

### Phase 3 — Renderer: GCC laser layer (≈4–6 weeks)
Each item is checked against the Phase 0 golden captures, byte for byte where the original is deterministic.

| Item | Source of truth |
|---|---|
| Banding surface (`DrvStartBanding`/`DrvNextBand`, `EngMarkBandingSurface`) | GCC `0x40c4e6`, `0x40c184` |
| Job header (`ESC%N`, `IN;`, VS/FS ×16, `RS`, `PI`, `IP/SC`) and footer (`PR…;PG;`) | `0x410bf4`, `0x410d0c` (Mercury path; `OutHeaderExp` is Explorer-only) |
| Raster block (`*t`/`*U`/`*M`/`*b1M`, `%A … %E`), bidirectional rows with `PR` moves | `0x410e10`, `0x410292`, captures |
| Row RLE (u16 length + count/byte pairs + `00 00`), reverse rows bit-reversed | `0x40aeda`, `0x40afb2`; **confirmed** by 1,780 captured rows |
| Ordered dither 2×2–8×8 (Dot / Bayer / Corner), Enhance | `NeedFillPattern` + tables in `.data` |
| Error diffusion: Floyd, Stucki, Jarvis | `IsNeedFillByDiffusion_*` |
| B/W, Color-Fill, 3D (gray → power), Stamp (shoulder / pitch) | `[SHOULDER]`; Mercury encoding still needs captures |
| Pen-colour mapping (16 RGB keys) | pen records, stride `0x2c` |
| Hairline → vector capture, Normal / All-Raster / Vector / Optimized | `DrvStrokePath 0x408815`, `StrokeVector` |
| Vector nearest-neighbour sort, clustering | `VectorSortNearest`, `[CLUSTER]` |
| Coordinate transform, vector resolution, mirror / invert | `TransVectorPoint` |
| Position modes (Home / Without / Relative / Center), end moves, rotary, dual-head | `[POSITION]`, `[ROTARY]`, `[DUALHEAD]` |

**Status (2026-12-19):** done: banding surface, header and footer, raster block, row RLE, every ordered dither screen (2×2–8×8 Dot/Bayer/Corner), error diffusion, B/W, 3D, Stamp with shoulder, pen-colour mapping, hairline capture with all four vector modes, mirror, the Home/Relative/Center positions and rotary. Not done: clustering, border, geometric thin lines as cuts (Enhance, Manual Color Fill, Without Home, Bottom Up and Invert followed in 0.3.0.36–38; dual head is out of scope: the user's machine has one head). Which done items are proven against GL358, and how, is in the README's feature table.

### Phase 4 — UI DLL (≈2–3 weeks)
- Port `plotui` to x64. Add CPSUI pages that match the GCC dialogs:
  - **Pen table:** 16 colours × power / speed / PPI / raster / vector / air.
  - **Job options:** DPI, mode, position, direction, vector mode, dithering, cluster, contrast, image tuning, field size, border.
  - **Stamp / 3D page.**
- `.MER` load/save (INI format, compatible with the original files). Read defaults and visibility flags from `GL358_MER.ini`, and language strings from `GL358MLNG.ini`.
- Private DEVMODE plus `DrvConvertDevMode` and `DrvDeviceCapabilities` (custom form for the 635 × 458 mm bed).
- **Rotary:** with Rotary Fixture on, set the page to 440 mm (`DEFAULT_X`) × round(π × diameter) as GL358's UI does (0x40db62; REBUILD_SCOPE §2 "Rotary fixture"). This is a hard requirement.
- Map every `mercury.ini` key to a control ([SETTINGS.md](SETTINGS.md) lists the GL358 control for each), and keep reading `mercury.ini` as a fallback until the pages cover everything.

### Phase 5 — Packaging and install (≈3–4 days)
- Install script (PowerShell) that:
  1. creates a self-signed code-signing cert and adds it to **LocalMachine\Root** and **LocalMachine\TrustedPublisher**;
  2. signs the catalog with `makecat` + `signtool`;
  3. runs `pnputil /add-driver`, `Add-PrinterDriver` and `Add-Printer -PortName LPT1:`.
- Uninstall script.
- No test-signing mode is needed because nothing runs in kernel mode.

### Phase 6 — Validation (≈1–2 weeks)
- **Automated:** print the test-job matrix through the new driver to `FILE:`, then byte-diff against the golden captures and preview-diff with `gccview`.
- **App matrix:** CorelDRAW (your version), Inkscape, Illustrator or Affinity, a PDF viewer, and a WPF/XPS-path app.
- **Hardware:** a graduated run on the laser: low power on scrap, then real jobs. **Not power 0:** the Mercury fires at what looks like full power when sent 0 % (found 2026-12-19); in our driver `Power=0` turns the pen off. Done 2026-12-19 at 10 % (TEST_PLAN §5).

**Total: about 10–14 weeks of focused work.** Phases 0–1 are the cheapest and remove most of the risk, so they come first.

## 4. Risks

| Risk | Mitigation |
|---|---|
| A malformed stream fires the laser at the wrong power or position | `gccview` lint gate; golden-capture diff; graduated hardware tests; clamp all values in the writer |
| The XPS print path (WPF/UWP apps) turns hairlines into fills, so vectors are lost | Document the supported apps; detect thin fills as a later improvement; CorelDRAW uses GDI directly |
| Unknown fields (`RS` bit, per-pen PPI, 3D level mapping) or row padding differ by firmware | Phase 0.3 captures; keep the fields configurable |
| Microsoft's v3 driver phase-out | Existing drivers keep installing and working; only Windows Protected Print Mode (opt-in) blocks them. Option A remains as a fallback, and the gcc/ layer can be reused there |
| Self-signed install friction | One script; documented steps |
| No parallel hardware on this PC | PCIe LPT card or USB printer-class adapter; confirm before Phase 6 |
| MSPLOT sample licence | Microsoft sample code for building drivers; fine for personal use. Check before any public redistribution |

## 5. Repository layout (as proposed; the actual layout is in the README)
```
src/plotter/      MSPLOT renderer (x64-ported)
src/plotter/gcc/  GCC laser layer (new code)
src/plotui/       UI DLL
src/lib/          shared MSPLOT lib (um)
src/plotgpc/      PCD compiler (only if we change GL358.PCD)
install/          INF, cat .cdf, install/uninstall .ps1
tools/gccview/    stream decoder/previewer/linter (Python)
tests/golden/     captures from the original driver
docs/             scope, this plan, function map
```
