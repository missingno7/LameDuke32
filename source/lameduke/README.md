# LameDuke32 bootstrap

LameDuke32 is a native port of the December 30, 1994 LameDuke prototype,
integrating the shared NBlood runtime. It keeps the original version-5 game
records, CON interpreter, simulation and indexed software renderer. Window,
events, relative mouse, presentation, host counters and AudioLib are shared
services. The temporary Windows path resolver still awaits VFS integration.

The port is an early prototype. It currently builds as **Windows x86** because
the reconstructed game stores pointers in 32-bit `long` values and in packed
records. The build checks these widths. There is no complete 64-bit game yet;
isolated SDL host/input/presentation checks already run as Windows x64.
Original game files are loaded directly from a data directory. The port does
not convert or modify those source assets; runtime writes go to the separate
user directory.

The v5 world records now have one fixed-width definition and explicit
little-endian production board codecs. Their portable tests run on Windows
x86/x64 and Linux LP64. This does not make pointer-bearing game state portable;
see the [state migration contract](../../docs/lameduke/PORTABLE_STATE.md).
CON and actor cells now maintain explicit reference identity without changing
the original values. The full canonical exporter and remaining live-reference
migrations still precede the x64 game and native save format.

## Build on Windows

The shared GNUmakefile/Common.mak build uses MSYS2 MinGW-w64 i686 GCC at
`C:\msys64\mingw32\bin\gcc.exe` with its matching `g++.exe`, GNU Make and Python at
`C:\msys64\mingw64\bin\python.exe`. From the repository root:

```powershell
& C:\msys64\mingw64\bin\python.exe -B tools\build_lameduke.py
```

The Python entry point invokes the common make component graph and retains the
regression harness commands below. It has no separate product compiler recipe.
`LAMEDUKE_MAKE` can select a host GNU Make executable. Direct invocation is:

```powershell
$env:PATH = 'C:\msys64\mingw32\bin;' + $env:PATH
& C:\msys64\mingw64\bin\mingw32-make.exe lameduke32 `
  CC=C:/msys64/mingw32/bin/gcc.exe CXX=C:/msys64/mingw32/bin/g++.exe `
  PYTHON=C:/msys64/mingw64/bin/python.exe SHELL=cmd.exe HAVE_SH=0
```

The selected executable is published as `lameduke32.exe`. Objects, component
configuration and the product/receipt for each profile live under
`obj/lameduke/native32/{debug,release}/`; the selected receipt is also published
as `obj/lameduke/build.json`. `--release` selects optimized output, and
`--compile-only` compiles without linking. Configuration changes invalidate
objects; switching profiles reuses their separate objects and publishes the
correct executable. `--clean`/`cleanlameduke` remove only native32/native64 build
profiles, preserving archived validation evidence and service-pilot receipts:

```powershell
& C:\msys64\mingw64\bin\python.exe -B tools\build_lameduke.py --release
& C:\msys64\mingw64\bin\python.exe -B tools\build_lameduke.py --compile-only
& C:\msys64\mingw64\bin\python.exe -B tools\build_lameduke.py --clean
```

Arithmetic/raster contracts, input, timing and asset-overlay isolation have
dedicated checks:

```powershell
& C:\msys64\mingw64\bin\python.exe tools\build_lameduke.py --test-primitives
& C:\msys64\mingw64\bin\python.exe tools\build_lameduke.py --test-platform
& C:\msys64\mingw64\bin\python.exe tools\build_lameduke.py --test-compat
& C:\msys64\mingw64\bin\python.exe -B tools\build_lameduke.py --test-player-rays
& C:\msys64\mingw64\bin\python.exe tools\build_lameduke.py --test-live
& C:\msys64\mingw64\bin\python.exe tools\build_lameduke.py --test-attract
& C:\msys64\mingw64\bin\python.exe tools\build_lameduke.py --test-attract-assets D:\Games\LameDuke
& C:\msys64\mingw64\bin\python.exe tools\build_lameduke.py --test-input
# Opens real audio devices with a hidden test window:
& C:\msys64\mingw64\bin\python.exe tools\build_lameduke.py --test-audio-assets D:\Games\LameDuke
& C:\msys64\mingw64\bin\python.exe -B tools\lameduke\test_v5_io.py --assets D:\Games\LameDuke
& C:\msys64\mingw64\bin\python.exe -B tools\lameduke\test_animation_state.py
```

