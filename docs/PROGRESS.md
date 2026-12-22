# Progress log

What was done and found, in order, with the evidence for each finding. The README has the current
summary; this file keeps the detail. Dates are 2026. Protocol and rendering rules are written up in
full in [REBUILD_SCOPE.md](REBUILD_SCOPE.md) §2.

## Phase 0: protocol (Oct–Dec)

- Static analysis of GL358 v3.58 (Oct 29) showed it's Microsoft's MSPLOT plotter sample with GCC's
  additions: [REBUILD_SCOPE.md](REBUILD_SCOPE.md).
- The owner's captures from the original driver (`tests/golden/`, Dec 18) proved the Mercury stream
  is HP-GL/2 with RLE raster rows embedded. The `ESC!` pen-table header in the code belongs to the
  Explorer machines, not the Mercury. `tools/gccview/gccview.py` decodes, lints and previews the
  stream.
- Machine facts from the owner: air assist is a manual compressor plug, not part of the stream.
  `VS` = speed in 0.1 %, `FS` = power in %.

## Phase 1: MSPLOT on 64-bit Windows (Dec)

- Builds with VS 2022 Build Tools + Windows SDK only (no WDK), with no warnings, for x64 and x86.
- 64-bit fixes in the MSPLOT source: SEH keywords in `cachegpc.c`, pointer arithmetic in `plotgpc.c`
  (the PCD compiler now produces byte-identical `.pcd` files on x64 and x86).
- **Windows 11 x64:** installs test-signed without test-signing mode. A GDI test page prints correct
  HP-GL/2 vectors, fills and RTL raster (capture removed Dec 21; in the git history).
- **Windows 7 32-bit with CorelDRAW:** installs with `install-win7.cmd`. CorelDRAW prints outlines,
  fills and text through the driver (capture removed Dec 21; in the git history). Designs outside
  the page are clipped, so the laser driver needs forms matching the bed.

## Phase 2: function map (Dec)

[function_map.md](function_map.md) and `docs/re/`: every function in both GL358 DLLs, with its
MSPLOT match, the PDEV callback slots for the Mercury path, and the 8 GCC dialogs control by control.

## Phase 3: renderer (Dec)

### Encoder

`src/gcc/merc.c` writes the Mercury stream: header, frequencies, runway, RLE rows both ways, head
moves, vectors and the end move. Rebuilding every golden capture from its decoded content gives
**byte-identical output for all 16 captures**, on x64 and x86 (`tools\merctest\run.ps1`). The Python
reference `tools/merctest/mercref.py` holds the same rules.

### Driver integration and first prints

- A new "Open-GCCLaser GCC Mercury LaserPro I" model (`src/mini/mercury/mercury.pcd`, bed
  635 × 458 mm, no margins) switches the renderer to `src/plotter/mercury.c`. GDI draws each page into
  a banded 24-bit surface at the job DPI, the hooks record each object's bounds, hairlines become
  cuts, and each band is turned into rows for `merc.c`.
- **First real prints on Windows 11 (Dec 18):** `tools/gditest` drew test designs through the installed
  driver. gccview decodes all three outputs with no lint errors. A 20 × 10 mm box gives exactly 197
  rows at y = 10.0 mm, fills and text come out as raster, red and blue hairlines as cuts on pens 2 and
  5, and the job name comes through (those early outputs were removed Dec 21).
- Bring-up bugs fixed:
  - MSPLOT overwrites the PCD's device name with the INF model name, so the model is recognised by
    its data file (`MERCURY.PCD`).
  - GDI doesn't call DrvSendPage reliably for a banded surface, so the page is flushed after the last
    band.
  - The spooler resets the DC before each page, so the job name is carried across ResetDC.
- **Row direction rule:** every row inside an object's bounds uses up a direction even when it's blank
  and skipped; rows outside every object don't (PMAG.prn against the 5 × 1.5 captures).

### Side-by-side with GL358 on Windows 7 (Dec 18)

The same CorelDRAW design on the same 635 × 458 mm page through both drivers
(`tests/phase3/win7-compare/`). The header, frequencies, runway, all 3293 rows (y, count, direction)
and the ink size matched. Differences found:

- GL358 adds **25 mm to X in Home mode**, which also explains its park point. Fixed: the start point
  and every row's left edge now match.
- GL358 pads **1-bit rows to a multiple of 32 dots**. Fixed, though GL358 sometimes adds one more
  32-dot block (blank travel only, not yet predictable). *Superseded Dec 19: rows are cut to their
  burned bytes and padded to 8-byte rows; see below.*
- GL358 **dithers** CorelDRAW's black outline (2 of every 8 dots dropped), because its CMYK black
  isn't pure RGB black. Ours burned it solid, which led to the dithering work below.

### Dithering (Dec 18)

- GL358's default is an ordered dither on an 8 × 8 "Dot" screen, a dot that grows from the cell
  centre over 64 levels. Level = darkness × 1000 / 3984 (0..64), shifted by Contrast. The screen is
  anchored to the page: cell = ((x + 1) mod 8, y mod 8). *(Dec 19: x mod 8; the +1 made up for a
  Home offset one dot too large.)*
