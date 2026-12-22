# Open-GCCLaser

A 64-bit Windows printer driver for the **GCC Mercury LaserPro I** CO2 laser. It replaces GCC's
GL358 v3.58 driver, which is 32-bit only (Windows 2000/XP era). The same source also builds for 32-bit.

GL358 is a GDI plotter driver built on Microsoft's MSPLOT sample. This project therefore starts from
MSPLOT (MIT-licensed, `src/LICENSE-MSPLOT.txt`) and re-implements GCC's laser layer on top, matching
GL358's output byte for byte wherever it can be checked.

> **Not on the laser yet.** The driver prints to a file. Its output matches GL358's on every capture
> and side-by-side print made so far, but it hasn't driven the machine, and several options come only
> from GL358's code (see the table below). Don't send its files to the laser until
> [docs/TEST_PLAN.md](docs/TEST_PLAN.md) sections 0–3 pass. Then start with the Phase 6 steps there
> (power 0 first).

## Status

| Phase | What | Status |
|---|---|---|
| 0 | Decode the protocol from captures; decoder/linter | **Done** |
| 1 | Stock MSPLOT on 64-bit (and 32-bit) Windows | **Done** |
| 2 | Map GL358's functions onto the MSPLOT source | **Done**: [docs/function_map.md](docs/function_map.md) |
| 3 | Renderer: Mercury output | **Mostly done**: see below |
| 4 | Property pages: pen table and job options like GL358's dialogs | **Done**: GL358-style tabs plus the settings tree as "Advanced" (0.3.0.26; per-pen Ramp 0.3.0.27; pen colours 0.3.0.29) |
| 5 | Signed installer for Windows 10/11 x64 | Planned (test-signed packages work today) |
| 6 | Validation against GL358, then real cuts | Started: Windows 7 side-by-side prints |

Current test driver: **0.3.0.51**. The detailed history is in [docs/PROGRESS.md](docs/PROGRESS.md).

> **Safety:** the Mercury fires at what looks like full power when a pen is sent at 0 %. In our driver
> `Power=0` turns the pen off (nothing is sent with it); GL358 sends 0 to the machine as is.

### Renderer features

"Checked" says how a feature is known to match GL358: **capture** = our encoder rebuilds GL358's
captured file byte for byte; **print** = the same design through both drivers gave the same result;
**code** = taken from GL358's code only, still to be compared.

