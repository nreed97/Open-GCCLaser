# Test status

What has been checked against GL358, how, and what is still open. The evidence and dates for each
finding are in [PROGRESS.md](PROGRESS.md); the rules themselves are in [REBUILD_SCOPE.md](REBUILD_SCOPE.md) §2.

**How a feature is checked:**
- **capture:** our encoder rebuilds GL358's captured file byte for byte (`tools/merctest/run.ps1`).
- **print:** the same CorelDRAW page printed to file through GL358 and through our driver gives the
  same job (byte for byte, or the same dots, levels and moves after aligning the two).
- **laser:** burned on the user's machine ([LASER_TEST.md](LASER_TEST.md)).
- **code:** taken from GL358's code only, not yet compared with its output.

## How to run a comparison

GL358 runs only on the 32-bit Windows 7 PC, and only from CorelDRAW (driven by anything else it crashes
the spooler). Our driver can run on that PC or on Windows 10/11.

1. Open the design in CorelDRAW and save it as `.cdr`. The designs are in `tools/gditest` (`.svg`, and
   `.pdf`, which CorelDRAW 12 opens without moving shapes off the page). Use the 635 × 458 mm page.
2. Set the same options in both drivers' Printing Preferences. Change one setting at a time.
3. Print the **same, unmoved page** to file through each driver (`<test>-gl358.prn`, `<test>-ogl.prn`).
   A moved page makes CorelDRAW round edges differently (±1 dot), so the files can't be byte-identical.
4. Compare: `python -I tools\merctest\mercref.py --spec FILE.prn` on both and diff the specs (header,
   pens, start, rows, cuts); `python -I tools\gccview\gccview.py FILE.prn --png FILE.png` for a preview.
   For grey steps, `python -I tools\gditest\greystep.py ogl.prn gl358.prn`.

`tools\testrun.exe corel` (in the Windows 7 zip) walks through a list of these on the Windows 7 PC; see
[tools/testrun/README.md](../tools/testrun/README.md).

Nothing here goes to the laser: every comparison is a file. The laser checks are in
[LASER_TEST.md](LASER_TEST.md).

## Checked

| Area | Result | How |
|---|---|---|
| Job header, pens, pulse frequencies, runway, RLE rows, moves, cuts, job end | Byte for byte | capture (16 golden files) |
| Row cutting and direction | Every row of every capture | capture, print |
| Home offset (491 dots at 500 DPI), Without Home, Relative, Center | Same starts; Home at 250 / 500 / 1000 DPI | capture, print (Dec 19, Dec 21), laser |
| Raster-to-cut spacing at 250 and 1000 DPI | To 1 dot (moved page) | print (Dec 21) |
| B/W 8×8 Dot dither, colour → grey weights | 25/25 grey squares | print |
| 7×7 Dot dither, Floyd error diffusion | Byte for byte | print (CorelDRAW pixels replayed) |
| Invert (levels: 0.3.0.52), Enhance, Bottom Up | Every level of GL358's greystep | capture, laser |
| PPI 350 … 800 | Every value and frequency | capture (Dec 21) |
| 3D levels (nearest of 200 levels × power) | All 20 bars; at 500 DPI the strip's 394 rows are byte-identical to GL358's (0.3.0.50) | print (Dec 21) |
| Stamp shoulder (GL358's rule), Adjusting bars (Curve, Length) | Byte for byte; every pixel on GL358's level | capture, print (Dec 19, Dec 21) |
| Vector modes: Normal, Vector Sorting, Optimization Sorting, All Raster | Same order and pens | capture, print, laser |
| Manual Color Fill | Byte for byte | capture, laser |
| Cluster: B/W, Color Fill, Stamp, 3D, Error Diffusion | Same blocks and order | capture, print, laser |
| Invert with Cluster (each cluster's own box, 0.3.0.51; levels 0.3.0.52) | Byte-identical to GL358's file (358-cluster-invert, 500 DPI) | print (Dec 21) |
| Scaling X / Y | Position and size as GL358 | capture, laser |
| Rotary (Y scale, offset, field width, page) | Rows, scale and `SC` match | capture, print, laser |
| Mirror | Same job, mirrored | capture |
| `.MER` files | GL358's files load; ours read back the same | `mertest` |
| Image Tuning, Dual Head, Extend, Border, per-pen PPI / Blow / Auto Focus | Not needed (no effect, hidden, or not on the Mercury) | capture, GL358's dialog |

**Accepted differences:** in rotary jobs CorelDRAW scales the page about 0.05 % differently on GL358's
rotary device (left and top edges 1 dot further out, ≤ 0.05 mm); and the rotary park position under
Scaling is left unscaled.

## Still to check

- [ ] **Thin outlines that aren't Hairline.** Four red rectangles (about 20 mm, no fill) with outlines
  Hairline, 0.05 mm, 0.1 mm and 0.5 mm, B/W defaults, printed to file through both drivers. GL358's
  stroke handler (DrvStrokePath 0x408815 → StrokeVector 0x408c9e) never reads the line width, so any
  stroke Windows hands it becomes a cut; ours cuts only hairlines and engraves the rest. The print shows
  which outlines reach the stroke handler: if GL358 cuts the thin ones, MercStrokePath should cut every
  stroke as GL358 does.
- [ ] **Code only, low priority:** the dither screens other than 7×7 and 8×8 Dot (Bayer, Corner, other
  sizes), Stucki and Jarvis error diffusion, Enhance at sizes other than 8×8, and Invert with error
  diffusion. They come from GL358's own tables and code; one greystep print each would confirm them.
- [ ] **Contrast bar scale:** −50 … +50 maps linearly onto −255 … 255 (our choice); GL358's own mapping
  isn't checked.
- [ ] **Windows 7** install of the current build (optional: the Windows 7 PC is being retired).

Not done in the driver: geometric (non-hairline) thin lines as cuts; only hairlines become cuts.