- The screen and phase reproduce every dot of GL358's outline in the Windows 7 capture (64 of 64). On
  Windows 11 a 50 % grey box prints at 48.6 % coverage (level 31), with every dot where the screen puts
  it.
- **Grey-step test:** `gditest … grey` and `tools/gditest/greystep.svg` (for CorelDRAW) print 25
  squares (greys 5–95 % and six muted colours). `greystep.py` reads each square's level. GL358 can't
  be driven by gditest: on Windows 7 it crashes the spooler inside `msvcrt.dll` (only GL358's DLLs use
  it) with every page setting tried.
- From the Windows 7 grey-step print (`tests/phase3/win7-grey/`): darkness = 255 − (31 R + 59 G +
  10 B) / 100 reproduces all 25 squares. (31/60/9 and 32/59/9 fit too.) CorelDRAW sends 50 % grey as
  127 to both drivers. Fills whose colour isn't exactly a pen colour go to **pen 1**, as in GL358.
- **Confirmed with driver 0.3.0.9:** the same CorelDRAW document through our driver matches GL358 on
  all 25 squares, all on pen 1 (`ogl-corel-grey-0309.prn`).

### Rotary fixture (Dec 18, driver 0.3.0.10)

The owner requires rotary support in the finished driver. Three GL358 captures (50 mm, 75 mm, 75 mm
with a 10 mm offset; `tests/rotary/`) plus GL358's code give the rule:

- `SC0,<dpi>,0,<diameter_um × dpi / 88973>` (280 for 50 mm, 421 for 75 mm at 500 DPI), with the design
  still in plain dots;
- the rotary Offset replaces the 25 mm Home X offset;
- no park move at the end;
- GL358's UI sets the page to 440 mm × π × diameter.

Both encoders rebuild all three captures byte for byte. The page size was set by hand at that point.

### Stamp shoulder (Dec 18, driver 0.3.0.11)

The ramp on every stamp edge is floor(pitch in dots) − 1 dots wide, measured as chessboard distance
(so top, bottom and corners too), with levels from the 16-step Shoulder Level curve. Starting from rows
flattened to full power, the C code rebuilds all four stamp captures byte for byte.

### From GL358's code, not yet compared with its output (Dec 18, driver 0.3.0.12)

These follow GL358's code exactly but have no capture or print behind them yet. The checks are in
[TEST_PLAN.md](TEST_PLAN.md).

- **Vector modes.** Normal now keeps drawing order within a pen; before, qsort could reorder it.
  All Raster, Vector Sorting (inside-first) and Optimization Sorting (greedy nearest, with GL358's
  reversal rule) are added.
- **All dither screens:** 2×2 to 8×8 in Dot, Bayer and Corner, from GL358's tables (one 64-bit mask per
  level, since three tables aren't nested) with its level divisor for each size. 10×10 exists in the
  DLL but runs past its data section, and the UI doesn't offer it.
- **Error diffusion:** Floyd, Stucki and Jarvis with GL358's signed-byte error rows and truncation.
  (Since 0.3.0.13 the pass covers the whole drawn area, as GL358's does; see below.)

### Row cutting, error diffusion and rotary page, matched to GL358 (Dec 19, driver 0.3.0.13)

The first CorelDRAW comparison on Windows 7 (★ tests, [TEST_PLAN.md](TEST_PLAN.md)) found 2a, 2b and
3g already identical. Its other differences came down to three rules, now read from GL358's code
and checked against its prints:

- **Rows** are cut to the bytes from the first to the last one with a dot (on a byte grid from the
  drawn area's left edge), plus a runway each side, padded so the whole row is a multiple of 8 bytes.
  Each row starts at the end nearer the head. This replaces the "32-dot rows" rule and explains the
  "extra 32-dot block". It fits every row of all 25 GL358 captures.
- **Error diffusion** runs once per page over the whole drawn area, blank rows included, with x counted
  from the area's left edge (the driver now stores darkness while banding and diffuses at the end of
  the page). Colour → grey is now rounded.
- **Rotary:** with `[Rotary] Enable=1` the driver reports GL358's rotary page (440 mm × π × diameter)
  whatever paper the application asked for.

Check: replaying the exact pixels CorelDRAW gave GL358 for 1a (Floyd) and 1d (7×7 Dot) into the new
driver gives files **byte-identical** to GL358's. The rotary page was checked on Windows 11
(8661 × 3091 dots at 500 DPI).

Still different: in every CorelDRAW print our job sits 1 dot right of GL358's (CorelDRAW places the
page differently on the two devices; `testrun caps` collects the page geometry to find out why), and
the stamp shoulder at 500 DPI.

### Home offset is 491 dots, not 492 (Dec 19, driver 0.3.0.15)

