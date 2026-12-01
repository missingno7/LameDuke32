# LameDuke32 module

LameDuke32 runs the December 1994 LameDuke prototype on the shared Build engine
and frontend. The game lives in [src](src) and Windows resources are in
[rsrc](rsrc). Build the game with the `lameduke` GNU Make target. See the
[root README](../../README.md#lameduke32) for game and editor setup.

The reconstructed engine and game live in
[tools/lameduke/oracle](../../tools/lameduke/oracle) for validation.
See the [validation tools](../../tools/lameduke/README.md) for oracle builds,
replay and live checks. The [architecture notes](../../docs/lameduke/ARCHITECTURE.md)
describe the module and oracle boundaries.

## Oracle validation

Build the oracle with the opt-in `lameduke-reference` make target.

The headless renderer still executes the renderer calls that can affect game
state. Demo playback follows the recorded 120 Hz frame/timer cadence and writes
an `LDV0001` sparse state trace. The trace records the effective eight-byte
input at each simulation return; the comparator also validates that input
against the supplied DMO.

Sweep the 29 playable version-5 boards:

```powershell
& C:\msys64\mingw64\bin\python.exe tools\lameduke\run_map_sweep.py `
  --exe .\lameduke32-reference.exe --assets D:\Games\LameDuke `
  --output obj\lameduke\map-sweep
```

Run the eight shipped demos and save one state trace and timer schedule per
recording:

```powershell
& C:\msys64\mingw64\bin\python.exe tools\lameduke\run_demo_suite.py `
  --exe .\lameduke32-reference.exe --assets D:\Games\LameDuke `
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

## Bootstrap validation history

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
is in [BUILDLIC.TXT](../../tools/lameduke/oracle/engine/BUILDLIC.TXT).

The authoritative behavioral evidence and DOS capture procedures remain in
the separate, read-only `D:\Prog\lameduke_recon` checkout. Its
`docs/ANCESTRY.md`, `docs/BEHAVIOUR_EXE.md`, and `tools/exe/README.md` document
source provenance, observed behavior and reference captures. Native validation
tool arguments are described in [`tools/lameduke/README.md`](../../tools/lameduke/README.md);
the comparator is [`compare_native.py`](../../tools/lameduke/compare_native.py)
and schedule checker is [`replay_schedule.py`](../../tools/lameduke/replay_schedule.py).
Native platform and validation interfaces are in
[`include/ld_platform.h`](../../tools/lameduke/oracle/include/ld_platform.h) and
[`include/ld_validation.h`](../../tools/lameduke/oracle/include/ld_validation.h).
