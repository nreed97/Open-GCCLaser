# Open-GCCLaser

A 64-bit Windows printer driver for the **GCC Mercury LaserPro I** CO2 laser, to replace GCC's
32-bit-only GL358 v3.58 driver (Windows 2000/XP era).

GL358 is a GDI plotter driver built on Microsoft's MSPLOT sample, so this project starts from
MSPLOT (MIT-licensed, `src/LICENSE-MSPLOT.txt`) and adds GCC's laser protocol on top.

## Status

- **Protocol:** decoded from real captures. See [docs/REBUILD_SCOPE.md](docs/REBUILD_SCOPE.md) §2.
- **Plan:** [docs/OPTION_B_NATIVE_DRIVER_PLAN.md](docs/OPTION_B_NATIVE_DRIVER_PLAN.md).
- **Phase 1 (nearly done):** stock MSPLOT builds for x64, installs test-signed on Win11, and prints HP-GL/2 + RTL. Builds for x64 and x86 (`build.cmd x86`); a Windows 7 package is in `install/`.

## Build

Needs Visual Studio 2022 Build Tools (MSVC v143) and Windows SDK 10.0.22621. No WDK.

```
build.cmd            # release
build.cmd debug
build.cmd x86          # 32-bit (Windows 7 32-bit test machine)
```

Output goes to `build\x64\<config>\`: `oglplot.dll` (render), `oglplui.dll` (UI), `plotgpc.exe` (PCD compiler).

## Tools

- `tools/gccview/gccview.py FILE.prn [--png OUT] [--dump]` decodes, lints and previews a GL358 print file.
- `tools/re/xref.py` is a capstone helper used to read the original DLLs.

`tests/golden/` holds captures from the original driver. The original GCC driver files aren't in this repo.