`position.pdf` (a square at exactly 20, 20 mm) showed CorelDRAW draws the same pixels on both drivers
(square at 393, 392); GL358 writes it at file x 884, so its Home offset is 491 dots at 500 DPI. Our
dither phase had an x + 1 that made up for the extra dot; both are corrected. With the true pixel
positions, the 1a and 1d replays are again byte-identical to GL358's files, and the position print
differs only by the start `PA` that this fixes. Defaulting to the bed paper (0.3.0.14) fixed
CorelDRAW's "doesn't fit" on a fresh install.

### Second CorelDRAW round: stamp rule from the code, exact fill bounds (Dec 19, driver 0.3.0.18)

Reprints of 1a, 1d, 3b, 3c and 3g with 0.3.0.15 on Windows 7:

- **1d** (7×7 Dot dither): byte-identical to GL358's file.
- **1a** (Floyd): 927 of 1.1 million dots differed, all at the right edge of the one square that touches
  the drawn area's right edge. A filled shape's recorded bounds were one column too wide, because GDI
  reports a path's right edge one FIX unit past the edge. Fixed; replaying the squares as filled
  polygons (the way CorelDRAW draws them) is now byte-identical to GL358's 1a.
- **3b, 3c** (stamp, 0.3 and 1.0 mm): GL358's shoulder is `curve[d × 14 / P + 1]` with P the pitch in
  whole dots (read from its code). Flattening GL358's own 3b and 3c files and re-applying our new rule
  gives them back byte for byte, as do the four 250 DPI captures.
- **3g** (rotary): rows, vectors, Y and `SC` match; X is 473.x dots apart and the design is offset by a
  fraction of a dot, so CorelDRAW maps its page onto GL358's rotary device differently. `testrun caps`
  now also reads each printer's saved preferences, to see GL358's page with its Rotary box ticked.
- A printer added before 0.3.0.14 keeps Letter as its saved paper (a new default doesn't change an
  existing printer): set Paper to the Mercury bed once in Printing Preferences.

### Byte-identical in CorelDRAW (Dec 19, driver 0.3.0.19)

With 0.3.0.18 on Windows 7, CorelDRAW's 1a (Floyd), 3b and 3c (stamp) jobs are byte-identical to
GL358's, as 1d (7×7 Dot dither) already was. `testrun caps` showed GL358 keeps reporting the bed with
its Rotary box ticked, so 0.3.0.19 did the same, but CorelDRAW then stretched its rotary page onto the
bed: in a real job GL358 does report the rotary page. 0.3.0.20 reports it again (`[Rotary] Page=0` for the bed).

### Home X origin from GL358's profile (Dec 19, driver 0.3.0.21)

GL358's start X is `x + [+0x1be4] + [+0x1bd0] − 1`: `+0x1bd0` = `[MACHINE] LEN_MAX` (24 mm, 472 dots at
500 DPI) and `+0x1be4` = `[MACHINE] OFFSET` (1 mm, 19 dots), or the rotary Offset (0) with the rotary
fixture. That's 491 in Home (position.pdf) and 472 with the rotary (3g: GL358 473 dots right of ours,
one of them CorelDRAW's placement). The driver now uses the two parts; `HomeOffsetX` is gone.

### Page size in dots as GL358 rounds it (Dec 19, driver 0.3.0.23)

GL358's printable size is the exact size rounded down (its bed: 12500 × 9015 dots, physical 9016);
MSPLOT truncated to 0.1 mm first and rounded (9016, and 3091 for the 157.08 mm rotary page where GL358
has 3092). The rotary page itself (GL358_MERUI.dll 0x40dbf7: diameter × 3.1416, rounded to µm) was
already the same. The 3g sub-dot difference stayed (design ~0.05 % larger on ours, left and top edges one dot
out): accepted as a known cosmetic difference, rotary only.

### First jobs on the laser (Dec 19, driver 0.3.0.24)

`lasertest.pdf` (removed Dec 21) printed to file through both drivers gave identical files, and the job ran on the laser at
10 % from our driver and from GL358. Safety finding: the Mercury fires at what looks like full power when a
pen is sent at 0 % (GL358 sends it as is). Our driver now treats `Power=0` as pen off.

### Settings tree in Printing Preferences (Dec 19, driver 0.3.0.25)

- Every `mercury.ini` setting except the pen colours and the park point is now an item in the
  Printing Preferences tree ("Mercury laser": Job, Raster, Stamp with the shoulder curve, Rotary
  fixture, Machine origin, Pens 1–16). The Mercury gets one tree-only page.
- The values live in the private DEVMODE (`PLOTDEVMODE.merc`, `src/inc/mercset.h`; private version 2),
  so they are saved with Printing Preferences and travel with each job. A devmode without them uses
  `mercury.ini` as before. Defaults, `mercury.ini` reading and range checks are shared by both DLLs
  (`src/lib/mercset.c`).
- Checked on Windows 11: old devmodes still give `mercury.ini` output (1a/1d replays byte-identical to
  0.3.0.23); a devmode with DPI 250 and pen 1 at speed 123 / power 37 gives `VS123;FS37` at 250 DPI; pen 1
  at power 0 sends nothing. The dialog itself still needs a look on screen.

### GL358-style tabs (Dec 19, driver 0.3.0.26)

