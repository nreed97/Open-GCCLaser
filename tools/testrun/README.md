# testrun: the comparison prints, half automated

`testrun.exe` helps with the tests in [docs/TEST_PLAN.md](../../docs/TEST_PLAN.md) §0–4. The test codes
(0a, 1a … 4a) are the same as in the test list.

**GL358 is never driven by testrun.** On Windows 7, GL358 crashes the print spooler (in `msvcrt.dll`)
whenever anything but CorelDRAW prints through it. That happened with gditest, and with testrun even with
advanced printing features turned off. So GL358's side is always printed from CorelDRAW by hand.

## `testrun corel`: step through the tests in CorelDRAW (both drivers)

For each test, testrun:

1. names the design to open (`greystep`, `vectest`, `gradient3d`, `stamp`, `rotary50`, `widths`: the
   `.cdr` you saved, or the `.pdf`/`.svg` in `tools/gditest`). Use the same file for both drivers.
2. says what to change in **GL358's Properties** (in CorelDRAW's print dialog) and the file name
   `<code>-gl358.prn`;
3. writes the test's settings into **our** `mercury.ini`, so for our printer you change nothing and save
   as `<code>-ogl.prn`;
4. waits. Press Enter when both are printed (`s` skips, `q` stops). It waits for our queue to empty, puts
   `mercury.ini` back, and says whether both files are in the output folder.

Print with **Print to file** ticked and save into the folder testrun shows (`testrun-out` next to the
exe unless you give another). For 1i it asks for the number GL358's Contrast slider shows and uses that
for our driver.

## `testrun run`: our side only, automatically

Draws each design itself and prints it through our printer only, to `<code>-ogl.prn`. It's a quick check
that our driver handles every test. These files aren't for comparing with GL358's, because CorelDRAW's
version of the design isn't placed identically.

## Use (Windows 7, in the unzipped `tools` folder)

The exe asks for administrator rights, because it writes `mercury.ini` in the driver folder. From an
admin PowerShell, put `.\` in front (`.\testrun corel star`); from an admin Command Prompt, just
`testrun corel star`.

- `testrun corel`: all tests, into `.\testrun-out`
- `testrun corel star`: only the ★ ones
- `testrun corel 1`: section 1 only
- `testrun corel 1a 2b`: just those two
- `testrun corel D:\prints star`: a different output folder
- `testrun run …`: the same selectors, our side only
- `testrun list`: the tests, their designs and GL358 settings

Send back the whole output folder (the `.prn` files and `testrun.log`).

## Safety

- testrun never prints through GL358 and never touches GCC's real printer.
- `testrun run` prints only to "Open-GCCLaser Mercury (file)", always with an output file name, so
  nothing is sent to a port.
- `mercury.ini` is put back when testrun finishes, on Ctrl+C and when its window is closed. A copy is
  kept as `mercury.ini.orig` in the output folder; copy it back by hand if anything goes wrong.
- The "GL358 (file)" printer that earlier versions' `testrun setup` made is only used by `testrun caps`
  (which prints nothing). Keep it for that; nothing else uses it.

If the spooler does crash, clear the queue before starting it again (admin PowerShell):
`Stop-Service Spooler`, `Remove-Item C:\Windows\System32\spool\PRINTERS\* -Force`,
`Start-Service Spooler`.

## `testrun caps`: page geometry

Prints the page size, printable area and offsets that "GL358 (file)" and our printer report, for the
bed and the rotary page, and with each printer's own saved Printing Preferences (tick GL358's Rotary
box there first to see its rotary page), and saves them in `testrun-caps.txt`. It only opens device contexts: nothing
is printed or spooled, and GCC's real printer isn't opened.
