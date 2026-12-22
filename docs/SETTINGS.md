# Job settings reference

From driver 0.3.0.25 every setting below is in **Printing Preferences** (and in an application's
printer **Properties**), as one settings tree under "Mercury laser". From 0.3.0.26 the tree is the
**Advanced** tab, behind GL358-style tabs (Option Setting, Pen Setting, Advance Setting, Raster
Setting, Stamp Parameter, Paper / Rotary). The tabs and the tree change the same values: a change on
a tab shows in the tree and the other way round, and OK on any tab saves them. The values travel
with each job. From 0.3.0.34 they are also **sticky**, like GL358's: OK saves the Mercury settings as
your default for that printer even when the dialog came from a program's Print dialog (CorelDRAW keeps
Properties changes for one job only, and asks for the default again next time). Paper size,
orientation and copies stay per job.

The tree's first item, **Settings from**, picks the source:
- **These settings**: the tree's values. Changing any value selects this.
- **mercury.ini (driver folder)**: the driver reads `mercury.ini` at the start of every job, as before.
  A new printer starts here, and the tree then shows what's in the file.

What the tabs show, and where:

| Tab | Controls | Settings |
|---|---|---|
| Option | Mode (Black & White, 3D, Stamp), DPI, PPI (0 = Auto), Mirror, Use Acceleration Area, Invert, File Function (below), Settings from | `Mode`, `Dpi`, `Ppi`, `Mirror`, `UseAccelerationArea`, `Invert` |
| Pens | 16-pen list (colour, speed, power, raster, vector, ramp); Speed and Power bars, Raster, Vector and Ramp boxes for the selected pens (several at once is fine). Power 0 shows as **OFF**: the pen doesn't fire. No Auto Focus: GL358 doesn't show it for the Mercury (the machine's panel button does it). | `[PenN]` `Speed`, `Power`, `Raster`, `Vector`, `Ramp` |
| Advance | Position Mode (Home, Without Home, Relative, Center), Bottom Up, Scaling X / Y sliders, Vector Function, Cluster | `Position`, `BottomUp`, `ScaleX`, `ScaleY`, `VectorMode`, `Cluster`, `ClusterDistance` |
| Paper / Rotary | Paper Size X / Y (the job's page, a custom size; the same devmode fields as the Advanced tab's paper list), Unit (Metric / Imperial: how this tab shows lengths, kept per user in `%APPDATA%\Open-GCCLaser\prefs.ini`), Rotary Fixture, Diameter, Offset and Field width, field width × π × diameter page (Paper Size then shows that page, greyed) | devmode paper size; `[Rotary]` `Enable`, `Diameter`, `Offset`, `Width`, `Page` |
| Raster (Black & White mode only, as GL358) | Contrast bar (−50 … +50, as GL358's), Halftone (Dithering, Error Diffusion, Threshold), Dithering Matrix, Pattern Type, Enhance, Diffusion Type, threshold level | `Contrast`, `Halftone`, `Matrix`, `Pattern`, `Enhance`, `Diffusion`, `Threshold` |
| Stamp (Stamp mode only, as GL358) | Pitch (mm), GL358's two Adjusting bars (Curve, Length) with its bar graph, and Default Values; the 16 levels themselves are on the Advanced tab | `[Stamp]` `Pitch`, `Level1`…`Level16` |

### File Function (settings files, .MER)

As GL358's box on the Option Setting tab (0.3.0.35). The files are GL358's parameter files, so files
saved by GL358 load here and files saved here load in GL358.

- **Save** writes the current settings to a `.MER` file. **Load** reads one: the file's settings go
  into the tabs (and are kept on OK, like any change). Settings this driver doesn't do yet (scaling,
  border) are listed in a message and left out; everything else is
  applied.
- **History Files** lists the last ten files saved or loaded; double-click one to load it.
  **Delete** takes the selected file off the list (the file stays, as in GL358).
- **Save To Default** saves the current settings as your default file; **Original** loads it, or the
  driver's original settings when there is none.
- The history and the default file are in `%APPDATA%\Open-GCCLaser` (GL358 kept its history in
  System32).

In the file: `CONTRAST` is the Raster tab's bar (−50 … +50) as GL358 stores it; `MARK_MODE` counts
from 1 (1 B/W, 2 Manual Color Fill, 3 3D, 4 Stamp); `PENnBLOWR` is the pen's Ramp box; lengths are
0.001 mm. The threshold halftone and the rotary page switch, which GL358 doesn't have, go in an
`[OPENGCCLASER]` section that GL358 ignores. `tools/mertest` round-trips a file.

Only in the tree: the paper size, `OriginLenMax` / `OriginOffset`. GL358 controls with no driver
setting behind them (border, enhanced vector, dual head, image tuning) are left out. Image Tuning (−20…+20 on GL358's Paper tab) changes nothing for the Mercury: GL358 jobs at −20, 0 and +20 are byte-identical (Dec 21), and its render code never reads the value.

The Contrast bar's −50 … +50 maps linearly onto the setting's −255 … 255 (+10 → 51, +50 → 255).
That scale is our choice: GL358's own slider-to-value mapping hasn't been checked. A value set in
the tree that falls between two bar steps is kept unless the bar is moved.

From 0.3.0.27 each pen also has **Ramp**. That makes the saved settings block bigger, so Printing
Preferences saved by 0.3.0.25 or 0.3.0.26 are no longer recognised: the driver falls back to
`mercury.ini` (Settings from: mercury.ini) until you set the job up and press OK again.

The pen colours (`R`, `G`, `B`) aren't tree items, but from 0.3.0.28 the Pen tab changes them:
**Color...**, a double-click on a pen, or a click on its colour swatch opens the colour picker for that
pen. The tree's pen headers show a changed colour ("Pen 3 (R10 G20 B30)"). Each pen needs its own
colour (it's what picks the pen), so a colour another pen has is refused. The park point
(`HomeParkX`, `HomeParkY`) stays `mercury.ini`-only. In the tree, lengths use the units shown next to each value: rotary
Diameter and Offset in 0.01 mm, Pitch and OFFSET in µm, Speed in 0.1 %.

## `mercury.ini`

The driver reads it at the start of every job from the printer driver folder:

| Windows | Folder |
|---|---|
| 64-bit | `C:\Windows\System32\spool\drivers\x64\3\mercury.ini` |
| 32-bit | `C:\Windows\System32\spool\drivers\W32X86\3\mercury.ini` |

Editing it there needs administrator rights (open your editor as administrator). Changes apply from the
next print job; there's no need to restart the spooler. The installer copies
[`install/mercury.ini`](../install/mercury.ini), which holds GL358's defaults. A missing file or
missing key means "use the default". Values the driver can't parse fall back to the default as well.

The **GL358 control** column names the matching control in GCC's driver dialogs (from
[re/GL358_MERUI.dialogs.md](re/GL358_MERUI.dialogs.md)), so the same job can be set up in both drivers
for a side-by-side comparison. The **Checked** column says how far each setting has been checked
against GL358:

- **capture**: our output rebuilds GL358's captured output byte for byte;
- **print**: a print through both drivers on Windows 7 gave the same result;
- **code**: taken from GL358's code, but not yet compared with its output;
- **ours**: not a GL358 feature.

## `[Job]`

| Key | Values (default first) | GL358 control | Checked | What it does |
|---|---|---|---|---|
| `Dpi` | `500`, 1000, 600, 300, 250, 200 | Option Setting → DPI | capture (250, 500) | Job resolution. Out of range (100..1200) → 500. |
| `Ppi` | `AUTO`, 30..1500 | Option Setting → PPI | capture | Pulses per inch, used in the pulse-frequency formula. `AUTO` (or anything outside 30..1500) sends `PIAuto` and the fixed maximum frequencies. |
| `Mode` | `BW`, `COLOR`, `3D`, `STAMP` | Option Setting → Black & White / Manual Color Fill / 3D Mode / Stamp Mode | capture | B/W = 1-bit dithered raster. Manual Color Fill = each filled colour burns solid with the pen whose colour is nearest (white burns nothing), one pass per pen, lowest pen first, all in one raster block; dithering, error diffusion and Invert don't apply. 3D = 8-bit power levels from grey. Stamp = full power with a shoulder ramp at the edges (see `[Stamp]`). |
| `Position` | `HOME`, `NOHOME`, `RELATIVE`, `CENTER` | Advance Setting → Position Mode | capture | Home = absolute from the machine origin, parking at the end. NOHOME ("Without Home") = the same without the park move. Relative = from where the head is, design's top-left there. Center = design centred on the head. |
| `BottomUp` | `0`, 1 | Advance Setting → Bottom Up | capture | Raster rows are sent bottom row first. |
| `Mirror` | `0`, 1 | Option Setting → Mirror | capture | Mirrors the job in X. |
| `UseAccelerationArea` | `1`, 0 | Option Setting → Use Acceleration Area | capture | Adds the blank acceleration runway to both ends of each raster row. |
| `VectorMode` | `NORMAL`, `ALLRASTER`, `VECTOR`, `OPTIMIZED` | Advance Setting → Vector Function: Normal / All Raster / Vector Sorting / Optimization Sorting | code (NORMAL: capture) | How hairlines are handled; see [Vector modes](#vector-modes). |
| `Cluster` | `0`, 1 | Advance Setting → Cluster | capture (10 mm; Stamp) | A pen's raster shapes closer together than `ClusterDistance` burn as one block, and blocks one after another, so the head doesn't sweep across the gaps. Off: one block per pen. B/W and Manual Color Fill split by pen; Stamp, 3D, error diffusion and Invert are one pen (GL358 captures for each, Dec 21). With Invert, only each block's own box is inverted: the space between blocks stays blank. See [Raster passes](#raster-passes). |
| `ClusterDistance` | `10000` (0.001 mm), 100..635000 | Advance Setting → Cluster → Distance (mm; the tree: 0.1 mm) | capture (10 mm) | GL358 `[CLUSTER] DIST_DEF`. |
| `ScaleX`, `ScaleY` | `0`, −50..50 (/ 1000) | Advance Setting → Scaling X / Y | capture (+10 / −10) | Makes the job n/1000 bigger (+) or smaller (−) in X / Y. As GL358 (0x40c5f7): Windows is told the resolution ((1000 + n) × DPI + 500) / 1000, so the program draws the design that much bigger; the job still says DPI, and the Home offset and Cluster margin use the scaled resolution. Sliders, −50 to +50 as GL358's; .MER values outside ±50 are clamped with a note. The whole page is stretched from the home corner, so shapes move as well as grow. The park move isn't scaled (GL358's is, oddly). |
| `Halftone` | `DITHER`, `ERRDIF`, `THRESHOLD` | Raster Setting → Halftone: Dithering / Error Diffusion | DITHER 8×8 Dot: print. ERRDIF: code. THRESHOLD: ours | How grey becomes on/off dots in B/W mode. THRESHOLD is a plain cut-off for testing (`Threshold` below). |
| `Matrix` | `8`, 2..7 | Raster Setting → Dithering Matrix | 8: print. Others: code | Ordered-dither cell size, n × n (n² + 1 grey levels). |
| `Pattern` | `DOT`, `BAYER`, `CORNER` | Raster Setting → Pattern Type | DOT: print. Others: code | Ordered-dither screen shape. Dot grows from the cell centre, Bayer spreads the dots out, Corner grows from a corner. |
| `Diffusion` | `FLOYD`, `STUCKI`, `JARVIS` | Raster Setting → Diffusion Type | code | Error-diffusion kernel, used only with `Halftone=ERRDIF`. |
| `Contrast` | `0`, signed | Raster Setting → Contrast | code (0: print) | Shifts grey before halftoning. Dithering: level += (−8 − c) / 16 for c ≥ 0, (c + 8) / −16 for c < 0. Error diffusion: darkness − c. GL358's slider range hasn't been checked; our Raster Setting bar maps −50 … +50 onto −255 … 255. |
| `Threshold` | `128`, 0..256 | none | ours | `Halftone=THRESHOLD` only: pixels with luminance below this are burned. |
| `Invert` | `0`, 1 | Option Setting → Invert | capture (8×8 Dot) | B/W: the whole drawn area is halftoned at level n² − the usual level, so light parts burn and dark parts don't; blank dots in the area burn solid. |
| `Enhance` | `0`, 1 | Raster Setting → Enhance | capture (8×8 Dot) | Dithering only: finer grey steps, a small Bayer screen (2×2 for 6×6–8×8) between the main screen's levels (GL358 0x40ddb8). |
| `OriginLenMax` | `24` (mm) | GL358_MER.ini `[MACHINE] LEN_MAX` | print (500 DPI) | Home jobs: part of the X origin, added to every X, also with the rotary fixture. |
| `OriginOffset` | `1000` (0.001 mm) | GL358_MER.ini `[MACHINE] OFFSET` | print (500 DPI) | Home jobs: the rest of the X origin; the rotary Offset replaces it. Together: 472 + 19 = 491 dots at 500 DPI. |
| `HomeParkX`, `HomeParkY` | `65994`, `5` (0.01 mm) | none (fixed in GL358) | capture (500 DPI) | Home jobs: where the head parks at the end (bed's right edge + 25 mm). |

Border is left out (GL358's captures show no visible effect on the Mercury). Enhanced Vector and SmartCenter are hidden on the Mercury in GL358
(GL358_MER.ini), and dual head is out of scope.

### Raster passes

GL358 (and this driver from 0.3.0.41) burns the raster pen by pen, pens 1 to 16, in B/W without error
diffusion or Invert and in Manual Color Fill. Each pen's shapes form one block, or with Cluster on,
several: shapes whose bounding boxes, each grown by half the distance, overlap join a block, and a
block that grows takes in the blocks it then reaches (GL358 0x40a3da, 0x40a591). Blocks go in the
order they were started, each top to bottom (Bottom Up: bottom first). In B/W a fill goes to a pen
only when its colour is exactly that pen's colour (otherwise pen 1); error diffusion, Invert, 3D and
Stamp burn one block on one pen.

### Vector modes

A cosmetic (hairline) stroke is a cut on the pen whose colour is nearest; anything else is engraved as
raster. Cuts are sent after the raster, in this order:

- `NORMAL`: grouped by pen (pen 1 first), drawing order kept within a pen.
- `ALLRASTER`: hairlines are engraved as raster too; no cuts at all. A hairline in an exact pen colour
  is a solid one-dot line on that pen (each pen its own pass, GL358's vec-allraster capture); any other
  colour is rastered like a fill: grey on pen 1 in B/W (allraster-merc capture), its nearest pen in
  Color mode.
- `VECTOR`: an inner shape is cut before the shape around it. A path moves in front of the first
  earlier path whose bounding box contains its own. Pen order isn't kept.
- `OPTIMIZED`: from where the raster leaves the head, always cut the nearest path next. A path is cut
  backwards when its end is nearer than its start (GL358's exact rule is in
  [REBUILD_SCOPE.md](REBUILD_SCOPE.md) §2, "Rendering features").

## `[Stamp]`

Only used with `Mode=STAMP`.

| Key | Default | GL358 control | Checked | What it does |
|---|---|---|---|---|
| `Pitch` | `300` (0.001 mm) | Stamp Parameter → Pitch | capture (0.3 and 1.0 mm) | Shoulder width: floor(pitch in dots) − 1 dots on every edge. |
| `Level1` .. `Level16` | 0, 6, 13, 19, 26, 33, 39, 46, 53, 59, 66, 73, 79, 86, 93, 100 (%) | Stamp Parameter → Shoulder Level curve (the "Adjusting bar" sliders) | default curve: capture | The ramp's steps. Dot k from the edge burns at full × the largest step ≤ (k + 0.6) / pitch-in-dots. GL358's Adjusting bars set levels 2–16 (GL358_MERUI 0x40cdb0; `MercShoulderFromBars`): Curve 0..20 (10 = straight), Length 1..15. For k = 1..15, v = 100k / Length; Curve > 10: (Curve − 10) times v = v·k / Length + 2; Curve < 10: v = 100(16 − k) / Length, (10 − Curve) times v = (16 − k)·v / Length − 2, then 100 − v; at most 100. Level 1 is left alone. The user's stamp1 capture is Curve 13, Length 15 exactly. The bars aren't stored: the tab shows the setting that gives the current curve (GL358 always opens at 10 / 15). |

## `[Rotary]`

| Key | Default | GL358 control | Checked | What it does |
|---|---|---|---|---|
| `Enable` | `0` | Paper → Rotary Fixture | capture | 1 = rotary job: Y is scaled for the cylinder (`SC0,dpi,0,Ys`), X offset = `Offset`, no park move at the end. |
| `Diameter` | `50000` (0.001 mm) | Paper → Rotary Parameter → Diameter | capture (50, 75 mm) | Cylinder diameter. |
| `Offset` | `0` (0.001 mm) | Paper → Rotary Parameter → Offset | capture (10 mm) | X offset; replaces the 25 mm Home offset. |
| `Width` | `440000` (0.001 mm) | GL358's field width (`FIELD_X` in its .MER files) | code | Width of the rotary page, 10–1000 mm. The Advanced tree shows it in 0.1 mm; the Paper / Rotary tab in 0.01 mm. Exactly 10 mm is read as 440 mm (0.3.0.36–0.3.0.38 saved 10 mm by mistake). |
| `Page` | `1` | none | ours | 1 = the driver reports the page as `Width` × π × diameter, as GL358 does; 0 = the bed. |

## `[Pen1]` .. `[Pen16]`

| Key | Default | GL358 control | What it does |
|---|---|---|---|
| `Speed` | `500` (0.1 %, so 50.0 %), clamped 1..1000 | Pen Setting → Speed | Head speed. Pen 1's speed also sets the pulse frequencies and the runway for the whole job, as in GL358. |
| `Power` | `50` (%), clamped 0..100 | Pen Setting → Power | Laser power. **`0` turns the pen off** (nothing is sent with it): the Mercury fires at what looks like full power when sent 0 %, and GL358 sends 0 as is. |
| `Raster` | `1` | Pen Setting → Raster | 0 = this pen's fills are left out. |
| `Vector` | `1` | Pen Setting → Vector | 0 = this pen's hairline cuts are left out. |
| `Ramp` | `1` | Pen Setting → Ramp (GL358's Blow control, labelled Ramp on the Mercury) | Bit *i* of the job's `RS` mask is pen *i*+1's Ramp (all on: `RS65535`). Checked by capture: pens 1–2 off gives `RS65532`. |
| `R`, `G`, `B` | GL358's 16 pen colours (pen 1 black, pen 2 red, …) | Pen Setting colour swatch (Color... on our Pen tab) | The colour that selects the pen. |

Fills whose colour isn't exactly one of the 16 pen colours are engraved as grey with **pen 1**, as GL358
does. Hairlines go to the nearest pen colour. Per-pen PPI and Auto Focus aren't sent (GL358 doesn't offer them for the Mercury).

## Debug trace

Create an empty, everyone-writable `C:\Windows\Temp\ogl-merc.log` and the driver appends what it does
on every job. Delete the file to stop.