- Printing Preferences now opens on six tabs laid out after GL358's dialogs (our own templates from the
  control lists in `docs/re/GL358_MERUI.dialogs.md`): Option Setting, Pen Setting, Advance Setting,
  Raster Setting, Stamp Parameter, Paper / Rotary. The settings tree is the seventh tab, "Advanced".
- One copy of the settings: the tree's items. A tab reads them when it comes to the front and writes
  each change back (`MercUIGet` / `MercUIPut` in `mercui.c`); the tree redraws changed items on
  `CPSUICB_REASON_SETACTIVE`. OK on a tab calls `CPSFUNC_DO_APPLY_CPSUI`, so the settings are saved even
  if the Advanced tab was never opened.
- Pen tab: power 0 shows as "0 (OFF)" in the list and "0 = OFF" by the bar. Blow and Auto Focus are
  greyed (job format unconfirmed). Contrast bar −50 … +50 → setting −255 … 255 (our scale).
- Checked on Windows 11 with `tools/uitest` (drives the real dialog through DocumentProperties): tab
  edits (DPI 250, Mirror, pen 1 speed 12.3 % / power 37 %, pen 2 power 0, contrast +10) show in the
  tree, come back in the devmode after OK, show again on reopen, and a print-to-file job from that
  default gives `VS123;FS37;`, `FS0` for pen 2 and `SC0,250`. Tree-to-tab sync (an edit in the tree
  showing on a tab) is by code only; it wasn't driven by the test. Not yet looked at on screen.

### Per-pen Ramp (Dec 19, driver 0.3.0.27)

- GL358's third Pen Setting box (its Blow control, ID 1071) is labelled **Ramp** on the Mercury, and
  `RS` is its 16-bit per-pen mask (bit *i* = pen *i*+1; encoder change in 5ed0b3c). Each pen now has
  `Ramp` (default on): `mercury.ini` `[PenN] Ramp`, a Ramp item per pen in the tree, and a Ramp column
  and box on the Pen tab. Auto Focus stays greyed.
- The settings block grows, so devmodes saved by 0.3.0.25/26 fall back to `mercury.ini` (size check).
- Checked on Windows 11 with `tools/uitest`: Ramp off for pens 1–2 on the Pen tab shows in the list and
  the tree, survives a reopen, and a print-to-file job gives `RS65532;` (the restored default gives `RS65535;`).

### Custom pen colours (Dec 19, driver 0.3.0.28)

- The Pen tab edits each pen's colour (`MPEN.R/G/B`): **Color...**, a double-click on a row, or a click on
  the swatch opens ChooseColor for that pen. Colours aren't tree items, so the change goes into the
  working devmode's block (built from `mercury.ini` first if it had none) and switches Settings from to
  "These settings"; the tree's pen header is renamed to match. A colour another pen already has is
  refused. Invert and Manual Color Fill stay out (job format not captured).
- Checked with `tools/uitest`: pen 3 set to R10 G20 B30 through the colour dialog shows in the list and
  the tree header, comes back in the devmode, and survives a reopen. That a job then picks pen 3 by the
  new colour is by code (the render DLL already matched colours from the devmode block); no print was
  made with that colour.

### Tabs save on OK/Apply (Dec 19, driver 0.3.0.29)

Reported on the Windows 11 laptop: a change on a tab (pen power) didn't stick and Apply stayed grey. The
tabs never told the sheet a value changed, and on OK they left saving to the Advanced tree page, which
only applies once it has been opened (and only its result reached the caller). Now a changed value
lights Apply, and OK/Apply on a tab saves the settings and reports OK itself.

### Windows 11 laptop drives the laser over serial (Dec 20, driver 0.3.0.29)

- The UGREEN USB-to-CN36 cable (Prolific PL2305) can't drive the Mercury: `tools/lptdiag` showed
  good status lines (Select on, no fault, no paper-empty) but every send stopped after 256 bytes
  and the panel never reacted.
- The manual documents an RS-232C port (9600-57600 baud, factory 57600, 8 bits, no or even parity).
  `lptdiag` gained `com` / `comsend`, and the installer now offers present COM ports, set to
  `57600,n,8,1,p`.
- Through a USB-to-serial adapter and a null modem cable: `lptdiag comsend` at 57600 8N1 RTS/CTS
  sent the whole test job, and a CorelDRAW print through the Windows print queue on that COM port
  ran on the laser. The laser drives CTS and DSR.
- The installer no longer uses PowerShell's `Cert:` drive (it was missing on the laptop).

### Tabs really save in Printing Preferences (Dec 20, driver 0.3.0.31)

- 0.3.0.29's fix didn't work from Printing Preferences (Settings > Printers): changes on the tabs
  only stuck after the Advanced tab had been opened. It wrote CPSUI_OK through the
  PROPSHEETUI_INFO pointer kept from INIT, which doesn't last; only the tree's own apply reached
  printui.
- OK/Apply on a tab now saves and sends CPSUI_OK with CPSFUNC_SET_RESULT for the tree's handle,
  using the function and sheet handle copied at INIT. A later cancel from the unopened tree can't
  undo it (`MercApplied`).
