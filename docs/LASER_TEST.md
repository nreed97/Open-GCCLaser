# Laser test pack

Burns the features added in 0.3.0.36–0.3.0.42 on the real machine (they match GL358's output in
every capture). Worth running again after a change to the raster or cut path. **Result (user's machine): tests 1–4 passed on Dec 20, tests 5–7 on Dec 21.** See the
table at the end. The designs are in `tools/gditest` (`laser-*.svg` and `.pdf`).
All of them are small and sit near the top-left of the bed.

## Before you start

- Install driver 0.3.0.42 (0.3.0.36–0.3.0.38 save the rotary field width as 10 mm) and print to the **Open-GCCLaser** printer (not GCC's own "Mercury" one).
- Use scrap material and powers you'd use for a light mark on it. Stay at the machine for every job.
- Pen Setting: check the pen colours are GL358's defaults: pen 1 black, 2 red, 3 green, 5 blue,
  7 cyan. (A pen at 0 % is switched off in this driver, so it doesn't fire.)
- Open each PDF in CorelDRAW with **File > Open**, so the page size and positions are kept.
- Start each job from Option Setting with **Black & White** mode and nothing else switched on, unless
  the step says otherwise.

## 1. Several separate cuts (`laser-cuts.pdf`)

Six red hairline shapes in a row (squares, circles, a triangle). This checks the 0.3.0.36 fix that
affects every job with more than one cut.

- Set Outline = Hairline on all six after opening. Pen 2 at a light marking power.
- Print.
- **Look for:** all six shapes complete and closed, each where it is on the page, no stray lines
  between them, and the head jumping between shapes with the laser off.

## 2. Manual Color Fill (`laser-fill.pdf`)

Four 15 mm squares: black, green, blue, cyan.

- Option Setting: **Manual Color Fill**.
- Pen Setting: give the four pens clearly different powers so you can tell them apart, for example
  pen 1 your normal mark, and pens 3, 5 and 7 low, medium and high.
- Print.
- **Look for:** each square engraved solid (no dither pattern), its darkness following its pen's power,
  and the machine engraving them one pen at a time (pen 1, then 3, 5, 7).

## 3. Raster options (`laser-grey.pdf`)

Five grey squares (20–100 % dark) in a red hairline frame. Set the frame's Outline = Hairline. Print it
five times, moving the material (or the design on the page) between runs:

| Run | Setting | Look for |
|---|---|---|
| a | none (Raster Setting: Dithering on, 8×8 Dot) | five grey steps, frame cut around them; the head parks at the end as usual |
| b | Option Setting → **Invert** | light and dark swapped: the pale square burns darkest, the black one stays bare, the gaps between squares burn solid; frame unchanged |
| c | Raster Setting → **Enhance** (Dithering 8×8) | the same steps as run a, a little finer and smoother |
| d | Advance Setting → **Bottom Up** | the same result as run a, but the engraving starts at the bottom row and works upwards |
| e | Advance Setting → Position Mode **Without Home** | the same result as run a; at the end the head stays where it finished instead of moving to the park position |

## 4. Rotary field width (`laser-rotary.pdf`)

A black 20 mm box inside a red 40 mm hairline square. The PDF's page is 142.88 × 157.08 mm (a 50 mm
cylinder); the driver's page follows the diameter you set, so the design is re-centred on it.

- Fit the rotary attachment with a scrap cylinder (a glass or tumbler works).
- **Measure its diameter** where the design will go: wrap a paper strip round it, mark the overlap,
  and divide that length by 3.14. Tapered items: measure at the engraving height.
- Paper / Rotary: Rotary on, **Diameter = the measured diameter**, **Field width 142.88 mm**, and the
  page box ticked. (Or load your `Tumblers.MER` and then set the diameter.) Reopen the dialog and check
  the field width still says 142.88.
- Open the PDF (File > Open), Ctrl+A, P to centre it on the driver's page, set the square's Outline =
  Hairline, print.
- A wrong diameter stretches only the direction around the cylinder, by real ÷ set diameter: the
  first run used 50 mm on an 88.4 mm (3.48 in) glass and came out 1.77 times too long around it.
- **Look for:** the box and the square in proportion (square, not stretched round the cylinder), the
  box centred in the square, and no move to the park position at the end.

## 5. Cluster (`cluster.pdf`, 0.3.0.41)

Four black 10 mm squares: A, B 5 mm to its right, C 45 mm further right, D 30 mm below A.

- Advance Setting: tick **Cluster**, Distance 10 mm. Print.
- **Look for:** A and B engraved together first, then C on its own, then D. The head shouldn't sweep
  across the 45 mm gap between B and C on every line.
- Optional: print again with Cluster off: A, B and C engrave together, row by row across all three
  (GL358 does the same).

## 6. All Raster (`laser-allraster.pdf`, 0.3.0.41)

A black 10 mm square and three nested hairline squares: red (pen 2), blue (pen 5), green (pen 3).

- Set the three outlines to Outline = Hairline. Advance Setting: Vector Function **All Raster**. Print.
- **Look for:** no cuts. The black square engraves first (pen 1), then the red outline, then green,
  then blue, each a solid engraved line at its own pen's power (the green one too, not dotted).

## 7. Scaling (`laser-cuts.pdf`, 0.3.0.42)

- Use test 1's six red hairline shapes. Advance Setting: Scaling X **+50**, Y **0** (5 % wider). Print.
- **Look for:** each 15 mm square measures about 15.75 mm across and still 15 mm top to bottom; the
  row of shapes is about 5 % longer than in test 1. The shapes also move away from home by 5 % of
  their distance from it (the whole page is stretched, as in GL358). Set Scaling back to 0 afterwards.

## Results (Dec 20–21, drivers 0.3.0.38–0.3.0.42)

| Test | Result |
|---|---|
| 1 Several cuts | Pass |
| 2 Manual Color Fill | Pass |
| 3a Grey steps | Pass |
| 3b Invert | Pass: one continuous strip with light and dark swapped and the gaps solid, as GL358's own Invert output |
| 3c Enhance | Pass |
| 3d Bottom Up | Pass |
| 3e Without Home | Pass |
| 4 Rotary field width | Pass with 0.3.0.39 (0.3.0.36–0.3.0.38 saved the field width as 10 mm) and the glass's real diameter (88.4 mm) |
| 5 Cluster | Pass (Dec 21, 0.3.0.42) |
| 6 All Raster | Pass (Dec 21, 0.3.0.42): outlines burned, very faint on the test wood (GL358's job too). GL358 puts these CorelDRAW colours on pen 1 as grey; 0.3.0.43 does the same |
| 7 Scaling | Pass (Dec 21, 0.3.0.42): 5 % wider, and moved ~9 mm further from home, as expected |

## What to send back

For each test: OK, or what went wrong (a photo helps). If anything looks wrong, print the same job to
the "Open-GCCLaser Mercury (file)" printer as well and send that `.prn`, so the job can be checked
exactly.
