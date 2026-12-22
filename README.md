# Open-GCCLaser

A 64-bit Windows printer driver for the **GCC Mercury LaserPro I** CO2 laser. It replaces GCC's
GL358 v3.58 driver, which is 32-bit only (Windows 2000/XP era). The same source also builds for 32-bit.

GL358 is a GDI plotter driver built on Microsoft's MSPLOT sample. This project therefore starts from
MSPLOT (MIT-licensed, `src/LICENSE-MSPLOT.txt`) and re-implements GCC's laser layer on top, matching
GL358's output byte for byte wherever it can be checked.

> Not affiliated with or endorsed by GCC (Great Computer Corp.). GCC, LaserPro and Mercury are GCC's
> trademarks, used here only to say which machine this driver works with.

**Status:** in daily use on a Mercury from Windows 11, over the serial port (see
[Connecting the laser](#connecting-the-laser)). Every mode and option on GL358's Mercury tabs is
built, and its output matches GL358's in every capture and side-by-side print made
([docs/TEST_PLAN.md](docs/TEST_PLAN.md)). The builds are test-signed; there is no release installer yet.

Current release: **1.0.0** (driver version 1.0.0.0, the same code as test build 0.3.0.52), on the [Releases](https://github.com/nreed97/Open-GCCLaser/releases) page. What changed in each build is in [docs/PROGRESS.md](docs/PROGRESS.md).

> **Safety:** the Mercury fires at what looks like full power when a pen is sent at 0 %. In our driver
> `Power=0` turns the pen off (nothing is sent with it); GL358 sends 0 to the machine as is.

## Renderer features

"Checked" says how a feature is known to match GL358: **capture** = our encoder rebuilds GL358's
captured file byte for byte; **print** = the same design through both drivers gave the same result;
**code** = taken from GL358's code only, still to be compared.

| Feature | Status | Checked |
|---|---|---|
| Job header, pens, pulse frequencies, acceleration runway, RLE rows both ways, head moves, cuts, job end | Done | capture (16 files) |
| Home / Without Home / Relative / Center start, mirror, Home X offset (25 mm = 491 dots at 500 DPI) | Done | capture + print (250, 500, 1000 DPI); Without Home: byte-identical replay, laser ✓ |
| Bottom Up (rows sent bottom first) | Done | byte-identical replay of GL358's print, laser ✓ |
| B/W: Invert (the grey inverted, 255 − v, then halftoned as usual, inside the drawn area or inside each cluster's box with Cluster on; blank dots burn) | Done (levels fixed in 0.3.0.52) | 8×8 Dot: every level of GL358's Dec 20 greystep print and of its Dec 21 cluster strip; Invert + Cluster: byte-identical to GL358's file (0.3.0.52); laser ✓; with error diffusion or Enhance: code |
| B/W: Enhance dithering (2×2 Bayer between levels, from GL358's code) | Done | 8×8 Dot: dot for dot on six bars of GL358's greystep, laser ✓; other sizes: code |
| Row cutting (first to last burned byte, 8-byte rows), row direction (nearer end) | Done | every row of 25 captures; 1a/1d replays byte-identical |
| B/W: 8×8 Dot dither, colour → grey weights, non-pen colours on pen 1 | Done | print (25/25 grey squares) |
| B/W: other screens (2×2–8×8; Dot, Bayer, Corner) | Done | 7×7 Dot: byte-identical replay; others: code |
| B/W: error diffusion (Floyd, Stucki, Jarvis) | Done | Floyd: byte-identical replay; others: code |
| 3D mode (grey → nearest of 200 power levels × pen power) | Done | capture; print: 20 grey bars byte-identical to GL358's at 500 DPI (0.3.0.50) |
| Stamp mode: shoulder ramp, GL358's Adjusting bars (Curve, Length) | Done | 4 captures + prints, byte for byte; bars: every pixel on GL358's level |
| Rotary fixture (Y scale, offset, no park move; field width (440 mm) × π·d page like GL358) | Done | capture (3 files); print: same rows and scale (≤ 1 dot page scaling difference, accepted); laser ✓ (142.88 mm field on an 88.4 mm glass) |
| Hairlines as cuts on the nearest pen; pen Raster/Vector switches | Done | Windows 11 prints |
| Vector modes: Normal / All Raster / Vector Sorting / Optimization Sorting | Done | Normal: capture (several paths: 0.3.0.36, laser ✓); Vector / Optimization Sorting: GL358 captures follow our rules; All Raster (0.3.0.43: exact pen colours solid on their pen, other colours grey on pen 1, as GL358): captures; laser ✓ |
| Manual Color Fill (each fill colour solid on its nearest pen, one pass per pen) | Done (0.3.0.38) | capture (fill-color): driver byte-identical; pen rule from GL358's code; laser ✓ |
| Cluster (a pen's shapes closer than the distance burn as one block); one raster pass per pen | Done | captures: byte-identical; prints in Stamp, 3D and error diffusion: same blocks; laser ✓ |
| Border | Left out | captures: no visible effect on the Mercury (B/W rows start 0.2 mm earlier; Stamp unchanged) |
| Scaling X / Y (Advance Setting, n/1000 bigger or smaller) | Done (0.3.0.42; sliders ±50 in 0.3.0.43) | rule from GL358's code, matches the scaling captures' position and size; laser ✓ (test 7) |
| Enhanced Vector, SmartCenter | Out of scope | hidden on the Mercury (GL358_MER.ini: SmartCenter `SHOW = 0`, no Enhanced Vector section); not on the user's GL358 Advance tab |
| Paper Size X / Y, Unit; Image Tuning | Done (0.3.0.49); Image Tuning left out | Image Tuning: GL358's jobs at −20, 0, +20 are byte-identical |
| Thin outlines that aren't Hairline (e.g. 0.1 mm) | Engraved, not cut | GL358's code cuts every stroke Windows hands its stroke handler; a print will show whether that includes these ([TEST_PLAN.md](docs/TEST_PLAN.md)) |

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
     [Connecting the laser](#connecting-the-laser)). Running it again updates the driver and keeps the printers. Undo with
     `uninstall.cmd`.
   - **Developer machine:** `install\make-package.ps1`, then `install\install-test.ps1` as
     administrator, adds printers that write files under `build\x64\` (undo: `install\uninstall-test.ps1`).
   - **Windows 7 (32- or 64-bit):** extract `build\OpenGCCLaser-test-driver-win7.zip` and run
     `install-win7.cmd` as administrator. It checks each step, restarts the spooler, and writes
     `install-log.txt` if something fails. Undo with `uninstall-win7.cmd`. Close CorelDRAW first.

   Both trust a local self-signed test certificate ("Open-GCCLaser Test Signing") on that machine. The
   scripts only touch `Open-GCCLaser…` printers and drivers, never GCC's own.

   **About the certificate:** Windows only installs signed printer drivers, and a commercial
   code-signing certificate isn't worth it for a hobby driver, so the package is signed with the
   project's own certificate. The installer adds its public part (`OpenGCCLaserTest.cer`) to the PC's
   Trusted Root and Trusted Publishers stores. It is limited to code signing (it can't vouch for
   websites), expires in 2031, and its private key stays with the maintainer. Installing it means
   trusting code signed with that key; `uninstall.cmd` removes it again.
2. **Set the job up** in the printer's **Printing Preferences** (or **Properties** in the program's
   print dialog). The tabs follow GL358's dialogs: Option, Pens (16-pen list with Speed, Power,
   Raster, Vector, Ramp, and each pen's colour; power 0 shows as OFF), Advance, Raster (Black & White
   mode only), Stamp (Stamp mode only), Paper / Rotary. The **Advanced** tab has every setting in one tree; both change the
   same values. Set **Settings from** (Option tab or the tree) to "These settings" (changing any
   value does that). Every setting is described in
   [docs/SETTINGS.md](docs/SETTINGS.md), next to the matching GL358 control. `mercury.ini` in the
   driver folder is still used when "Settings from" says so. OK saves the laser settings as the
   printer's default even from a program's Print dialog, so they stick like GL358's.
   **File Function** on the Option tab saves and loads GL358's `.MER` settings files.
3. **Print** to the Mercury printer from any program, on a 635 × 458 mm page.
4. **Check the file:** `python -I tools\gccview\gccview.py printout-mercury.prn --png preview.png`.

## Connecting the laser

**The setup in daily use:** Windows 11 laptop → **TRENDnet TU-S9** USB-to-serial adapter →
**null modem** serial cable → the Mercury's **serial (RS-232C)** port, at 57600 baud, 8 bits, no parity,
RTS/CTS flow control (the laser's factory setting and the installer's default). In `install.cmd`, pick
the adapter's COM port; "Open-GCCLaser Mercury (laser)" then prints to it through the normal Windows
print queue. A large raster job takes a few minutes at 57600 baud. Details and checks are below.

The Mercury's other input is a parallel (Centronics CN36) port. A PC with a real LPT port works with
it. A USB-to-parallel cable has to be one that can drive the Mercury, and the one tried so far can't:

| Cable | Chip | Result |
|---|---|---|
| UGREEN 10 ft USB to Parallel CN36 IEEE1284 | Prolific PL2305 (`VID_067B&PID_2305`) | **Does not work.** Windows 11 sees it (port `USB002`, "No Printer Attached"), but every job stops after 256 bytes and the laser never reacts. |
| TRENDnet TU-S9 USB-to-serial adapter + null modem cable, to the Mercury's **serial** port | Prolific PL2303, "USB-Serial Controller D" (`VID_067B&PID_2303`) | **Works** (57600 8N1, RTS/CTS); CorelDRAW jobs run through the print queue. |

No working USB-to-parallel cable is confirmed yet; someone is known to have run the Mercury over USB, so
one exists. Use the serial port unless you have a real LPT port.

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
  in %), `RS<mask>;` (each pen's Ramp box, all on = 65535), `PI<ppi>;`, `IP0,0,2032,2032;SC0,<dpi>,0,<dpi>;` (1 unit =
  1 dot), then the start move (`PA` for Home, `PR` for Relative/Center).
- **Pulse frequencies** (`ESC*U…R`, `ESC*U…V`, `ESC*M…F`) come from pen 1's speed and the job PPI.
- **Raster:** `ESC%A` (1-bit) or `ESC%D` (8-bit power levels), compression mode 1: each row is a u16
  length, `(count, byte)` runs and `00 00`. Rows go both ways; right-to-left rows are stored reversed.
  Each row has a blank **acceleration runway** at both ends (3 to 24 mm, from pen 1's speed).
- **3D:** level = the nearest of 200 levels (0..199) to the grey's darkness × pen 1 power / 100.
  **Stamp:** full level, plus a shoulder ramp at every edge from Pitch and the 16-step Shoulder Level curve.
- **Cuts:** after `ESC%E;`, `SP<pen>;` then relative `PU`/`PD` moves in dots, ordered by the vector mode.
- **Job end:** Relative/Center return to the job origin. Home parks at the bed's right edge (+25 mm).
  Rotary jobs don't move. Then `PG;`.
- **Home X offset:** in Home jobs every X is page X + 25 mm.
- **Rotary:** `SC0,<dpi>,0,<diameter_um × dpi / 88973>`; the machine scales Y.
- **Not in the stream:** air assist (manual on this machine).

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
| `tools/lptdiag/lptdiag.c` → `lptdiag.exe [watch\|send FILE\|reset\|com [COMn]\|comsend COMn FILE]` | Test a USB-to-parallel cable (device ID, status lines, raw send with stall detection) or the serial port (handshake lines, send with a chosen flow control). See [Connecting the laser](#connecting-the-laser). |
| `build\x64\release\mertest.exe X.MER [OUT.MER]` | Load a GL358 settings file, list what isn't applied, save it again and check it reads back the same. |
| `tools/re/funcmap.py`, `xref.py`, `dialogs.py`, `screens.py` | Read GL358's DLLs: function map, cross-references, dialogs, dither tables. |

## Documentation

| Doc | What's in it |
|---|---|
| [docs/SETTINGS.md](docs/SETTINGS.md) | Every `mercury.ini` setting, its GL358 equivalent and how well it's checked. |
| [docs/TEST_PLAN.md](docs/TEST_PLAN.md) | What has been checked against GL358 and how, and what's still open. |
| [docs/LASER_TEST.md](docs/LASER_TEST.md) | Laser test pack: small designs to burn, what to look for, and the results. |
| [docs/DEVELOPMENT.md](docs/DEVELOPMENT.md) | Architecture, build/test/package workflow, reading GL358, ground rules, known traps. |
| [docs/PROGRESS.md](docs/PROGRESS.md) | What was found when, with the evidence. |
| [docs/REBUILD_SCOPE.md](docs/REBUILD_SCOPE.md) | GL358 analysis; §2 is the wire protocol and GL358's rendering rules. |
| [docs/function_map.md](docs/function_map.md), `docs/re/` | GL358's functions mapped to MSPLOT; its dialogs control by control. |

## Layout

```
src/plotter/   MSPLOT render DLL; mercury.c is the Mercury render path
src/gcc/       merc.c: the Mercury stream encoder (no Windows dependencies)
src/plotui/    MSPLOT UI DLL; mercui.c is the Mercury settings tree, merctabs.c/.rc the GL358-style tabs
src/lib, inc   shared MSPLOT code
src/plotgpc/   PCD compiler; src/mini/ holds the PCD sources (mercury/ = the laser)
install/       INF, mercury.ini, packaging and install scripts
tests/         golden captures from GL358, rotary captures, Windows 7 side-by-side prints
tools/         decoder, encoder tests, test prints, reverse-engineering helpers
docs/          see above
```

GCC's original driver files aren't in this repo and must not be added. Numbers and rules worked out from
them are documented with the address they came from.

## License

MIT: see [LICENSE](LICENSE). [NOTICE.md](NOTICE.md) lists what that doesn't cover: the MSPLOT sample
(Microsoft, its own MIT license), the material derived from GCC's GL358 driver (its dither tables, GL358
print captures and analysis notes), and GCC's trademarks.