- `uitest "<printer>" prefs` drives the real Printing Preferences (printui.dll in-process) on the
  tabs only. On 0.3.0.28 it reproduced the bug (nothing saved); on 0.3.0.31 `check` passes, and
  `set` (with the Advanced tab opened) still passes.

### Sticky settings from CorelDRAW's Properties (Dec 20, driver 0.3.0.34)

- On the laptop, CorelDRAW 12 lost tab changes. A trace (0.3.0.32, `%TEMP%\ogl-ui.log` when that
  file exists) showed the driver saved correctly: CorelDRAW keeps a Properties change for that one
  Print dialog, then asks for the default again (`fMode 0x2`, no input devmode). That's standard
  Windows, but GL358 kept its settings in an ini, so they stuck; the user chose sticky.
- OK (tab or tree) now also writes the Mercury block into the user's default devmode
  (`SetPrinter` level 9). It patches the current default, so paper, orientation and copies stay per
  job; a default of an older private layout (whose Mercury block the driver ignores) is replaced
  with the dialog's whole devmode.
- uitest: `app` no longer saves the default itself (a program doesn't), and the 32-bit build drives
  the dialog in splwow64 through the 64-bit one. From a cleared default, the 32-bit `app` run (the
  CorelDRAW path) and then `check` show every value; `prefs`, `set` and the 64-bit `app` pass;
  merctest matches. The colour picker can't be driven inside splwow64, so pen colour is only checked
  in-process.
- Confirmed on the laptop: settings changed in CorelDRAW 12's Properties stick.

### Settings files (.MER), GL358's File Function (Dec 20, driver 0.3.0.35)

- GL358's Option Setting tab saves and loads parameter files (`*.MER`, an ini). Their layout comes
  from GL358_MERUI.dll's writer (0x412883) and reader (0x412131); GL358 stores the contrast bar
  value (−50 … +50, clamped at 0x409bee) in the file, not the −255 … 255 setting.
- `src/lib/mercfile.c` reads and writes them; the Option tab has Save, Load, Original, Save To
  Default, Delete and History Files, as GL358. Unsupported settings in a file are listed when it
  loads. History and the default file live in `%APPDATA%\Open-GCCLaser`.
- Three of the user's GL358 files (3.58 and 3.44) load and round-trip (`tools/mertest`); the only
  differences from GL358's own are settings we don't have. `uitest file X.MER` loads one through the
  history list in the real dialog, checks the Pen tab and the returned devmode, and Save To Default
  writes GL358's rotary field (440 × π·d). Save and Load through the file dialogs confirmed on the
  laptop.

### Invert, Enhance, Bottom Up, Without Home, rotary field width (Dec 20, driver 0.3.0.36)

From the user's GL358 prints of greystep, vectest and rotary50 (CorelDRAW on Windows 7; not in the
repo) and GL358_MER.dll:

- **Without Home:** Home without the park move at the end (`PR…;` before `PG`). Byte-identical replay.
- **Bottom Up:** the same rows sent bottom row first. Byte-identical replay.
- **Invert:** over the page's drawn area, each dot's dither level is n² − the usual level, and blank
  dots burn solid. Matches GL358's invert print dot for dot on six grey bars (8×8 Dot). With error
  diffusion or Enhance it is our guess.
- **Enhance:** sub_40db3c (0x40db3c) gives a fine level L = (D·darkness + 127) / 256 (D = n²m², at most
  256), and NeedFillPattern (0x40ddb8) uses an m × m Bayer screen between levels (m = 2 for 6×6–8×8):
  level = L / m² + 1 where that Bayer cell is set. Matches GL358's Enhance print dot for dot on six bars.
  The prints were made with a GL358 contrast that shifts the level by +1; the code handles that.
- **Several cut paths:** GL358 sends `PR;` after the vector section's first `SP` and before every pen-up
  move (vectest print). We sent it only once, so designs with several cuts differed; fixed, and every
  golden capture still matches.
