# Test plan: prints still to make

Several features came from GL358's code and haven't been compared with its output yet. This is the
list of prints that would check them, most useful first. Tick items off here (and note the result and
file names) as they're done.

**Nothing here goes to the laser.** Every print is to a file. The first real cuts are the last section.

## How to run a comparison

**Quickest:** on the Windows 7 machine, run `tools\testrun.exe corel` from the driver zip while you print
from CorelDRAW. For each test it names the design and the GL358 setting to change, switches our
`mercury.ini` itself (and puts it back), and checks that `<code>-gl358.prn` / `<code>-ogl.prn` arrived.
See [tools/testrun/README.md](../tools/testrun/README.md). GL358 itself can only be printed from
CorelDRAW: driven by anything else it crashes the Windows 7 spooler. The manual steps below do the same
by hand.

1. Pick the design. Use `tools/gditest/greystep.svg` for halftone tests, or a small CorelDRAW design
   for the others. Use the **635 × 458 mm** page in both drivers.
   CorelDRAW 12 opens the SVGs at the right size but can put the design off the page. Either open the
   matching `.pdf` instead (made by `svg2pdf.py`; a PDF keeps every shape in place), or select everything
   and drag it onto the sheet. The exact spot doesn't matter, because both drivers print the same
   document, so save it as `.cdr` and use that file for both. The exception is `rotary50`: centre it
   on its page (Ctrl+A, then P).
2. Set the option in **both** drivers. In GL358, use its dialog (the control names are in
   [SETTINGS.md](SETTINGS.md)). In ours, edit `mercury.ini` as administrator
   (`C:\Windows\System32\spool\drivers\W32X86\3` on the 32-bit Windows 7 machine). Change one setting at
   a time and leave everything else at the default.
3. Print to a file from CorelDRAW through each driver. Save the files to the Desktop as
   `gl358-<test>.prn` and `ogl-<test>.prn`.
4. Compare:
   - `python -I tools\gccview\gccview.py FILE.prn --png FILE.png` on each file (look at the header,
     row count and lint, and compare the previews);
   - `python -I tools\gccview\gccview.py FILE.prn --dump > FILE.txt` on both, then diff the two
     listings;
   - grey-step prints: `python -I tools\gditest\greystep.py ogl.prn gl358.prn` (this measures 8×8 Dot
     levels; for other screens compare the dot patterns in the previews or listings).
5. Copy the pair into `tests/phase3/win7-<test>/` and note the result here.

Close CorelDRAW before reinstalling our driver, or it keeps using the old one.

## Results: ★ tests, Windows 7, CorelDRAW, 2026-12-19 (driver 0.3.0.12)

Both drivers printed the same `.cdr` from CorelDRAW 12. Compared with gccview: the decoded dots, levels
and vectors, after aligning the two jobs.

| Test | Result |
|---|---|
| 2a `vec-normal`, 2b `vec-optimized` | **Same dots, vectors, pens and path order** (2b: 2, 5, 3, 2). |
| 3g `rotary50` | **Same rows, vectors and `SC0,500,0,280`.** Only the start differs: GL358 switches the paper to 440 × 157 mm when Rotary is on, our driver kept the 635 × 458 bed, so CorelDRAW placed the page differently. **0.3.0.13** reports the rotary page; reprint to confirm. |
| 3a `3d` | GL358's job had pen 1 **Speed** 80 instead of Power 80. Its levels are exactly ours × 50/80, so the level and power rule holds. Its runway (276 bytes at speed 80) matches the runway formula at a second speed. |
| 1d `matrix7-dot` | Same dot count. 383,590 dots differ as printed, 7,218 after shifting ours 1 dot left: the screen is tied to the bed, and our job sits 1 dot right (next row). **0.3.0.13:** CorelDRAW's 1d pixels replayed into our driver give a file byte-identical to GL358's. |
| 1a `floyd` | Same dot count within 0.03 %. 1 % of dots differ, starting at shape edges (row 36, the right edge of a square) and spreading. **Fixed in 0.3.0.13** (GL358 diffuses the whole drawn area in one pass; colour → grey rounds): the replay of CorelDRAW's 1a pixels is byte-identical to GL358's file. |
| 3b `stamp` 0.3 mm | The shoulder steps differ: GL358 19/39/59/79 %, ours 26/39/59/73 %. Our rule was fitted at 250 dpi and still reproduces those captures; it doesn't hold at 500 dpi. Needs 3c (1.0 mm at 500 dpi) to refit. |
| every test | Our whole job is **1 dot (0.05 mm) right** of GL358's, vectors included; Y is exact. 2a's two files differ only in the start (`PA410` vs `PA411`): **Fixed in 0.3.0.15:** CorelDRAW draws the same pixels on both; GL358's Home offset is 491 dots, ours was 492 (found with `position.pdf`). |
| every raster test but 2a/3g | GL358 cuts **each row** to its burned bytes. **Fixed in 0.3.0.13**: first to last burned byte on a grid from the drawn area's left edge, runway each side, whole row a multiple of 8 bytes, each row from the end nearer the head. Fits every row of all 25 GL358 captures. |