| Feature | Status | Checked |
|---|---|---|
| Job header, pens, pulse frequencies, acceleration runway, RLE rows both ways, head moves, cuts, job end | Done | capture (16 files) |
| Home / Without Home / Relative / Center start, mirror, Home X offset (25 mm = 491 dots at 500 DPI) | Done | capture + print; Without Home: byte-identical replay, laser ✓ |
| Bottom Up (rows sent bottom first) | Done | byte-identical replay of GL358's print, laser ✓ |
| B/W: Invert (level n² − level inside the drawn area; blank dots burn) | Done | 8×8 Dot: dot for dot on GL358's greystep, laser ✓; with error diffusion or Enhance: code |
| B/W: Enhance dithering (2×2 Bayer between levels, from GL358's code) | Done | 8×8 Dot: dot for dot on six bars of GL358's greystep, laser ✓; other sizes: code |
| Row cutting (first to last burned byte, 8-byte rows), row direction (nearer end) | Done | every row of 25 captures; 1a/1d replays byte-identical |
| B/W: 8×8 Dot dither, colour → grey weights, non-pen colours on pen 1 | Done | print (25/25 grey squares) |
| B/W: other screens (2×2–8×8; Dot, Bayer, Corner) | Done | 7×7 Dot: byte-identical replay; others: code |
| B/W: error diffusion (Floyd, Stucki, Jarvis) | Done | Floyd: byte-identical replay; others: code |
| 3D mode (grey → power level) | Done | capture (encoder); driver print not compared yet |
| Stamp mode with the shoulder ramp (GL358's rule, from its code) | Done | 4 captures + Win7 3b/3c prints, byte for byte |
| Rotary fixture (Y scale, offset, no park move; field width (440 mm) × π·d page like GL358) | Done | capture (3 files, encoder); CorelDRAW 3g: same rows and scale, X offset open; laser ✓ (0.3.0.39, 142.88 mm field on an 88.4 mm glass) |
| Hairlines as cuts on the nearest pen; pen Raster/Vector switches | Done | Windows 11 prints |
| Vector modes: Normal / All Raster / Vector Sorting / Optimization Sorting | Done | Normal: capture (several paths: 0.3.0.36, laser ✓); Vector / Optimization Sorting: GL358 captures follow our rules; All Raster (0.3.0.43: exact pen colours solid on their pen, other colours grey on pen 1, as GL358): captures; laser ✓ |
| Manual Color Fill (each fill colour solid on its nearest pen, one pass per pen) | Done (0.3.0.38) | capture (fill-color): driver byte-identical; pen rule from GL358's code; laser ✓ |
| Cluster (a pen's shapes closer than the distance burn as one block); one raster pass per pen | Done (0.3.0.41; Stamp 0.3.0.44) | captures (cluster-off, cluster-on10, fill-color): driver byte-identical; stamp-cluster: GL358 clusters Stamp jobs too; laser ✓ |
| Border | Left out | captures: no visible effect on the Mercury (B/W rows start 0.2 mm earlier; Stamp unchanged) |
| Scaling X / Y (Advance Setting, n/1000 bigger or smaller) | Done (0.3.0.42; sliders ±50 in 0.3.0.43) | rule from GL358's code, matches the scaling captures' position and size; laser ✓ (test 7) |
| Enhanced Vector, SmartCenter | Out of scope | hidden on the Mercury (GL358_MER.ini: SmartCenter `SHOW = 0`, no Enhanced Vector section); not on the user's GL358 Advance tab |
| Geometric thin lines as cuts | Not done | — |

The **rotary fixture is required** in the finished driver. Its job format is done, and the driver
reports the rotary page (field width, 440 mm by default, × π × diameter) itself when Rotary fixture is on.

## Using a test build

1. **Install**
   - **Windows 10/11 (64- or 32-bit):** extract `build\OpenGCCLaser-test-driver-win10-11.zip` and
     double-click `install.cmd` (it asks for administrator rights itself). Don't use right-click > Run
     as administrator if the folder name has parentheses, like a browser's `...win10-11(2)`: Windows
     then fails to start any .cmd file there. Double-click works, or rename the folder. It adds "Open-GCCLaser Mercury (file)" (asks
     for a file name when you print) and, if you pick a port from its list, "Open-GCCLaser Mercury
     (laser)". A USB-to-parallel cable shows up as `USB001` (`USB002`, …) once Windows has set it up
     as a USB printer port (not every cable works: see
     [Connecting the laser](#connecting-the-laser-usb-to-parallel-cables-serial-port)). Running it again updates the driver and keeps the printers. Undo with
     `uninstall.cmd`.
   - **Developer machine:** `install\make-package.ps1`, then `install\install-test.ps1` as
     administrator, adds printers that write files under `build\x64\` (undo: `install\uninstall-test.ps1`).
   - **Windows 7 (32- or 64-bit):** extract `build\OpenGCCLaser-test-driver-win7.zip` and run
     `install-win7.cmd` as administrator. It checks each step, restarts the spooler, and writes
     `install-log.txt` if something fails. Undo with `uninstall-win7.cmd`. Close CorelDRAW first.

   Both trust a local self-signed test certificate ("Open-GCCLaser Test Signing") on that machine. The
   scripts only touch `Open-GCCLaser…` printers and drivers, never GCC's own.
2. **Set the job up** in the printer's **Printing Preferences** (or **Properties** in the program's
   print dialog). The tabs follow GL358's dialogs: Option, Pens (16-pen list with Speed, Power,
   Raster, Vector, Ramp, and each pen's colour; power 0 shows as OFF), Advance, Raster (Black & White
   mode only), Stamp (Stamp mode only), Paper / Rotary. The **Advanced** tab has every setting in one tree; both change the
   same values. Set **Settings from** (Option tab or the tree) to "These settings" (changing any
   value does that). Every setting is described in
   [docs/SETTINGS.md](docs/SETTINGS.md), next to the matching GL358 control. `mercury.ini` in the
   driver folder is still used when "Settings from" says so. OK saves the laser settings as the
   printer's default even from a program's Print dialog, so they stick like GL358's (0.3.0.34).
   **File Function** on Option Setting saves and loads GL358's `.MER` settings files (0.3.0.35).
   0.3.0.36 adds Invert, Enhance, Bottom Up, Without Home and the rotary field width; 0.3.0.38 adds
   Manual Color Fill; 0.3.0.39 fixes the rotary field width, which 0.3.0.36–0.3.0.38 saved as 10 mm;
   0.3.0.41 adds Cluster and burns each pen as its own raster pass, as GL358 does; 0.3.0.42 adds Scaling; 0.3.0.43 makes it sliders (±50) and gives All Raster GL358's pen rule; 0.3.0.44 clusters Stamp jobs and drops the Auto Focus box; 0.3.0.45 gives the Stamp tab GL358's Adjusting bars; 0.3.0.48 shows the Raster tab only in B/W and the Stamp tab only in Stamp mode, as GL358, with short tab names so they stay on one line; 0.3.0.49 adds GL358's Paper Size and Unit to the Paper tab; 0.3.0.50 rounds 3D levels as GL358; 0.3.0.51 inverts inside each cluster's box when Cluster is on, as GL358.
3. **Print** to the Mercury printer from any program, on a 635 × 458 mm page.
4. **Check the file:** `python -I tools\gccview\gccview.py printout-mercury.prn --png preview.png`.

## Connecting the laser (USB-to-parallel cables, serial port)

The Mercury only has a parallel (Centronics CN36) port. A PC with a real LPT port works. Most laptops
need a USB-to-parallel cable, and not every cable can drive the Mercury.

| Cable | Chip | Result |
|---|---|---|
| UGREEN 10 ft USB to Parallel CN36 IEEE1284 | Prolific PL2305 (`VID_067B&PID_2305`) | **Does not work.** Windows 11 sees it (port `USB002`, "No Printer Attached"), but every job stops after 256 bytes and the laser never reacts. |
| TRENDnet TU-S9 USB-to-serial adapter + null modem cable, to the Mercury's **serial** port | Prolific PL2303, "USB-Serial Controller D" (`VID_067B&PID_2303`) | **Works** (57600 8N1, RTS/CTS); CorelDRAW jobs run through the print queue. |

No working USB-to-parallel cable is confirmed yet (the serial port below does work); we know of someone who got the Mercury going over USB, so one
exists. We'll list its model here once we have it.

The driver itself is fine on Windows 11: the laptop's print-to-file output is byte for byte the same
as GL358's. The failure is the cable's handshake with the laser, not the job data.

**Testing a cable** with `tools\lptdiag.exe` (in the Windows 10/11 zip). Laser on, at its ready
screen, scrap loaded, low power:

1. `lptdiag` lists the USB printer cables, the device ID (the Mercury sends none, which is normal)
   and the status lines (Paper Empty, Select, Fault).
2. `lptdiag watch 30` prints status changes while you switch the laser off and on; this shows the
   cable reads the laser's lines.
3. `lptdiag send C:\path\job.prn [n]` writes a job file straight to cable `n`, bypassing the print
   queue. "Sent all N bytes" with the panel reacting means the cable works; "STALLED: the cable took
   256 of N bytes" means it doesn't (the PL2305 above).
4. `lptdiag reset [n]` soft-resets the cable.

If a cable works, point "Open-GCCLaser Mercury (laser)" at its port (Printer properties > Ports).

**Serial (RS-232C) port.** The Mercury also takes jobs on its serial port (manual, "Serial
Transmission"), through a null modem cable; a laptop needs a USB-to-serial adapter. The panel's setup
menu sets the speed (9600, 19200, 38400 or 57600 baud; factory 57600) and 8 bits with no or even
parity (factory: no parity).

**Confirmed working (2026-12-20):** Windows 11 laptop → TRENDnet TU-S9 USB-to-serial adapter (Prolific PL2303, `VID_067B&PID_2303`) → null modem cable →
the Mercury's serial port, at **57600 baud, 8 bits, no parity, RTS/CTS flow control** (the installer's
default, `57600,n,8,1,p`). The laser drives CTS and DSR (both drop when it is switched off) and took
a whole job from `lptdiag comsend`. A CorelDRAW print through "Open-GCCLaser Mercury (laser)" on
that COM port, through the Windows print queue, ran on the laser too: Windows 11 drives the Mercury
end to end.

At 57600 baud about 5.6 KB go out per second: small vector jobs take seconds, a large raster job
minutes (the laser buffers up to 16 MB).

- `lptdiag com` lists the COM ports; `lptdiag com COM5 30` shows the handshake lines the laser drives
  (CTS, DSR, DCD) and any bytes it sends back.
- `lptdiag comsend COM5 C:\path\job.prn [baud] [8n|8e] [rts|dtr|xon|none]` sends a job (defaults
  57600 8n rts, the setting that works) and reports a stall.
- `install.cmd` lists the serial ports too. Choosing one sets the port to `57600,n,8,1,p` (RTS/CTS);
  for another flow control, install with `-Serial '57600,n,8,1,x'` (XON/XOFF) or `'57600,n,8,1'`
  (none). The setting lives in Printer properties > Ports > Configure Port.

If neither cable route works, a network print server with a parallel port or a desktop with a PCIe
parallel card are the fallbacks (untested).

## What we know about the protocol

The Mercury takes HP-GL/2 with PCL-style raster rows embedded. Everything here is verified against
real captures in `tests/golden/`. The full spec, with GL358's addresses, is
[docs/REBUILD_SCOPE.md](docs/REBUILD_SCOPE.md) §2.

- **Header:** `ESC%N<job>`, `IN;`, then `VS<speed>;FS<power>;` for all 16 pens (speed in 0.1 %, power
  in %), `RS65535;` (meaning unknown), `PI<ppi>;`, `IP0,0,2032,2032;SC0,<dpi>,0,<dpi>;` (1 unit =
  1 dot), then the start move (`PA` for Home, `PR` for Relative/Center).
- **Pulse frequencies** (`ESC*U…R`, `ESC*U…V`, `ESC*M…F`) come from pen 1's speed and the job PPI.
- **Raster:** `ESC%A` (1-bit) or `ESC%D` (8-bit power levels), compression mode 1: each row is a u16
  length, `(count, byte)` runs and `00 00`. Rows go both ways; right-to-left rows are stored reversed.
  Each row has a blank **acceleration runway** at both ends (3 to 24 mm, from pen 1's speed).
- **3D:** level = (2 × black %, capped at 199) × pen 1 power / 100. **Stamp:** full level, plus a
  shoulder ramp at every edge from Pitch and the 16-step Shoulder Level curve.
- **Cuts:** after `ESC%E;`, `SP<pen>;` then relative `PU`/`PD` moves in dots, ordered by the vector mode.
- **Job end:** Relative/Center return to the job origin. Home parks at the bed's right edge (+25 mm).
  Rotary jobs don't move. Then `PG;`.
- **Home X offset:** in Home jobs every X is page X + 25 mm.
- **Rotary:** `SC0,<dpi>,0,<diameter_um × dpi / 88973>`; the machine scales Y.
- **Not in the stream:** air assist (manual on this machine).
- **Still unknown:** why PPI 750 was sent as 700, and a custom shoulder curve. See [docs/TEST_PLAN.md](docs/TEST_PLAN.md) §4.

## Building

Needs Visual Studio 2022 Build Tools (MSVC v143) and Windows SDK 10.0.22621. No WDK.

```powershell
.\build.cmd            # release, x64
.\build.cmd x86        # 32-bit
.\build.cmd debug
& .\tools\merctest\run.ps1    # encoder against every capture: all must say MATCH
```

Output goes to `build\<arch>\<config>\`: `oglplot.dll` (render), `oglplui.dll` (UI), `plotgpc.exe`
(PCD compiler), `merctest.exe`, `gditest.exe`. Read [docs/DEVELOPMENT.md](docs/DEVELOPMENT.md) before
changing code. It covers the architecture, how to check a change, packaging, reading GL358, and the
known traps.

## Tools

| Tool | Use |
|---|---|
| `tools/gccview/gccview.py FILE.prn [--png OUT] [--dump]` | Decode, lint (machine limits) and preview a Mercury print file. |
| `tools/merctest/run.ps1` | Rebuild every golden capture with the C encoder and compare byte for byte, plus the stamp-shoulder checks. |
| `tools/merctest/mercref.py CAPTURE.prn` / `--spec` | The Python reference encoder: re-encode a capture, or print its job spec. |
| `gditest.exe "<printer>" [out.prn] [basic\|box\|hair\|grey] [page=bed\|default\|none]` | Print a GDI test design to a printer or file. The Windows 7 zip includes the 32-bit build. |
| `tools/gditest/greystep.py OURS.prn [GL358.prn]` | Measure the dither level of each square of a grey-step print. |
| `tools/gditest/greystep.svg` | The grey-step design for printing from CorelDRAW. |
| `build\x64\release\uitest.exe "<printer>" set\|prefs\|check\|restore` | Drive the Mercury's Printing Preferences tabs with window messages: set test values and save them as the user's default (`prefs`: through Printing Preferences itself, tabs only), check they show after a reopen, put the old default back. |
| `tools/lptdiag/lptdiag.c` → `lptdiag.exe [watch\|send FILE\|reset\|com [COMn]\|comsend COMn FILE]` | Test a USB-to-parallel cable (device ID, status lines, raw send with stall detection) or the serial port (handshake lines, send with a chosen flow control). See [Connecting the laser](#connecting-the-laser-usb-to-parallel-cables-serial-port). |
| `build\x64\release\mertest.exe X.MER [OUT.MER]` | Load a GL358 settings file, list what isn't applied, save it again and check it reads back the same. |
| `tools/re/funcmap.py`, `xref.py`, `dialogs.py`, `screens.py` | Read GL358's DLLs: function map, cross-references, dialogs, dither tables. |

## Documentation

| Doc | What's in it |
|---|---|
| [docs/SETTINGS.md](docs/SETTINGS.md) | Every `mercury.ini` setting, its GL358 equivalent and how well it's checked. |
| [docs/TEST_PLAN.md](docs/TEST_PLAN.md) | Prints still to make, the open questions, and the first-laser-run steps. |
| [docs/LASER_TEST.md](docs/LASER_TEST.md) | Laser test pack for 0.3.0.36–0.3.0.43: small designs, what to look for, and the results. |
| [docs/DEVELOPMENT.md](docs/DEVELOPMENT.md) | Architecture, build/test/package workflow, reading GL358, ground rules, known traps. |
| [docs/PROGRESS.md](docs/PROGRESS.md) | What was found when, with the evidence. |
| [docs/REBUILD_SCOPE.md](docs/REBUILD_SCOPE.md) | GL358 analysis; §2 is the wire protocol and GL358's rendering rules. |
| [docs/OPTION_B_NATIVE_DRIVER_PLAN.md](docs/OPTION_B_NATIVE_DRIVER_PLAN.md) | The phase plan for this driver. |
| [docs/function_map.md](docs/function_map.md), `docs/re/` | GL358's functions mapped to MSPLOT; its dialogs control by control. |

## Layout

```
src/plotter/   MSPLOT render DLL; mercury.c is the Mercury render path
src/gcc/       merc.c: the Mercury stream encoder (no Windows dependencies)
src/plotui/    MSPLOT UI DLL; mercui.c is the Mercury settings tree, merctabs.c/.rc the GL358-style tabs
src/lib, inc   shared MSPLOT code
src/plotgpc/   PCD compiler; src/mini/ holds the PCD sources (mercury/ = the laser)
install/       INF, mercury.ini, packaging and install scripts
tests/         golden captures from GL358, rotary captures, Phase 1 and 3 outputs
tools/         decoder, encoder tests, test prints, reverse-engineering helpers
docs/          see above
```

GCC's original driver files aren't in this repo and must not be added. Numbers and rules worked out from
them are documented with the address they came from.