- **Rotary field width** (GL358's `FIELD_X`): the rotary page is width × π·d; the job header doesn't
  change (`SC` depends on the diameter only).
- **PPI** is a single job setting in GL358 (not per pen) and already matched.
- **Manual Color Fill:** fills go solid on separate pens in one raster block with `SP` between them
  (done in 0.3.0.38, below).
- New settings: `Invert`, `Enhance`, `BottomUp`, `Position=NOHOME`, `[Rotary] Width`; on the tabs, in the
  tree and in .MER files. A devmode saved by 0.3.0.35 or earlier is upgraded (new fields at defaults).
- `gditest` takes `invert enhance bottomup nohome errdif` to print with those settings.

### Manual Color Fill (Dec 20, driver 0.3.0.38)

From the user's fill-color / fill-bw prints and GL358_MER.dll:

- **Pen choice:** GCCBitBlt (0x405cf6) gives a fill to the pen whose colour is nearest
  (0x405ff3: squared RGB distance, pens in order, first nearest wins; white gets no pen). The three
  squares' grey levels in the B/W print (0.406, 0.891, 0.297 dark) are exactly green, blue and cyan
  with GL358's 31/59/10 weights, and GL358's default pen colours put those on pens 3, 5 and 7: what
  the colour print shows.
- **Level:** 0x405cb8 maps the colour to a level, n − 1 − round(lum·(n − 1) / 25500) with
  lum = 31R + 59G + 10B; with a 1-bit raster that is always 1, so every fill burns solid (each
  square in the print is solid).
- **Order:** 0x40b492 runs one pass per pen, pen 1 to 16, skipping pens with nothing; the stream
  keeps one `%A` block and sends `SP<pen>;` before the move to each pass's first row. Each pass runs
  top to bottom and the row direction rule carries on across passes.
- **Driver:** a new mode `COLOR` (Option Setting → Manual Color Fill, the tree, `.MER` MARK_MODE 2).
  Each dot goes to its nearest pen, so a photo is split by colour too (GL358 decides per drawn object;
  for flat fills the two agree). Dithering, error diffusion and Invert don't apply in this mode.
- `merc_raster_pen()` in the encoder; `mercref.py` / `merctest` replay raster pen switches
  (`rpen` lines), and fill-color replays byte for byte. `gditest ... fill page=bed color` draws the
  three squares where the user's print had them.

### Rotary field width fix (Dec 20, driver 0.3.0.39)

The user's laser test found the field width stuck at 10 mm. The Advanced tree's box held it in
0.01 mm, so its top (1000 mm = 100000) didn't fit the 16-bit up-down range; Windows pinned it to the
bottom, 10 mm. The tabs and .MER loading save through the same tree items, so every OK in
0.3.0.36–0.3.0.38 saved 10 mm, the default included. The tree now uses 0.1 mm (100–10000) and keeps
the exact value next to the item, so 142.88 mm stays 142.88 mm unless the tree's own box is edited;
a saved width of exactly 10 mm is read as the 440 mm default. `uitest set` now types 142.88 on the
Paper / Rotary tab, opens the tree and checks the saved devmode (it failed on 0.3.0.38).

### Laser test (Dec 20, drivers 0.3.0.38 and 0.3.0.39)

docs/LASER_TEST.md on the user's machine, every test passed: several separate cuts, Manual Color Fill
(each square solid at its own pen's power), grey steps, Invert (one continuous strip, gaps solid, as
GL358's output), Enhance, Bottom Up, Without Home, and rotary with a 142.88 mm field width on an 18 oz
glass. The rotary run first came out 1.77 times too long around the glass: the Diameter was 50 mm and
the glass 88.4 mm (3.48 in). With the real diameter it came out square, so the rotary Y scale is right.
The test step now says to measure the item's diameter.

Also seen on the laptop: CorelDRAW 12 crashing at startup in `kodakcms.dll` (its colour management),
a threading bug in that 2003 DLL, not the driver. Turning colour management off in CorelDRAW 12 fixes
it, and also keeps the RGB values that Manual Color Fill and the grey weights rely on.

### Cluster and raster passes (Dec 20, driver 0.3.0.41)

New GL358 captures (Border, Cluster, the vector modes) showed:

- Vector Sorting and Optimization Sorting follow the rules the driver already had.
- GL358 burns the raster one pen at a time, each pen's byte grid starting at its own left edge; this
  is its cluster code (IsAddNewCluster 0x40a591) with Cluster off. With Cluster on, a pen's shapes
  closer than the distance form a block (0x40a3da: boxes grown by half the distance overlap); the
  head no longer crosses the gaps between blocks.
- All Raster engraves hairlines as solid one-dot lines on their pen (exact pen colours; see 0.3.0.43).
- Border changes nothing visible (B/W rows start 4 dots earlier, Stamp is unchanged, the thickness
  does nothing), so it's left out.

The driver now keeps the page's objects with the pens of their dots, builds GL358's clusters at the
end of the page and sends one pass per cluster (`MakePasses`, `BuildRows`). All Raster hairlines are
drawn in a marker colour (R 1, G 0, B pen) so they burn solid on their pen. Cluster is on Advance
Setting, in the tree, in mercury.ini (`[Job] Cluster`, `ClusterDistance`) and in .MER files
(`CLUSTER_CHECK`, `CLUSTER_DIST`); devmodes from 0.3.0.36–0.3.0.39 are upgraded. `gditest ... cluster
page=bed [cluster]` and `fill ... color` come out byte-identical to GL358's cluster-off, cluster-on10
and fill-color captures. 0.3.0.40 was only installed here (Windows doesn't replace a driver of the
same version).

### Scaling (Dec 20, driver 0.3.0.42)

GL358's Scaling sliders don't change the job: ValidatePlotInfo (0x40c5f7) reports the resolution
((1000 + n) × DPI + 500) / 1000 to Windows, so the program draws the design n/1000 bigger, and the
job still says 500 DPI. The Home X offset is worked out at that resolution too. The user's +10 / −10
capture fits exactly (row start 1900, top row 2700, 1590 × 312 dots against 1574 × 315). The driver
now does the same (`MercScaledRes` in FillDeviceCaps: page size, LogPixels, aspect), with ScaleX /
ScaleY on Advance Setting, in the tree, mercury.ini (`[Job] ScaleX`, `ScaleY`) and .MER files
(`SCALING_X`, `SCALING_Y`). `gditest ... box page=bed sx=10 sy=-10` reports 505 x 495 dpi and a 20 x 10
mm box as 397 x 195 dots. GL358 also moves its park point oddly under Scaling; ours stays put.

### Laser tests 5–7, All Raster colours, Scaling sliders (Dec 21, driver 0.3.0.43)

Laser tests 5 (Cluster), 6 (All Raster) and 7 (Scaling X +50) passed. Scaling stretches the whole
page from the home corner, so the shapes also move: about 9 mm at 14 cm from home with +50, as
GL358 (its +10 capture moves the design 1 %). The All Raster outlines burned very faintly on the
test wood, with GL358's job as well.

GL358's job for the same All Raster test (allraster-merc) has the three outlines on pen 1 as grey
(dithered) lines in one pass: CorelDRAW's colours from the PDF aren't exactly the pen colours, and
GL358 only gives a hairline its own pen for an exact pen colour, as with fills. 0.3.0.41–0.3.0.42 used
the nearest pen. 0.3.0.43 follows GL358: exact pen colour → solid on that pen (vec-allraster); any
other colour → rastered like a fill (B/W: grey on pen 1; Color mode: nearest pen, solid).

Scaling is now two sliders, −50 to +50 (/ 1000), GL358's range (the user's GL358 screenshots), and
the Advance tab's help text is set at run time: dialog text stops at 255 characters, which cut it off.

### PPI, other DPIs, shoulder curve, Stamp clusters (Dec 21, driver 0.3.0.44)

- **PPI:** GL358's captures at 350–800 each send their own value, with the frequencies our formula
  gives. Its PPI is a number box that needs Apply; the old `PI700` for 750 wasn't applied.
- **Home at 250 / 1000 DPI:** park 660 mm at both; the cuts fit our Home offset. The raster sits about
  0.25 mm further right at 1000 DPI than the cuts predict; ours not compared yet (see TEST_PLAN).
- **Shoulder curve:** stamp1 gives 10 of the 16 levels for one slider setting; the slider mapping
  is still open.
- **Cluster in Stamp:** GL358 burns a Stamp job's clusters one after another (stamp-cluster). The
  driver now builds clusters in the one-pen modes too (Stamp, 3D, error diffusion, Invert) when Cluster
  is on (`TrackObjects`); with it off nothing changes. B/W cluster-on10 still byte-identical.
- **Auto Focus:** the greyed box is gone from the Pen tab; the user uses the machine's panel button.

### Stamp Adjusting bars (Dec 21, driver 0.3.0.45)

GL358's Stamp page sets the shoulder with two scroll bars, not numbers. Its code (GL358_MERUI
0x40cdb0, after each scroll) builds levels 2–16 from them: Curve 0..20 (10 = straight) and Length
1..15. The user's stamp1 capture is Curve 13, Length 15 to the last level. The Stamp tab now has the
two bars and GL358's mirrored bar graph (level 16 black in the middle) instead of 16 boxes; the levels
stay on the Advanced tab. The bars aren't stored: the tab finds the setting that gives the current
curve, else shows 10 / 15 as GL358 does.