## Results: second round, Windows 7, CorelDRAW, 2026-12-19 (driver 0.3.0.15)

| Test | Result |
|---|---|
| 1d `matrix7-dot` | **Byte-identical** to GL358. |
| 1a `floyd` | 927 dots differed at the right edge of the area (our fill bounds were a column wide). **Fixed in 0.3.0.18**: the same squares drawn as polygons now give GL358's file byte for byte. |
| 3b `stamp03`, 3c `stamp10` | Only shoulder levels differed. **Fixed in 0.3.0.18** with GL358's own rule (`curve[d × 14 / P + 1]`, P in whole dots): re-applied to GL358's files, byte for byte. |
| 3g `rotary50` | Rows, vectors, Y and `SC0,500,0,280` match. X differs by 473 dots and the design by a fraction of a dot: CorelDRAW maps the page differently on GL358's rotary device. **Open:** tick Rotary in "GL358 (file)" Printing Preferences, run `testrun caps`, send `testrun-caps.txt`. |
| `position` | Ours 1 dot right; **fixed in 0.3.0.15** (Home offset 491). |

## Results: third round, Windows 7, CorelDRAW, 2026-12-19 (driver 0.3.0.18)

| Test | Result |
|---|---|
| 1a `floyd`, 3b `stamp03`, 3c `stamp10` | **Byte-identical** to GL358's files. |
| `testrun caps` | GL358 reports the 635 × 458 mm bed for bed paper, rotary paper and its saved preferences (Rotary ticked). It never switches to a rotary page. 0.3.0.19 keeps the bed in rotary mode too (`[Rotary] Page=1` brings back the 440 mm × π·d page). |