## Run

Pass `--data` a directory containing the original game data. Keep `--userdir`
in a writable location outside that data directory.

Start the original attract sequence, then press Escape for the original menu:

```powershell
.\lameduke32.exe --data D:\Games\LameDuke --userdir obj\lameduke\user
```

With no map or demo override, startup loads `MYDEMO_1.DMO` and cycles
1, 2, 3, 4, 5, 6, 7, 0, as the original executable does. The original new-game,
episode and skill menus enter gameplay; quitting to the main menu restarts
attract playback. This uses the historical game handlers. A shared native
launcher and user-map browser remain later infrastructure work.

Load and render a map headlessly, then write a PPM screenshot from the indexed framebuffer:

```powershell
.\lameduke32.exe --data D:\Games\LameDuke --userdir obj\lameduke\user `
  --load-map L1.MAP --validate-map --headless --screenshot L1.ppm
```

The screenshot is written inside `obj\lameduke\user` because output paths are
resolved against `--userdir`.

Play a shipped demo with the controlled timer and offscreen renderer:

```powershell
.\lameduke32.exe --data D:\Games\LameDuke --userdir obj\lameduke\demo-user `
  --demo D:\Games\LameDuke\MYDEMO_0.DMO --headless
```

Export native simulation state after each demo step and the frame/timer
schedule for comparison:

```powershell
.\lameduke32.exe --data D:\Games\LameDuke --userdir obj\lameduke\demo-user `
  --demo D:\Games\LameDuke\MYDEMO_0.DMO --headless --debug `
  --state-out demo-0.ldv --schedule-out demo-0.tsv
```

The trace and schedule are written inside `obj\lameduke\demo-user`.

`--debug` selects the original `/d` game behavior used by the reference DOS
captures. `--steps N` limits demo playback to a prefix for shorter debugging
runs. `--sound` enables shared AudioLib VOC mixing and MIDI sequencing through
native SDL PCM and Windows MME MIDI drivers. `--headless` disables audio even with `--sound`;
use the explicit real-device test above for audio coverage. `--help` lists
the current command-line options. Interactive runs use the shared SDL2 window,
event and relative-mouse services and save historical user settings in
`--userdir` on normal exit, pending shared configuration integration.
The game and original menus capture relative motion while focused; switching
away or minimizing releases the desktop cursor. Returning
restores capture without carrying a held button into a menu selection. Original
mouse sensitivity, turn/forward behavior and menu cursor remain in the game.
Interactive play uses 30 paired simulation/render updates per second on a
120 Hz game clock, independently of `--sound`. `--trace` logs session frame
clocks. An explicit `--load-map L1.MAP --steps 60` runs two seconds of live
frames for a pacing check. Default attract playback uses recorded input tics
on the real 120 Hz clock, with event pumping between due frames. `--steps N`
limits presented frames for this interactive session, including headless runs.
Explicit `--demo` validation uses its separate controlled clock: visible
playback is paced; headless playback omits wall-clock waiting while retaining
the same simulation/render schedule.

## Validation

The headless renderer still executes the renderer calls that can affect game
state. Demo playback follows the recorded 120 Hz frame/timer cadence and writes
an `LDV0001` sparse state trace. The trace records the effective eight-byte
input at each simulation return; the comparator also validates that input
against the supplied DMO.

Sweep the 29 playable version-5 boards:

```powershell
& C:\msys64\mingw64\bin\python.exe tools\lameduke\run_map_sweep.py `
  --exe .\lameduke32.exe --assets D:\Games\LameDuke `
  --output obj\lameduke\map-sweep
```

Run the eight shipped demos and save one state trace and timer schedule per
recording:

```powershell
& C:\msys64\mingw64\bin\python.exe tools\lameduke\run_demo_suite.py `
  --exe .\lameduke32.exe --assets D:\Games\LameDuke `
  --output obj\lameduke\demo-suite
```

To compare those traces against original DOS captures, add
`--reference-work D:\Prog\lameduke_recon\build\workers\audit-rerun2\exe` when that read-only
reconstruction work tree contains the required calibration and `replay\cert0`
through `replay\cert7` captures. For one trace, the lower-level comparator is:

