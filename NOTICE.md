# Notice

Open-GCCLaser's own code and documentation are under the MIT License in [LICENSE](LICENSE).
The following are **not** covered by that license.

## Microsoft MSPLOT sample

The driver is built on Microsoft's MSPLOT plotter driver sample. That code is Copyright (c) Microsoft
Corporation and MIT-licensed; its license is in [src/LICENSE-MSPLOT.txt](src/LICENSE-MSPLOT.txt).

## Material derived from GCC's GL358 driver

None of GCC's driver code is in this repository, and GCC's driver files must not be added to it. The
Mercury layer is new code, written by studying how GCC's GL358 v3.58 driver behaves so that the
laser can be used from current Windows. The items below come from GCC's files or software. They are
included only so the driver can work with the machine. They are not covered by the MIT License, and no
rights in them are granted:

- `src/plotter/gl358_screens.h`: GL358's ordered-dither tables, read from `GL358_MER.dll` by
  `tools/re/screens.py`.
- Print files made by GL358, kept as test references: `tests/golden/`, `tests/rotary/` and
  `tests/phase3/win7-*/` (the files from GL358, and their previews).
- `docs/re/`: analysis notes generated from GCC's DLLs (function lists, strings and dialog layouts).

## Trademarks

GCC, LaserPro and Mercury are trademarks of GCC (Great Computer Corp.). They are used only to say
which machine this driver works with. This project is not affiliated with or endorsed by GCC.