3g with 0.3.0.19 (bed page in rotary): CorelDRAW stretched its 440 × 157 mm page onto our bed (ring 1137 × 2298 dots against GL358's 787 × 787), so GL358 does report the rotary page in a real job; caps just can't tick its Rotary box. **0.3.0.20 reports the rotary page again** (as 0.3.0.18). Still open: GL358's 3g sits 473 dots further right, and its design is a fraction of a dot different.

GL358's Rotary Offset is 0.00 mm. The 473 dots are GL358's `[MACHINE] LEN_MAX` (24 mm = 472 dots), which it
adds in rotary jobs too; **0.3.0.21** does the same.

3g with 0.3.0.21: start `PA1720,740` against GL358's `PA1721,741`. Rows, scale and `SC` match; our left and
top edges are one dot further out (right and bottom identical). GL358 reports the bed even with Rotary saved in
its Printing Preferences, so its rotary page was read from its code instead: GL358_MERUI.dll 0x40dbf7 makes it
diameter × 3.1416 rounded to µm (157,080 µm), as ours. GL358's printable size is rounded down from the exact size
(bed 9015 dots); MSPLOT's conversion truncated to 0.1 mm first (bed 9016, rotary 3091). **0.3.0.23** rounds
down like GL358: bed 12500 × 9015 (physical 12500 × 9016, exactly GL358's caps), rotary 8661 × 3092. The 1a and
1d replays stay byte-identical.

3g with 0.3.0.23: unchanged (still `PA1720,740` against `PA1721,741`). The design is not shifted but very
slightly larger on ours: left and top edges one dot further out, right and bottom identical, cut and engraving
alike, as if CorelDRAW scales its page onto GL358's rotary device by ~0.03–0.06 % less, about the page centre.
GL358 only reports its rotary page inside a job, so this isn't measurable with `testrun caps`. **Accepted as a
known difference** (≤ 0.05 mm, rotary only).

### Earlier: next prints (driver 0.3.0.18)

1. Tick **Rotary Fixture** (50 mm) in the Printing Preferences of "GL358 (file)", run `testrun caps`, send `testrun-caps.txt`, then untick it.
2. `testrun corel 1a 3b 3c`: our files should now be byte-identical to GL358's apart from the job name.

### Earlier: next prints (driver 0.3.0.13)

1. ~~`testrun caps`~~ done; the offset was our Home offset (0.3.0.15).
2. Reprint 1a, 1d, 3b and 3g (`testrun corel 1a 1d 3b 3g`): with 0.3.0.15 our files should match GL358's byte for byte except the job name and 3b's shoulder levels.
3. 3c (stamp, pitch 1.0 mm): a second 500 DPI point to refit the shoulder rule.
4. **Position:** open `tools/gditest/position.pdf` (10 mm square, top-left exactly at 20, 20 mm) and print it unmoved
   to both drivers, B/W defaults, as `pos-gl358.prn` / `pos-ogl.prn`. The square's left edge is at 393.7 dots, so the
   first burned column should be page x 394 (file x 886 in Home mode). Whichever driver is off by one is the one to fix.

Position, first try (Dec 19): GL358 burned the square at page x 392–588, y 392–588 (197 dots, so CorelDRAW
puts the edge at 392 in both axes). Ours: CorelDRAW said the page doesn't fit and sent nothing. After the
reinstall the printer's default paper was Letter; 0.3.0.14 defaults to the bed, as GL358 does.

`testrun caps` (Dec 19): both drivers report a 12500-dot printable width with no offset, so page geometry
doesn't explain the 1-dot X shift. GL358 reports a printable height of 9015 dots (ours 9016); Y already
matches. GL358 ignores a rotary paper size in the DEVMODE (its rotary page comes from its own Rotary
setting).

## 0. Install 0.3.0.12 and check nothing regressed

- [x] **Windows 11** (passed 2026-12-19)**:** run `install\install-test.ps1` as administrator. Then:
  `build\x64\release\gditest.exe "Open-GCCLaser Mercury (file)" basic.prn basic`, and the same for
  `grey`. gccview should lint both cleanly, and `greystep.py grey.prn` should put every square at
  its predicted level. (`tests/phase3/win11-gditest-*.prn` came from builds before dithering and the
  current colour weights, so the fills there differ by design.)
- [ ] **Windows 7:** install `OpenGCCLaser-test-driver-win7.zip` and print `greystep.svg` from
  CorelDRAW. The result should be identical to `tests/phase3/win7-grey/ogl-corel-grey-0309.prn`
  (25/25 squares matching GL358).

## 1. Halftone options (code only so far)

| Test | GL358 setting | `mercury.ini` | Why |
|---|---|---|---|
| [ ] `matrix4-bayer` | Dithering Matrix 4×4, Pattern Bayer | `Matrix=4`, `Pattern=BAYER` | a nested table at another size |
| [ ] `matrix8-bayer` | 8×8, Bayer | `Matrix=8`, `Pattern=BAYER` | one of the three tables that aren't nested |
| [ ] `matrix7-dot` | 7×7, Dot | `Matrix=7` | not nested, and an odd size (does the (x + 1) phase hold?) |
| [ ] `matrix6-corner` | 6×6, Corner | `Matrix=6`, `Pattern=CORNER` | Corner pattern |
| [ ] `matrix2-dot` | 2×2, Dot | `Matrix=2` | smallest size |
| [ ] `floyd` | Halftone Error Diffusion, Floyd | `Halftone=ERRDIF`, `Diffusion=FLOYD` | error diffusion |
| [ ] `stucki` | Error Diffusion, Stucki | `Halftone=ERRDIF`, `Diffusion=STUCKI` | |
| [ ] `jarvis` | Error Diffusion, Jarvis | `Halftone=ERRDIF`, `Diffusion=JARVIS` | |
| [ ] `contrast+` / `contrast-` | Contrast slider moved right / left (note the number) | `Contrast=` that number | checks the slider's units and sign |

What to look for: every dot should be the same. For error diffusion, rows with nothing on them may
show small differences near the shapes (see [SETTINGS.md](SETTINGS.md)). Anything else is a real
difference. Note which square and row it starts in.

## 2. Vector modes (code only so far)

Design: `tools/gditest/vectest.svg`. It has three nested rectangles drawn as hairlines in three pen colours
(green inner, red outer, blue middle, drawn in that jumbled order), a separate red circle, and one filled
black square so there's raster before the cuts. After opening it, set the outlines to Hairline.

| Test | GL358 Vector Function | `VectorMode=` | Expected |
|---|---|---|---|
| [x] `vec-normal` | Normal | `NORMAL` | cuts grouped by pen, drawing order kept within each pen |
| [ ] `vec-allraster` | All Raster | `ALLRASTER` | no `ESC%E` cuts; the hairlines appear in the raster |
| [ ] `vec-vector` | Vector Sorting | `VECTOR` | inner rectangle before middle before outer |
| [x] `vec-optimized` | Optimization Sorting | `OPTIMIZED` | nearest path first from the end of the raster, some paths reversed |

Compare the `SP`/`PU`/`PD` sequences in the `--dump` listings: the same order, start points and
directions.

## 3. Modes through the driver (the encoder is proven; the render path isn't)

- [x] `3d`: Dec 21 prints, 20 grey bars (5–100 %) from CorelDRAW in 3D Mode, pen power 50 %; GL358's at
  500 DPI, ours at 1000 DPI. Bars, widths and edges match (ours at half scale, to 1 dot). Levels:
  GL358 5 10 15 20 25 29 34 40 45 49 54 59 65 69 74 79 84 89 94 99; ours the same except 9, 14, 60, 80,
  85 for GL358's 10, 15, 59, 79, 84. Ours is `floor(d × 200 / 255)` (d = 255 − grey) × power / 100;
  `round(d × 199 / 255)` × power / 100 (GL358's 200 levels, 0..199, nearest) gives GL358's 20 exactly
  with the same greys, as do a few close variants. **0.3.0.50 uses it**: with CorelDRAW's greys for
  5 % steps (d = 13, 25, 38 … 255) it gives GL358's 20 levels, and the old rule gives our print's.
- [ ] `stamp`: `stamp.svg` (square, ring, thin bar, triangle) in Stamp Mode, Pitch 0.3 mm, then 1.0 mm. Compare the shoulder
  on every edge.
- [ ] `mirror`: `vectest.svg` with Mirror on.
- [x] `relative` and `center`: Dec 21 3D prints (3d-rel, 3d-ctr, each driver). Within each driver the rows are
  the same in all three modes; only the start differs. GL358 (500 DPI) rel 622, 351 and center −1123,
  −197; ours (1000 DPI) 1246, 703 and −2245, −393: twice GL358's, to 1–2 dots. Home: GL358 1113 = 622
  + 491 (LEN_MAX 24 mm + OFFSET 1 mm at 500 DPI), ours 2229 = 1246 + 983.
- [ ] `rotary50`: `rotary50.svg` (page 440 × 157.08 mm, design centred), Rotary Fixture on, diameter
  50 mm. Compare with GL358 (`SC0,500,0,280`, no park move at the end).

## 4. Open questions that need a new capture

Each needs only a GL358 print, with the one setting changed.

- [x] **Extra 32-dot block.** Solved without a print (Dec 19): it's the padding that makes every row a
  multiple of 8 bytes. `widths.svg` (4a) is still a useful check.
- [x] **Other DPIs in Home mode.** Dec 21 captures 250dpi and 1kdpi (a black square plus red, green
  and blue hairline squares). Park: 6495 and 25983 dots, 660 mm as at 500 DPI. The cut squares fit our
  Home offset (LEN_MAX and OFFSET each converted at the DPI and truncated: 245 at 250, 983 at 1000):
  their 1000-DPI X is 4 × the 250-DPI X + 4..7, where the offsets give + 3. The black square's raster
  starts about 10 dots (0.25 mm) further right at 1000 DPI than the cuts predict (+ 13 instead of + 3).
  Our driver (0.3.0.49, bw-250 / bw-1k, the page moved and PPI Auto): measured from each job's own
  start, the raster square and the three cut squares sit where GL358's do, to 1 dot at both DPIs (the
  rounding a moved page gives). So our raster-to-cut spacing at 1000 DPI is GL358's too.
- [x] **PPI 750.** Dec 21 captures ppi-350 … ppi-800 (redone with Apply; GL358's PPI is a number
  box): each file says its own value (`PI350`, `PI500`, `PI600`, `PI700`, `PI750`, `PI800`), and every
  `*U..R`, `*U..V`, `*M..F` frequency matches our formula; the rest of the job is unchanged. The old
  `PI700` for 750 was a value that hadn't been applied.
- [x] **Custom shoulder curve.** Dec 21 capture stamp1 (1000 DPI, pitch 0.30 mm, both bars moved).
  From the edge the shoulder burns 2, 2, 3, 5, 7, 11, 16, 32, 45, 60 % then full: by GL358's rule
  `curve[k × 14 / P + 1]` (P = 11 dots) curve entries 2, 3, 4, 6, 7, 8, 9, 11, 12, 13. GL358_MERUI's
  scroll-bar code (0x40cdb0: bar 1262 Curve 0..20, bar 1263 Length 1..15, page opens at 10 / 15) gives
  exactly these for Curve 13, Length 15, and no other setting does. Built in 0.3.0.45.
  Our driver's print of the same page (0.3.0.49, Dec 21, bars left at the default levels): same
  start, header and 630 rows, and every pixel (1.6 million) on the same shoulder level as GL358's,
  so only the level values (the bars) differ. A Curve 13 test job here comes out with Curve 13's
  values, so the bars reach the job.
- [x] **Cluster in Stamp mode.** Dec 21 capture stamp-cluster: GL358 burns two blocks one after
  the other (stamp1, Cluster off: one). 0.3.0.44 clusters the one-pen modes too. Our print
  (stamp-cluster1k, 0.3.0.49, page moved, bars at default): the same two passes, first a block
  590 dots wide and 591 rows, then the rest (630 rows), each edge within 1 dot of GL358's.
- [x] **Cluster in 3D, Error Diffusion and Invert.** Dec 21 358-cluster-* / ogl-cluster-*: 3D and ED match
  (same clusters and order, at twice the scale). Invert: GL358 inverts inside each cluster's box;
  fixed in 0.3.0.51 (PROGRESS.md).
- [ ] **Manual Color Fill** mode, **Enhance Dithering**, **Enhanced Vector**, **Without Home**,
  **Bottom Up**: one print each with the basic design, to learn what they send.
- [x] **Dec 20 captures (GL358, CorelDRAW, greystep / vectest / rotary50; not in the repo):**
  - **Without Home:** byte-identical to Home except that the final park move (`PR…;` before `PG`)
    is left out. The start is still `PA`.
  - **Bottom Up:** the same rows and dots, sent bottom row first (`PA` at the last row, `PR0,-1`
    steps); directions follow the usual rule, so the bottom row runs left to right.
  - **Invert:** the grey levels are inverted (255 − v) inside the bounding box of the raster, then
    dithered as usual: each bar's density becomes about 1 − its old density, and the blank parts of
    the box burn solid. Every row of the box is sent.
  - **Enhance (dithering):** adds dots at fixed 8×8 cell positions in the lighter levels (12,247
    dots on greystep, none removed): the second branch of NeedFillPattern (REBUILD_SCOPE.md).
  - **PPI 500** (global, as the Option tab's PPI): `PI500`, `*U284R`, `*U284V`, `*M5791F`, which our
    encoder already gives.
  - **Manual Color Fill** on vectest: byte-identical to B/W. vectest has no coloured fills, so this
    needs another print with filled coloured shapes.
  - **Rotary field 142.88 mm** (Tumblers.MER, rotary50): `SC0,600,0,577` (diameter only), no park.
  - The bottomup and penppi prints also had Enhance on; that doesn't change what they show.
  - **Implemented in 0.3.0.36** (all but Manual Color Fill); see PROGRESS.md.
  - **Manual Color Fill** (fill-bw / fill-color): three squares whose B/W grey levels (0.406, 0.891,
    0.297 dark) are those of green, blue and cyan. Each burns solid on the nearest default pen colour
    (3 green, 5 blue, 7 cyan), one pass per pen in pen order, one `%A` block with `SP` before each
    pass. Implemented in 0.3.0.38; the encoder replays fill-color byte for byte.
  - **Second batch (Dec 20, not in the repo):** Border, Cluster and the vector modes.
    - **Vector Sorting** (vectest): inside first: green, blue, outer red square, circle. Matches our
      rule (a path goes in front of the first earlier path whose box contains it).
    - **Optimization Sorting:** nearest start from where the raster leaves the head: blue, green,
      outer red, circle. Matches our greedy rule.
    - **All Raster:** the hairlines become 1-dot raster lines on their own pens: one pass per pen
      (1 black square, then 2, 3, 5), each pass's byte grid at its own left edge, as in Manual Color
      Fill. Our driver puts the whole page on one pen, so this differs.
    - **Cluster 10 / 20 mm** on the three-square Color Fill design: byte-identical to Cluster off.
      GL358's IsAddNewCluster (0x40a591) merges an object into an existing cluster of the same pen when
      0x40a3da says they're close, else starts a new one; one object per pen gives nothing to merge.
      The per-pen passes are those clusters. Needs a B/W capture with spaced objects (cluster.pdf).
    - **Border 10 / 20 mm** on the same design: identical to each other; the dots are the same as
      Border off but every row starts 4 dots earlier (blank in front). Ini: [BORDER] THICK_DEF 10000.
      Needs B/W and Stamp captures (cluster.pdf, stamp.pdf).
  - **Third batch (Dec 20, cluster.pdf / stamp.pdf, not in the repo):** the encoder replays all five.
    - **Cluster off** (B/W): squares A, B, C share rows (one block across all three), then D.
    - **Cluster on, 10 mm:** A + B (5 mm apart) burn as one block, then C (45 mm away) on its own,
      then D (30 mm below). Each block top to bottom with its byte grid at its own left edge; the
      head no longer crosses the 45 mm gap.
    - **Rule (GL358 code):** 0x40ca2b/0x40ca59 set the margin to distance / 2 in dots (X and Y DPI);
      0x40a3da grows both boxes by it and merges when they overlap (strict), so objects of the same
      pen closer than the distance join; IsAddNewCluster (0x40a591) re-checks a grown cluster against
      the rest, so chains merge. Cluster off uses a bed-sized margin: one cluster per pen, which is the
      per-pen pass seen in Color Fill and All Raster. Passes: pens 1..16 (0x40b492), clusters in order.
    - **Border:** B/W: the same dots, every row starting 4 dots earlier (as in the Color Fill print).
      Stamp: byte-identical to Border off. The thickness (10 or 20 mm) changes nothing in any print,
      so Border has no visible effect on this machine; not worth building beyond, maybe, the shift.
    - **Built in 0.3.0.41:** Cluster and one pass per pen. `gditest ... cluster page=bed` (Cluster off),
      `... cluster page=bed cluster` (10 mm) and `... fill page=bed color` are byte-identical to
      cluster-off, cluster-on10 and fill-color (after the job name). All Raster hairlines burn solid on
      their pen (`gditest ... pens page=bed allraster`: pens 1, 2, 3, 5 in turn, as vec-allraster).
      Laser checks: docs/LASER_TEST.md tests 5 and 6.
  - **Scaling (Dec 20, `scaling0` / `scaling +10-10`, stamp.pdf in B/W, Border on):** GL358 doesn't
    touch the job: ValidatePlotInfo (0x40c5f7) reports ScalRes = ((1000 + scale) x DPI + 500) / 1000 to
    GDI (505 x 495 dpi for +10 / -10), so the program draws the design 1.01 x 0.99 the size; the job
    still says 500 DPI. The Home X offset is worked out at ScalRes too (477 + 19 = 496). Check: the
    square's box at 1394 dots -> 1408 + 496 = 1904, minus Border's 4 = 1900 = GL358's row start; top
    row 2728 -> 2700; size 1574 x 315 -> 1590 x 312. The page in dots, the Cluster margin (0x40ca2b) and
    the park move use ScalRes as well.
    - **Built in 0.3.0.42** (park move left unscaled). `gditest ... box page=bed sx=10 sy=-10`: 505 x 495
      dpi, page 12625 x 8925, the box 397 x 195 dots; Scaling 0 unchanged (cluster / fill still match).
  - **Burned on the laser (Dec 20):** all of these plus the rotary field width passed
    docs/LASER_TEST.md on the user's machine (0.3.0.38 / 0.3.0.39).
- [x] **Per-pen PPI, Blow, Auto Focus**: not in GL358's Mercury dialog (the user checked); PPI is
  global. Nothing to capture.

## 5. First real job on the laser (Phase 6)

Our files are byte-identical to GL358's for every mode compared from CorelDRAW (dither, error diffusion,
stamp, vector order, start point), so the laser sees the same job GL358 would send. The plan keeps it that
way: every new job is checked as a file against GL358 first, and power comes up in steps.

**Design:** `tools/gditest/lasertest.pdf`: a 20 × 10 mm black box (engraved, pen 1) at 20, 20 mm and a
30 × 20 mm red hairline rectangle (cut, pen 2) around it at 15, 15 mm. Open it unmoved; set the red
outline to Hairline.

**A. Set up (once).** GCC's own "Mercury" printer on LPT1 isn't touched.
1. Check a GL358 job still runs from the "Mercury" printer as usual.
2. Add a second printer for our driver on the same port (admin Command Prompt):
   `rundll32 printui.dll,PrintUIEntry /if /b "Open-GCCLaser Mercury (LPT1)" /r "LPT1:" /m "Open-GCCLaser GCC Mercury LaserPro I"`
   "Open-GCCLaser Mercury (file)" stays for comparisons. Both read the same `mercury.ini`.
3. Set Paper to "Mercury bed 635 x 458 mm" in the new printer's Printing Preferences.

**B. File check.** Print `lasertest.pdf` to "GL358 (file)" and to "Open-GCCLaser Mercury (file)" with
GL358's pens set to match `mercury.ini`. `fc /b` the two files: only the job name may differ. If anything
else differs, stop and send both files.

**C. ~~Dry run at Power 0~~ — don't.** Found 2026-12-19: the machine shows 0 but **fires at what looks like
full power** when a pen is sent at 0 %, with GL358 and with our driver up to 0.3.0.23. From 0.3.0.24,
`Power=0` turns the pen off and nothing is sent with it, so a power-0 job doesn't move the head either. Go
straight to D at low power.

**D. Low power on scrap.** Pen1 and Pen2 at `Power=10` (speed unchanged, 50 %). Scrap material, focused,
air assist on by hand. Print to the LPT1 printer, then the same design from GL358 at the same settings
next to it (move the design 40 mm right in both). The two should look the same: box fill, rectangle,
position.

**Result (2026-12-19, 0.3.0.23):** B identical; D ran at 10 % from both drivers.

**E. Real settings.** Put your usual powers and speeds in `mercury.ini`, check one job as in B, then run it.
Keep using B for any new mode (3D, stamp, rotary) the first time.

Report: the B comparison (or the two files), what C did, a photo of D.