### Tabs that follow the mode (Dec 21, driver 0.3.0.48)

As in GL358, Raster Setting is shown only in Black & White mode and Stamp Parameter only in Stamp
mode. CPSUI adds the page (`CPSFUNC_INSERT_PSUIPAGE`) or deletes it (`CPSFUNC_DELETE_HCOMPROPSHEET`)
when the mode changes on Option Setting, or when a Mercury tab is next opened after the Advanced tab
changed it. As in GL358's sheet the mode's tab comes after Paper / Rotary. CPSUI puts a page added
while the dialog is open at the very end (after the Advanced tree) whatever position is asked for; it
is back in place the next time the dialog opens. uitest now finds tabs by name and checks both. With the tab count
changing, the long names made the tab row jump between one and two lines, so the tabs are now named
Option, Pens, Advance, Raster, Stamp and Paper / Rotary (GL358 uses short names too).

### Image Tuning (Dec 21)

GL358's Paper tab has an Image Tuning slider (−20…+20, `[IMAGE_TUNING]` in GL358_MER.ini). The UI
stores it in the devmode (0xcd8) and GL358_MER.dll copies it next to the laser tuning table, but the
raster code only reads the table entries after it. Three GL358 captures of the same B/W job at
1000 DPI (1221 bidirectional rows) with Image Tuning −20, 0 and +20 are byte-identical, so the driver
leaves it out.

### Paper Size and Unit (Dec 21, driver 0.3.0.49)