```powershell
& C:\msys64\mingw64\bin\python.exe tools\lameduke\compare_native.py `
  obj\lameduke\demo-suite\demo-0\user\state.ldv `
  D:\Games\LameDuke\MYDEMO_0.DMO `
  D:\Prog\lameduke_recon\build\workers\audit-rerun2\exe\replay\cert0\o `
  --reference-work D:\Prog\lameduke_recon\build\workers\audit-rerun2\exe `
  --output obj\lameduke\demo-suite\demo-0\comparison.json
```

`tools/lameduke/replay_schedule.py` reads the exported TSV schedule and checks
its frame/cursor/clock structure. The original capture format, recording
inventory and DOS harness instructions are documented in the separate
`lameduke_recon` checkout under `tools/exe/README.md` and
`docs/BEHAVIOUR_EXE.md`.

## Current status

The native build loads and renders all **29 version-5 maps**. All **eight
shipped demos** complete, including the 640×350 map view. Their complete
frame/cursor/clock/IRQ schedules match the accepted DOS captures. Demo 3 also
matches all 92 audited state extents for its full recording. The other seven
still fail full-state comparison; no sprite fields or other ranges are
excluded in strict mode. Ordinary hidden LASERSITE misses now use explicit
native coordinates while retaining sprite allocation and lifetime. The
optional `--allow-cosmetic` validation policy classifies only the reviewed
hidden-marker coordinate/size fields and their proven retained free-slot
values; all gameplay fields stay strict. Raw reports remain available.
Shared-infrastructure integration has begun with the Windows mouse service.
Shared AudioLib now supplies native effects/MIDI through an adapter retaining
LameDuke's four-voice priorities, oldest-voice replacement and legacy handles.
The separate pilot remains an isolated service check. See
[AUDIO.md](../../docs/lameduke/AUDIO.md) for the original semantics, bootstrap
fixes and deliberate native audio presentation choices.
Of 75 unique additional recordings, 52 are strict-equal and 18 cosmetic-only.
Five retain raw DOS differences caused by original undefined behavior. Native
rules lock crane translation, define missed pistol wall outputs and omit invalid-start
laser markers; they do not emulate stale stack contents or invalid addresses.
Every raw field remains reported. See
[the per-case decisions](../../docs/lameduke/UNDEFINED_BEHAVIOR.md) and the
validation notes for the evidence and cross-build determinism checks. Shared
filesystem/search-path integration is the next infrastructure boundary.
The comparison profile uses the original `/d` debug behavior and disables
audio, matching the accepted reference captures.

The pinned bootstrap results are in
[VALIDATION.md](../../docs/lameduke/VALIDATION.md). The original camera-index
alias is now explicit and removes demo 0's later actor-animation difference.
The original narrow-return/wide-test behavior of `checkhitceiling` is also
explicit; it removes demo 6's later world, actor, player and RNG differences.
The sliding-door `wall[-1]` alias is represented explicitly too; all five
additional L4 Jellyfish captures now compare fully strict equal.
Potential reconstruction issues and original-bug evidence are kept in
[RECON_FEEDBACK.md](../../docs/lameduke/RECON_FEEDBACK.md).

See [the architecture notes](../../docs/lameduke/ARCHITECTURE.md) for the
native module layout and [the compatibility record](../../docs/lameduke/COMPATIBILITY.md)
for known stack-dependent values, renderer side effects and invalid-index
behavior. Reconstructed source provenance is indexed in
[`SOURCE.json`](../../docs/lameduke/SOURCE.json); the historical engine license
is in [BUILDLIC.TXT](engine/BUILDLIC.TXT).

The authoritative behavioral evidence and DOS capture procedures remain in
the separate, read-only `D:\Prog\lameduke_recon` checkout. Its
`docs/ANCESTRY.md`, `docs/BEHAVIOUR_EXE.md`, and `tools/exe/README.md` document
source provenance, observed behavior and reference captures. Native validation
tool arguments are described in [`tools/lameduke/README.md`](../../tools/lameduke/README.md);
the comparator is [`compare_native.py`](../../tools/lameduke/compare_native.py)
and schedule checker is [`replay_schedule.py`](../../tools/lameduke/replay_schedule.py).
Native platform and validation interfaces are in
[`include/ld_platform.h`](include/ld_platform.h) and
[`include/ld_validation.h`](include/ld_validation.h).
