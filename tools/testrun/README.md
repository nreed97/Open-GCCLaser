# testrun: the comparison prints, automated

`testrun.exe` runs the tests in [docs/TEST_PLAN.md](../../docs/TEST_PLAN.md) §0–4 without CorelDRAW. For each
test it draws the design itself and prints it twice, to files:

- **GL358:** it opens GL358's own settings dialog. You change the one setting it names and press OK.
  The result is saved as `<code>-gl358.prn`, with GL358's settings block saved next to it as
  `<code>-gl358.devmode`, for decoding GL358's settings later.
- **Ours:** it writes the test's settings into `mercury.ini` and prints `<code>-ogl.prn`. When it
  finishes, or if you press Ctrl+C, it puts `mercury.ini` back the way it was. A copy is kept as
  `mercury.ini.orig` in the output folder.

The test codes (0a, 1a … 4a) are the same as in the test list.

## Safety

- Every job is printed with an output file name, so nothing is sent to a port.
- GL358 is only used through a separate printer called **"GL358 (file)"** on the `FILE:` port.
  `setup` creates it. If that printer's port isn't a file port, the runner refuses to run.
- GCC's real printer is only read: `setup` reads its driver name. Nothing is ever printed to it, and
  its settings are never changed.

## GL358 and the spooler

GL358 crashes the Windows 7 spooler (in `msvcrt.dll`) when it renders a spooled job that didn't come
from CorelDRAW. So "GL358 (file)" is set up with **advanced printing features off**. GL358 then
renders inside `testrun.exe` instead of the spooler: if it still crashes, only testrun dies, and it puts
`mercury.ini` back first. If you made "GL358 (file)" with an earlier testrun, run `testrun setup` again
to change it. If testrun crashes on a GL358 print, send `testrun.log` and the Application event-log
entry.

If the spooler does crash, clear the queue before starting it again (admin Command Prompt):
`net stop spooler`, `del /q C:\Windows\System32\spool\PRINTERS\*`, `net start spooler`.

## Use (Windows 7, in the unzipped `tools` folder)

The exe asks for administrator rights, because it has to write `mercury.ini` in the driver folder.

1. Once: `testrun setup "<name of GCC's printer>"`. This adds "GL358 (file)" using GL358's driver.
2. Run the tests:
   - `testrun run`: all of them, into `.\testrun-out`
   - `testrun run star`: only the ★ ones
   - `testrun run 1`: section 1 only
   - `testrun run 1a 2b`: just those two
   - `testrun run D:\prints star`: a different output folder
3. Follow the prompts. Before each GL358 print it says what to change, for example
   `Vector Function: Optimization Sorting`. Press Enter, change that one setting in the dialog, and
   press OK. Press Cancel to skip GL358 for that test.
4. Send back the whole output folder (the `.prn` files, the `.devmode` files and `testrun.log`).

`testrun list` shows the tests. `testrun run <folder> --no-dialog` prints every test with GL358's
defaults and asks nothing. That's only for checking the runner itself works.

**Notes:**
- Each GL358 dialog starts from the "GL358 (file)" printer's defaults, so one test's change shouldn't
  carry over to the next. The pen table might be the exception: if GL358 keeps pen powers between jobs,
  set pen 1 back to 50 % after 3a. The runner reminds you.
- In 1i (contrast), it asks for the number the slider showed and uses that number for our driver.
- The designs match the SVGs in `tools/gditest` (`vectest`, `gradient3d`, `stamp`, `rotary50`,
  `widths`) and `gditest grey`.