The Paper / Rotary tab gets GL358's Paper Size X / Y boxes and Unit (Metric / Imperial). Paper Size
writes the job's page into the devmode as a custom size (`DMPAPER_USER`, as gditest's `page=bed`), and
stops the Advanced tab's paper list from applying over it unless a paper is picked there again. With
Rotary Fixture and Page on, the boxes show the rotary page (field width × π × diameter), greyed.
Loading a GL358 .MER file now applies its FIELD_X / FIELD_Y as the page (rotary off). Unit changes how
the tab shows lengths (inch with 3 decimals) and is kept per user in prefs.ini, not in the job.

### 3D levels rounded as GL358 (Dec 21, driver 0.3.0.50)

A 3D print of 20 grey bars (5–100 %, pen power 50 %) from each driver had the same bars and edges, but
5 levels 1 off: GL358 10, 15, 59, 79, 84 where we sent 9, 14, 60, 80, 85. GL358 takes the nearest of
its 200 levels, `round(d × 199 / 255)` (d = 255 − grey), where we rounded `d × 200 / 255` down; then
× power / 100 as before. With CorelDRAW's greys for the bars the new rule gives GL358's 20 levels.
Relative and Center were compared on the same page: same rows as Home, starts as GL358's.

### Cluster in 3D, Error Diffusion and Invert (Dec 21, driver 0.3.0.51)

GL358 and our driver printed the same page (a 20-bar grey strip and cluster.pdf's four squares, A and B
5 mm apart) with Cluster on in 3D, Error Diffusion and Invert. 3D and Error Diffusion: the same two
clusters in the same order, ours at 1000 DPI exactly twice GL358's 500 DPI (1181 / 788 rows against
591 / 394, widths to 1 dot). Invert differed: GL358 inverts inside each cluster's box, so the strip
becomes its negative, the A+B cluster burns only the gap between the squares (98 × 197 dots), and the
lone squares C and D (each its own box, all black) and everything between clusters stay blank. We
inverted the whole drawn area. 0.3.0.51 does as GL358 when Cluster is on (ErrDiffusePage burns a blank
dot only inside a cluster box); with Cluster off the whole area is inverted, as the Dec 20 capture shows.
gditest `cluster invert cluster` now burns just the A–B gap.

### Comparison prints, our driver against GL358 (Dec 21, drivers 0.3.0.49–0.3.0.51)

- **Stamp** (stamp1 page, 1000 DPI, pitch 0.30 mm): our print of the unmoved page had the same start,
  header and 630 rows, and every pixel (1.6 million) on the same shoulder level as GL358's; only the
  level values differed, because our bars were left at the default levels and GL358's were at Curve 13,
  Length 15. A Curve 13 job here comes out with Curve 13's values.
- **Stamp + Cluster:** the same two passes as GL358's stamp-cluster (a block 590 dots wide and 591 rows,
  then the rest, 630 rows), each edge within 1 dot (moved page).
- **250 and 1000 DPI, Home** (black square plus three hairline squares): measured from each job's own
  start, the raster square and the cuts sit where GL358's do, to 1 dot. GL358's raster starts about
  0.25 mm further right at 1000 DPI than its cuts predict, and ours does the same.
- **Relative and Center** (3D page): within each driver the rows are the same in all three position
  modes; ours at 1000 DPI start at twice GL358's 500 DPI starts, to 1–2 dots (rel 1246, 703 against
  622, 351; center −2245, −393 against −1123, −197).

### Invert levels (Dec 21, driver 0.3.0.52)

Our Invert + Cluster print at 500 DPI on the same unmoved page as GL358's 358-cluster-invert had the
same start and 591 rows, and the rows through the A–B gap were byte-identical. The grey strip was
one dither level darker in every bar (61 against 60 dots of 64 in the lightest, and so on). GL358
inverts the grey first and then takes the usual level, `level(255 − v)`; we took `64 − level(v)`,
which comes out one higher for almost every grey. The Dec 20 invert print agrees: its 21 levels are
exactly `63 − level` of the same design's base-grey print, so the earlier "dot for dot" note was wrong.
0.3.0.52 inverts the grey before halftoning for dither, Enhance and error diffusion (the last two code
only). gditest's grey design inverted now gives `63 − level` for all 21 greys, as GL358's print does.

3D check (Dec 21, 0.3.0.52 installed, 3D rules from 0.3.0.50): our 500 DPI print of the cluster page in 3D
Mode, Cluster off, has the same start (`PA1113,351`) as GL358's 3d-gl358, and the 394 rows of the grey
strip are byte-identical to GL358's, all 20 levels included.

Invert + Cluster check (Dec 21, 0.3.0.52): the same unmoved page printed again is byte-identical to
GL358's 358-cluster-invert, all 24,349 bytes.

### Release 1.0.0 (Dec 21)

Driver version 1.0.0.0: the code of 0.3.0.52 with only the INF's DriverVer changed (gditest output
identical). README gains a trademark disclaimer and a note on the self-signed certificate.

## Still open

See [TEST_PLAN.md](TEST_PLAN.md) for what is still to check. Not built: geometric (non-hairline) thin
lines as cuts, Border (no visible effect on the Mercury), and a release installer.
