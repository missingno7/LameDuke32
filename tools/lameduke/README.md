# LameDuke32 validation tools

## Product and test oracle builds

The `lameduke` make target produces the shared-engine `lameduke32.exe` from
`source/lameduke/src` and `rsrc`. The reconstructed
[test oracle](oracle) builds through the opt-in `lameduke-reference` test
target. The Python wrapper invokes that target and the component tests.
The oracle supports headless replay and map validation. Live regression and
scene capture tools select the test path with `--live-test`.

```powershell
$env:PATH = 'C:\msys64\mingw64\bin;' + $env:PATH
$makeOptions = @('SHELL=cmd.exe', 'HAVE_SH=0',
  'CC=C:/msys64/mingw64/bin/gcc.exe', 'CXX=C:/msys64/mingw64/bin/g++.exe')
New-Item -ItemType Directory -Force obj/lameduke-module-debug
mingw32-make -j8 lameduke RELEASE=0 obj=obj/lameduke-module-debug lameduke_game_output_dir=obj/lameduke-module-debug/ @makeOptions
mingw32-make -j8 lameduke RELEASE=1 obj=obj/lameduke-module-release @makeOptions
python -B tools\build_lameduke.py --cc C:/msys64/mingw64/bin/gcc.exe --release
```

The wrapper publishes `lameduke32-reference.exe`. Reference objects,
configuration, executables and receipts live under
`obj/lameduke/reference/native{32,64}/{debug,release}/`. The selected
reference receipt is also published as `obj/lameduke/reference/build.json`.
`--clean` clears the reference build profiles and preserves archived evidence.

## Module checkpoint

Use a Python installation with NumPy, Pillow and SciPy for the full gate.
The example uses the Windows Python alias to select it independently of the
MinGW build tools.

```powershell
& "$env:LOCALAPPDATA\Microsoft\WindowsApps\python.exe" -B tools\lameduke\run_checkpoint.py module `
  --debug-exe obj/lameduke-module-debug/lameduke32.exe `
  --release-exe ./lameduke32.exe --oracle ./lameduke32-reference.exe `
  --assets D:/Prog/lameduke_recon/assets `
  --reference-work D:/Prog/lameduke_recon/build/workers/exeval/f2 `
  --output-root obj/checkpoints/module --jobs 6 --framebuffer-check --live-diff
```

The module gate requires four successful replays of all eight shipped demos
and 75 unique additional recordings. Debug and release must match canonical
state. The release executable must also pass both presentation checks.
Each replay stage requires byte-identical schedules. Use a fresh output
directory outside `obj/lameduke` so reference build and validation work
stay separate. The checkpoint retains executable hashes, logs, schedules
and per-recording reports. Raw replay traces are discarded. The replay
presentation stages use full simulation poses with interpolation off.

- Classic compares the full ordered LDP0003 record stream at 320×200.
- Polymost compares exact sprite and surface appearance by ID within each
  view pass, plus the ordered overlays. Admission, submission order and
  repeated identical submissions may differ. This stage uses a real OpenGL
  context and fails if Polymost is unavailable. The reference stays in Classic
  for both stages.
- Both modes compare the full 16-bit sprite `cstat` received by the shared
  renderer with flags derived from the reference's 1994 draw path. This
  covers alignment, sidedness, X/Y flips, centering and both blend bits. The
  E1L1 recording `fixtures/can-shot.DMO` is checked separately in both modes.
  At cursor 211 it exposes the settled-debris bit-7 toggle, which is inert
  in 1994 and vertically centers shared Build sprites. For a focused run,
  add `--recording tools/lameduke/fixtures/can-shot.DMO` to `replay_shared.py`.

Run an individual presentation check with `replay_shared.py --presentation
--mode classic` or `--presentation --mode polymost` alongside the normal
recording, executable and asset arguments. Both executables must be rebuilt
with the LDP0003 exporter. For retained traces, use
`compare_presentation.py port.ldp oracle.ldp --mode classic --diagnostics`
or select `--mode polymost`.

`--reference-work` supplies the field catalogue and the original `replay/`
tree. Use `--capture-root` when those recordings are stored separately.

For a quick comparison, run `replay_shared.py` with `--demo N` and an
explicit `--oracle`. Its default `--port` is `lameduke32.exe`. With no
recording selection it runs the eight shipped demos. For a reference
relocation check, pass the rebuilt `lameduke32-reference.exe` as `--port`
and the archived reference as `--oracle`.

### Linux validation from Windows

Build the Linux game and editor in WSL as described in the
[Linux build instructions](../../README.md#linux). Build the Windows
module from the same revision and select it as the oracle. From PowerShell,
use Windows Python and pass the Linux executable's absolute path.

```powershell
$replay = @(
  '--wsl-distro', 'Ubuntu',
  '--wsl-port', '/home/YOUR_USER/LameDuke32-linux/lameduke32',
  '--oracle', './lameduke32.exe',
  '--assets', 'D:/Prog/lameduke_recon/assets',
  '--reference-work', 'D:/Prog/lameduke_recon/build/workers/exeval/f2',
  '--discard-traces'
)
python -B tools/lameduke/replay_shared.py @replay --all --output obj/linux-canonical
python -B tools/lameduke/replay_shared.py @replay --presentation --output obj/linux-classic
```

The first command requires byte-identical LDC0001 traces and replay schedules
for 83 recordings. The second requires byte-identical Classic LDP0003 traces
and schedules for the eight shipped demos. The runner stages the original
capture overlays in separate writable profiles, translates the Windows drive
paths for WSL, and writes reports to each output directory. Omit
`--discard-traces` to retain the traces.

Run the map test and smoke checks from the Linux checkout.

```sh
assets=/mnt/d/Prog/lameduke_recon/assets
python3 -B tools/lameduke/test_map_roundtrip.py --exe ./lamemapster32 --assets "$assets"
./lameduke32 --data "$assets" --windowed --classic --smoke "$PWD/obj/smoke-linux-classic"
./lameduke32 --data "$assets" --windowed --polymost --smoke "$PWD/obj/smoke-linux-polymost"
```

The windowed checks require a working SDL display such as WSLg. Polymost
also requires OpenGL. Without a display, run the indexed headless smoke.

```sh
mkdir -p obj/smoke-linux-headless
./lameduke32 --headless --data "$assets" --userdir "$PWD/obj/smoke-linux-headless/user" \
    --demo "$assets/MYDEMO_0.DMO" --presentation-out "$PWD/obj/smoke-linux-headless/classic.ldp"
```

When finished, `wsl --terminate Ubuntu` stops the distribution used for the checks.

### Classic framebuffers

With NumPy, Pillow and SciPy installed in the Python that runs the runner,
add `--framebuffer-check` to the module
checkpoint to compare all 83 release recordings and the eight shipped
debug demos. Rebuild the reference for `--framebuffer-out`. If canonical
validation uses an archived reference, supply the rebuilt executable with
`--framebuffer-oracle`.

```powershell
python -B tools\lameduke\compare_framebuffers.py --all `
  --port ./lameduke32.exe --oracle ./lameduke32-reference.exe `
  --assets D:/Prog/lameduke_recon/assets `
  --capture-root D:/Prog/lameduke_recon/build/workers/exeval/f2/replay `
  --output obj/lameduke/framebuffer-release
```

Omit `--all` for the eight shipped demos or use `--demo N` to select one.
The comparator aligns frames by input cursor and both game clocks and checks
the entire schedule. It recovers six-bit DAC values from the exported palettes,
then compares indices for the game palette and normalized RGB for the planar
automap, which uses a separate palette. It measures the changed-pixel fraction
and largest four-connected region with a channel difference of at least
64 RGB levels. `<recording>/frames.json` carries per-frame metrics and diff
bounds. `results.json` summarizes the recordings and reports the failing
metric or frame. `--diff-pngs N` retains reference, module and diff triptychs
for the first N differing frames and the first N frames with region
regressions. Raw captures and replay overlays are temporary.

The module accepts `--headless --demo FILE --classic --framebuffer-out FILE
--schedule-out FILE`. It captures the shared Classic surface before any
window presentation. The reference uses the same framebuffer and palette as its
PPM screenshot path. Legacy planar automap frames are nearest-neighbor
sampled to 320×200 and identified in the receipt. Each capture starts with
`LDFB0002`. Each frame stores a one-byte planar flag, 768 RGB palette bytes
and 64,000 row-major indices. The reference appends an 8,000-byte mask of
pixels changed during the HUD and overlay draws, least significant bit first.

The comparator identifies palette-only pixels by matching palette indices,
and identifies overlays from the reference mask and planar mode. Use
`--regions FILE` to attribute observed world regions to `sprites`,
`walls-floors` or `sky`, or to mark additional `hud-overlay` regions.
Unattributed pixels are reported as `unclassified`. Each entry is an object
with `recording`, `class`, `frames` (an inclusive pair of reference frame
numbers), and `rect` (a half-open `[x1,y1,x2,y2]` rectangle).

`docs/lameduke/FB_ALLOWLIST.proposed.json` holds the approved witnesses. A rule uses those
same four fields plus a written `reason` and a per-frame `max_pixels`.
Rules apply only to differing pixels in the recorded class, rectangle
and frame range. Pass another file with `--allowlist`. The checkpoint
equivalents are `--framebuffer-allowlist` and `--framebuffer-regions`.

`docs/lameduke/FB_BASELINE.json` records p50, p99 and max per recording.
The gate allows an increase of 0.2 percentage points in changed pixels and
24 pixels in connected-region area. It also checks each frame for a new
high-contrast region of at least 64 pixels outside the baseline regions'
16×16-cell footprints. This local check can detect a missing HUD or sprite
even when the recording-level metrics pass. Use `--baseline FILE` to select
another reviewed baseline. To calibrate a candidate, add
`--write-baseline FILE` to a complete `--all` run and review the results.
`--steps` runs a bounded capture diagnostic without a baseline comparison.

### Interactive smoke and live checks

```powershell
$profile = (New-Item -ItemType Directory -Force obj/checkpoints/smoke-classic-1).FullName
./lameduke32.exe --data D:/Prog/lameduke_recon/assets --no-setup --windowed --classic --userdir $profile --smoke $profile
python -B tools\lameduke\live_checks\check_live.py --port obj/lameduke-module-debug/lameduke32.exe `
  --reference ./lameduke32-reference.exe --assets D:/Prog/lameduke_recon/assets `
  --output obj/lameduke/live-checks
```

Repeat with `--polymost` and a separate profile. The smoke waits for active
pages and gameplay transitions. It covers the attract demo, mid-game
menu and pause, moving and firing, the console, mouse aim, save and
restore, the options pages and quit. In `lameduke32.cfg`, enable
`MusicEnabled=1` under `[Sound Setup]`. Set `MusicDevice=2` to exercise
AudioLib's OPL3 MIDI playback.

The debugger checks compare live command bytes, firing, intermission,
warp and high scores. They also verify four-tic catch-up after a stall.
`live_checks/check_pages.py` takes the same `--port`, `--assets` and
`--output` arguments. It checks the fixed-tic 2D screens, menu layout,
wide margins, save metadata, VFS map listing and key-binding persistence.
Run it at its default 2560×1080 and with `--resolution 640x400` for the
320×200-equivalent windowed mode.

`check_interpolation.py` uses `--port`, `--assets` and `--output`.
It checks five interior phases of a moving door and walking Troop in
Classic and Polymost. To replay a newly recorded native demo against
the oracle, use `replay_shared.py --recording FILE --no-debug --discard-traces`.
When replaying directly in `lameduke32.exe --headless`, pass `--no-debug`
so the original profile's debug flag cannot change the recording's start state.

## Live differential

Build both native executables with debugger symbols. Run the independent
live stage on Windows with Python-enabled MinGW GDB and the reconstruction
checkout that supplies the pinned DOSBox-X observer and original DOS image.

```powershell
python -B tools\lameduke\live_diff.py --port obj/lameduke-module-debug/lameduke32.exe `
  --reference ./lameduke32-reference.exe --output obj/lameduke/live-diff
```

`--recon`, `--assets`, `--port`, `--reference` and `--gdb` override the
installation paths. A repeatable `--backend` selects individual drivers for
diagnosis. Add `--live-diff` to `run_checkpoint.py module` to run the stage
with its debug executable and reference oracle after the replay gates.
The module receipt then includes the live result. The standalone command
returns 0 for native equality and complete milestone coverage, 1 for a native
difference and 2 for incomplete coverage. Use a fresh output directory for
each run.

Each JSON scenario in `live_scenarios/` has a version, settings, a DOS
duration, and ordered phases. A phase names its checkpoint, the DOS emulated
time in `dos_ms`, and the required state in `when`. Predicates use equality
or the operators `lt`, `gt` and `ne`, e.g. `"health": {"lt": 1}`. A timed
event uses either `ticks` at 120 Hz or `ms`, relative to the phase. Use a
hexadecimal set-1 keystatus index, such as `"scan": "c8"` for extended Up,
`"state": "down"` or `"up"`, or `"tap_ms": 80` for both edges. Mouse motion
uses `"mouse": [dx, dy]`; buttons use DOS indices 0 left, 1 right, 2 middle
and the same edge or tap syntax. The shipped scripts use button-release
selection and keep gameplay vertical mouse motion at zero.

Settings default to the shipped `USERDEFS.TMP` bytes. Set
`userdefs_patches` to a decimal-byte-offset to hex-bytes mapping, or
`userdefs_hex` to a complete replacement. The debug short starts at byte 5.
`dos_args` accepts `/d`, which maps to native `--debug`. Port runs apply the
effective debug setting with a private startup config and bind `D` only
when `bind_debug` is set. The transition and death cases edit only private
asset copies. The death case removes the shipped `strength 999` directive.

The DOS driver uses the prior level-start harness and rechecks LE relocation
against the original instructions on each run. DOS input is scheduled by the
emulator clock. The observer can take an execution-site dump beginning at
`dos_arm_ms` using `dos_site` or take a timed dump at `dos_ms`. DOS tick offsets
are converted to emulated milliseconds. DOS remains a milestone comparison
because it uses variable elapsed tics.

GDB enables a validation-only clock in both native executables and queues
SDL keyboard and mouse edges before each scripted input pump. Gameplay uses
four-tic updates and schedules edges against `lockclock`. The attract driver
steps through the recorded commands and draws once per update. Menus and
intermissions use the same synthetic session clock, including input releases
that span a mode change. GDB supplies an SDL focus event if necessary.

`results.json` contains all three checkpoints, exact native comparison
results and DOS milestone differences. The native gate compares the full
176-byte local player record, clocks, input injection timeline and the
common LDC0001 v5 world projection by SHA-256. It uses active sector,
wall, extra, and indexed sprite records with sprite palettes. It retains
separate hashes per extent. A world archive stores the four byte strings in
that order with a little-endian 32-bit length before each. Trace-only fields
such as typed CON and animation references are outside the live world
projection. The save/load scenario also checks restored gameplay fields
against the saved checkpoint for each executable. All writable assets,
settings, saves and DOS dumps stay below the output directory.

## Music and chat reference checks

```powershell
& C:\msys64\mingw64\bin\python.exe -B tools\lameduke\test_text_ref.py
```

The harness checks the actual music-effect transitions, mutable chat buffer
and partial old-save reads in debug and release. It wraps the playback, packet,
glyph and board calls so the checks need neither game data nor devices. Use
`--semantics-only --cc cc` for the portable song-ID checks on Linux. Commands
and results are written to `obj/lameduke/text-refs/check-*/runs.json`.

## Animation target and portable world-reference checks

```powershell
& C:\msys64\mingw64\bin\python.exe -B tools\lameduke\test_animation_state.py
& C:\msys64\mingw64\bin\python.exe -B tools\lameduke\test_animation_state.py --semantics-only --cc C:/msys64/mingw64/bin/gcc.exe
```

Portable field checks also run on Linux with `--semantics-only --cc cc`.
They cover all supported fields, packed/unaligned storage, backing replacement,
malformed identities and exact legacy wall-tail reads/writes at O0/O2.
The actual-game harness links common Make objects and compares the production
animation functions against the preceding pointer-function bodies from
`bceb0823731556414e6679fe318825c78a28963e`, which must be available locally.
That old implementation exists only as a test oracle. Production has one target
representation and no pointer backend.

The comparison retains every active/inactive list slot, complete world/player
bytes and ordered lift callbacks. It checks retargeting/capacity quirks, rider
overshoot, compaction, resets and deterministic generated sequences. Callbacks
are captured without opening devices; this is not an audio playback test.
Source/object/artifact hashes, commands and outputs remain under
`obj/lameduke/world-refs/check-*/`. Raw LDV observations still expose the same
legacy pointer words through validation-only projection, with no added masks.

## Actor-cell reference identity checks

```powershell
& C:\msys64\mingw64\bin\python.exe -B tools\lameduke\test_actor_state.py --assets D:\Games\LameDuke
& C:\msys64\mingw64\bin\python.exe -B tools\lameduke\test_actor_state.py --semantics-only --cc C:/msys64/mingw64/bin/gcc.exe
```

The portable rules also run on Linux with `--semantics-only --cc cc`. The
actual-game harness consumes common Make objects and tests map initialization,
EGS/spawn, real CON action/move handlers, copies, scalar/address collisions,
prefix/postfix updates, free-slot reuse, partial legacy-restore boundaries and
negative controls. It does not claim save/load compatibility. Source/object/
artifact hashes, commands and outputs remain in `obj/lameduke/actor-state/check-*/`.

`audit_actor_writes.py` guards raw writes through `hittype` and the reviewed
`t`/`data` aliases in the five game units. It has nested-index/prefix/compound
and comment/string controls; it is deliberately not a complete C alias analysis.
Raw LDV generation checks all known actor references at each snapshot. Unknown
or address-dependent origins are diagnosed without dropping raw evidence or
expanding the existing comparison masks. See the state contract for retirement
of the historical-long binding and raw save hook.

## CON reference identity checks

```powershell
& C:\msys64\mingw64\bin\python.exe -B tools\lameduke\test_con_metadata.py --assets D:\Games\LameDuke
& C:\msys64\mingw64\bin\python.exe -B tools\lameduke\test_con_metadata.py --semantics-only --cc C:/msys64/mingw64/bin/gcc.exe
```

The pure semantic tests also run on Linux with `--semantics-only --cc cc`.
They cover address-like scalar values, wide references, symbolic OR, explicit
end references and rejection cases at O0/O2. The Windows x86 compiler harness
uses common Make objects and compares the real compiler to the preceding
committed `gamedef.c` (`--baseline-ref`, default `44ac883a8`). That commit must be
available locally; the old compiler is a test oracle, never a production path.
The oracle compiles with its committed header and test-owned pointer globals.
The current interpreter additionally exercises nested state returns and both
arms of a compiled conditional. The actor harness checks that malformed
headers, instruction cursors and scalar jump operands fail.

The harness compiles original assets and custom aliases/nested includes,
recompiles shorter scripts and exercises capacity rejection. It checks all
6,144 words and actor roots, requires distinct process addresses, and compares
original semantic images between optimization profiles. Only the compiler's
warning-confirmation key is wrapped; lexer, cache, includes, emitted values and
metadata are real. Source/asset/artifact hashes, commands, outputs and fixture
files live in `obj/lameduke/con-metadata/check-*/`. The full-game LDV/DOS policy
is unchanged. See [PORTABLE_STATE.md](../../docs/lameduke/PORTABLE_STATE.md).
The preceding compiler has no native metadata API. Its compile-only test
image has fail-fast bindings for those missing symbols; entering one fails
the test. They are not linked into the production game.

## Historical v5 world I/O checks

```powershell
& C:\msys64\mingw64\bin\python.exe -B tools\lameduke\test_v5_io.py --assets D:\Games\LameDuke
& C:\msys64\mingw64\bin\python.exe -B tools\lameduke\test_v5_io.py --codec-only --cc C:/msys64/mingw64/bin/gcc.exe --assets D:\Games\LameDuke
```

The portable codec harness also runs on Linux with `--codec-only --cc cc`.
Each host tests all 29 original maps at O0/O2 with signed/unsigned plain char,
exact record-byte round trips, field boundaries and known signed/neighbor
values. The production harness uses common Make objects, the real board
loader/saver and historical sprite lists/sector lookup. It verifies all 29
complete worlds, truncation/count/list-head rejection and descriptor ownership.
World comparisons preserve sprite records while accounting for the historical
saver's status-list order. Assets remain read-only; outputs/hashed receipts
live under `obj/lameduke/v5-io/check-*/`. This is not native savegame coverage.

## Shared SDL2 host checks

`tools/build_lameduke.py --test-input` links the real shared SDL2 host, software
presenter and LameDuke semantic adapter, without historical or modern world
objects. The SDL dummy-driver path checks event ownership, the shared scan-code
map, focus/minimize/close resets, capture failure/recovery, relative delta
saturation and historical palettes/modes. Only relative-mode hardware calls are
wrapped: dummy SDL does not support them and native tests must not capture the
desktop. Windows also runs a hidden native-window resize/presentation check.
Software contracts check 1:1/up/downscaling, 15/16/24/32bpp, RGB masks, odd pitch
and output bounds. Existing native Windows mouse and modern Raw Input tests
remain for the other supported frontend.

`make lameduke-reference-video` builds the same world-independent services
with either MinGW bitness. The x64 SDL harness command and
results are retained in `obj/lameduke/sdl2-x64-tests.json`.
`--test-audio-assets DIR` opens real AudioLib SDL PCM and Windows MIDI devices.
Neither a headless demo nor these host checks certifies sound-enabled DOS state
equivalence. See [VALIDATION.md](../../docs/lameduke/VALIDATION.md) for the full
cutover corpus and portability limits.

## Shared performance counter and modern clock checks

```powershell
& C:\msys64\mingw64\bin\python.exe -B tools\lameduke\test_counter.py
& C:\msys64\mingw64\bin\python.exe -B tools\lameduke\test_counter.py --cc C:/msys64/mingw64/bin/gcc.exe
```

These use the common make components for native Windows and SDL2 builds. The
real counter checks cover selector validation, monotonicity, elapsed time,
idempotent initialization and preserving another SDL timer-subsystem owner.
The modern-clock harness links real `timer.cpp`, counters, ENet and host services
without world/renderer objects. Its only substitutions are test-owned clock
storage and OSD registration/parser callbacks; it verifies logical tick/callback
accounting, fractional state, CVAR hand-off, rate changes, shutdown and restart.
Each run retains configuration, executable/input hashes and output under
`obj/lameduke/shared-counter/`. Test-specific backend selection is restored to
the regular product profile before returning, without publishing a test game.

## Deterministic native behavior

Original undefined behavior has explicit native rules described in
[UNDEFINED_BEHAVIOR.md](../../docs/lameduke/UNDEFINED_BEHAVIOR.md). The raw DOS
comparison is unchanged: it still reports every difference, including the
five reviewed intentional deviations. No additional cosmetic fields are masked.

`compare_native_builds.py` compares two complete native LDV traces, including
all 92 audited extents and native auxiliary extents. It translates only the
established typed pointer slots between the builds' addresses; every numeric
byte remains strict. It also checks effective inputs, trace lengths and,
when supplied, complete frame schedules. Raw address differences are retained
alongside normalized differences and input/tool/executable hashes.

```powershell
& C:\msys64\mingw64\bin\python.exe -B tools\lameduke\compare_native_builds.py `
  debug-state.ldv release-state.ldv MYDEMO_1.DMO `
  --reference-work D:\Prog\lameduke_recon\build\workers\exeval\f2 `
  --left-schedule debug-schedule.tsv --right-schedule release-schedule.tsv `
  --output native-comparison.json
```

`compare_native_build_suites.py` takes paired shipped and additional suite
receipts and compares all eight shipped demos plus the 75 unique additional
captures. It retains each comparison and fails for divergent, incomplete or
missing results. `test_compare_native_builds.py` exercises numeric corruption,
truncation, missing/incorrect extent tables, and schedule differences against
real trace fixtures.

`tools/build_lameduke.py --test-player-rays` tests the real `shoot` and
`spawn_pistol_tracer` function bodies at both optimization levels. It extracts
their unchanged bytes into object scratch, records their source hashes, and
uses engine-effect stubs that deliberately leave missed outputs untouched.
It checks invalid starts, valid-start miss-spark preservation, no-wall outputs,
valid hit effects and firing sound 31 without relying on native stack contents.

## DOS comparison format

`ld_validation.h` exposes a sparse native state trace. The trace records every
registered extent by its audited name and size, its 32-bit runtime base (used
only for typed pointer normalization), the zero-based DMO cursor, and the
effective eight input bytes. Each step stores changed 256-byte pages from the
complete concatenated state. Input bytes and cursors are checked against the
original DMO while writing.

`compare_native.py` reads the native trace and the reconstruction project's
existing `EXEV0001` DOS trace. It requires all 92 audited extents, checks both
input streams and cursor positions, normalizes only pointer fields whose
semantics the reconstruction comparator already identifies, then reports the
first differing structure field and array element. It accepts complete
playbacks with `N−1` or `N` simulation returns because the original attract
loop can consume one final zero-tic input before leaving playback.
Complete equal traces exit 0, complete divergent traces exit 1, and malformed
or truncated traces exit 2 with an `incomplete` receipt. The latter retains
matched-step counts, any earlier first difference, and the decoder error.
Both streams must contain the same number of returns; an N−1/N pair fails at
`trace.length` even when the shared prefix matches. Map-sweep receipts record
the executable and each map's SHA-256 as well as the process results.

The default comparison is strict. For analysis, `--allow-cosmetic` adds a
separate classification for only those bytes belonging to a matching sprite
record that has `picnum=214` (LASERSITE), `cstat=0`, `statnum=5`, and
`sectnum=-1` in both traces. Only that record's `x`, `y`, `z`, `xrepeat`, and
`yrepeat` bytes can be classified as cosmetic. Provenance is tracked on every
paired simulation snapshot, including snapshots whose sprite bytes match. It
persists only while that same row remains a hidden LASERSITE in both traces or
enters both sprite free lists (`sectnum=statnum=1024`). Reuse, a valid-sector
LASERSITE, or any other metadata state clears provenance; a later free row
cannot reacquire it without a new paired hidden-miss observation. Bare free
LASERSITEs are therefore strict. The raw `status` and
`first_difference` remain divergent; `first_unexplained_difference` reports
any other difference. The option exits successfully only for complete traces
classified `equal` or `cosmetic_only`. `run_demo_suite.py --allow-cosmetic`
applies the same opt-in policy, while preserving strict status and both first
difference reports in every case receipt. No sprite rows or broader fields
are excluded.

The native pistol tracer gives an ordinary valid-sector miss deterministic
coordinates at the muzzle before making the same hidden LASERSITE through
`EGS`. It retains sprite allocation, list insertion, random calls, status and
lifetime behavior. The post-`EGS` floor adjustment is skipped only for that
miss, avoiding an invalid `sector[-1]` read. A hit and a ray begun in an
invalid sector retain their existing path. The old DOS stack residue can
change the listed cosmetic fields, but remains visible in the raw strict
comparison.

Run the shipped demo set and compare each recording against the matching
accepted DOS capture:

```powershell
& C:\msys64\mingw64\bin\python.exe -B tools\lameduke\run_demo_suite.py `
  --exe .\lameduke32-reference.exe `
  --assets D:\Prog\lameduke_recon\assets `
  --output obj/lameduke/validation/shipped `
  --reference-work D:\Prog\lameduke_recon\build\workers\audit-rerun2\exe
```

The command uses the original debug startup mode, exports per-step state and a
frame schedule under each case's writable user directory, writes comparison
reports for all eight demos, and keeps going after a failed case. The final
`suite.json` records executable and demo hashes, commands, logs, schedule
equality and each first-difference report.
The suite receipt is rewritten after each case so earlier results survive a
later timeout or process failure.

Add `--allow-cosmetic` to this command only when accepting the narrowly
classified hidden LASERSITE coordinates is intended; the suite remains strict
without it.

Replay selected additional DOS recordings from `exeval/f2`. The runner reads
each capture's `inputs.json`, copies its exact aliases (including map
overrides) and recorded `SETUP.DAT`, and verifies every listed base asset hash
before starting. It writes native
state, schedules, per-case comparison reports, and an incrementally updated
aggregate receipt under `--output`; it never writes into the reference tree.
The output directory must be fresh or empty and cannot overlap the assets or
reference-work directory.
Each selected case appears in the receipt, including preflight, timeout,
decoder, schedule, and comparison failures. Schedule comparison parses the
recorded fields and requires exact row equality. Strict comparison is the
default; `--allow-cosmetic` explicitly opts into the same narrow classification
described above while retaining raw strict results in each case report.
Recordings with identical startup arguments, SETUP bytes, and alias hashes are
represented as `duplicate` cases that name the earlier capture, rather than
replayed a second time.

For example, these three recordings cover a route, a combat sequence, and the
slime-gate route:

```powershell
& C:\msys64\mingw64\bin\python.exe -B tools\lameduke\run_additional_recordings.py `
  --exe .\lameduke32-reference.exe `
  --assets D:\Prog\lameduke_recon\assets `
  --reference-work D:\Prog\lameduke_recon\build\workers\exeval\f2 `
  --output obj\lameduke\validation\additional-shared-debug `
  --capture certN2.route `
  --capture certL3-DRONE1-2 `
  --capture certL2-slime-gate `
  --allow-cosmetic
```

The aggregate receipt is `additional-recordings.json`. Trace completeness is
reported separately from policy success: a well-formed divergent trace can be
complete, while its comparison still fails. The process exits nonzero if any
selected capture is missing, incomplete, fails preflight, or fails state or
schedule comparison.
Available capture IDs are the directory names under
`<reference-work>/replay`; inspect their `inputs.json` before selecting a
larger run. A useful next bounded set is `certO1.route`,
`certN7-FEMANOID-1`, and `certflight-O1` for cross-volume routing, combat, and
flight coverage.

Check the 29 playable version-5 maps:

```powershell
& C:\msys64\mingw64\bin\python.exe -B tools\lameduke\run_map_sweep.py `
  --exe .\lameduke32-reference.exe `
  --assets D:\Prog\lameduke_recon\assets `
  --output obj/lameduke/validation/maps
```

The accepted DOS schedule can be inspected or exported to JSON with
`replay_schedule.py`. Its control point is each rendered frame's `nextpage`
return: request timer IRQ0 while `totalclock <= lockclock`, allow the original
timer handler to advance both clocks, and keep the original renderer calls in
their recorded order.

Run the positive and one-byte negative comparator controls against the
original demo 0 trace. The negative controls also mutate `hittype[41][2]`
and `headspritesect[421]` to verify that non-record array differences report
the actual typed element and both values:

```powershell
& C:\msys64\mingw64\bin\python.exe -B tools\lameduke\test_compare_native.py `
  --reference-work D:\Prog\lameduke_recon\build\workers\audit-rerun2\exe `
  --demo D:\Prog\lameduke_recon\assets\MYDEMO_0.DMO `
  --reference D:\Prog\lameduke_recon\build\workers\audit-rerun2\exe\replay\cert0\o
```

Reference files are read-only inputs. Validation outputs belong under the
working port's `obj/lameduke` directory.

The dependency-free local DOS trace reader is cross-checked against the
reconstruction's authoritative `compare_state.py` reader and field catalogue
with:

```powershell
& C:\Users\jiriv\AppData\Local\Microsoft\WindowsApps\python.exe -B `
  tools\lameduke\crosscheck_dos_readers.py `
  --reference-work D:\Prog\lameduke_recon\build\workers\audit-rerun2\exe `
  --demo D:\Prog\lameduke_recon\assets\MYDEMO_0.DMO `
  --reference D:\Prog\lameduke_recon\build\workers\audit-rerun2\exe\replay\cert0\o `
  --output obj\lameduke\dos-reader-crosscheck.json
```

The checked receipt records hashes of both reader sources, the field catalogue,
DMO, and DOS steps capture. It verifies every byte of each complete object-2
snapshot and every cursor, plus all 92 extent widths, field definitions, and
compared symbol bases. The current receipt is in
`obj/lameduke/dos-reader-crosscheck.json`.

Known renderer-kernel or memory-layout defects are documented in
[reconstruction feedback](../../docs/lameduke/RECON_FEEDBACK.md).

## Shared AudioLib pilot

Build and link the real Windows AudioLib with shared host services, without
opening audio devices:

```powershell
& C:\msys64\mingw64\bin\python.exe -B tools\lameduke\probe_audiolib.py
```

To explicitly exercise DirectSound VOC playback and Windows MME MIDI with
original assets:

```powershell
& C:\msys64\mingw64\bin\python.exe -B tools\lameduke\probe_audiolib.py `
  --exercise --assets D:\Games\LameDuke
```

The pilot tests voice stop/natural-completion callbacks, MIDI pause/continue,
and shutdown. Its build log and hashed receipt go under
`obj/lameduke/shared-audio/pilot`. It omits optional SF2 and compressed codecs;
normal port builds keep their defaults. The reference build links this core
through its compatibility adapter. To test that adapter's authored
loops, original voice rules, callback delivery and MIDI device lifecycle:

```powershell
& C:\msys64\mingw64\bin\python.exe -B tools\build_lameduke.py `
  --test-audio-assets D:\Games\LameDuke
```

This test opens real devices with a hidden window. Oracle replays use silent
audio. See [AUDIO.md](../../docs/lameduke/AUDIO.md)
for semantics and the validation boundary.

## Shared filesystem component pilot

```powershell
& C:\msys64\mingw64\bin\python.exe -B tools\lameduke\probe_vfs.py `
  --assets D:\Games\LameDuke
```

This builds and exercises the real shared VFS and host services at O0/O2,
without the modern world, renderer target or tile cache. It compares original
CON/map/VOC bytes, checks directory search/list/seek behavior, and reads GRP
and stored ZIP fixtures. Each invocation creates a fresh run under
`obj/lameduke/shared-vfs/pilot/`, retaining successes and failures. Inputs are
read-only; overlapping asset/output roots are rejected. Receipts include
source/header/probe/executable hashes and original asset digests.

Production asset loading is a later C-bridge integration step. SSI and
compressed ZIP are not exercised by this pilot.

## Reference checkpoint orchestration

```powershell
& C:\msys64\mingw64\bin\python.exe -B tools\lameduke\run_checkpoint.py --label LABEL --output-root obj\checkpoints\LABEL --debug-exe obj\lameduke\lameduke32-LABEL-debug.exe --release-exe obj\lameduke\lameduke32-LABEL-release.exe --baseline-label PREVIOUS
```

The runner executes, for each profile:

* the shipped demos and additional recordings against DOS;
* the 83-recording native cross comparison against the preceding archived
  build (`--baseline-label`, default `con-emission`);
* the 29-map sweep and the comparator negative controls.

It requires the documented DOS classifications and exact schedules, plus
83/83 native equality with the existing pointer normalization and no
cosmetic mask. It also records the DOS script-base evidence for every
capture. Any deviation fails the run, and raw captures are kept. The output
root must lie outside `obj/lameduke`.

## Canonical traces and x86/x64 comparison

`--canonical-out PATH` writes an address-free LDC0001 trace, and
`--provenance-out PATH` writes the LDT0001 tag companion used for the
conversion proof. The tools are:

* `ldv_to_canonical.py` converts LDV0001 plus tags into LDC0001;
* `compare_canonical.py` compares two canonical traces field by field;
* `run_canonical_suite.py` compares two builds over all 83 recordings,
  including schedules.

`run_checkpoint.py --canonical-proof --x64-debug-exe ... --x64-release-exe ...`
adds two checks to every checkpoint: the conversion proof, and identical
x86/x64 canonical traces. Build x64 with
`tools\build_lameduke.py --cc C:\msys64\mingw64\bin\gcc.exe [--release]`.

## Resolution, FOV and scene captures

`lameduke32-reference.exe` accepts these options:

* `--resolution WxH`, the render target (default: classic 320x200);
* `--fov DEG`, the horizontal field of view at 4:3 (30–150; the
  calibrated classic value is 90);
* `--screenshot-at CURSOR PATH`, a screenshot at a demo cursor.

`test_presentation_invariance.py --resolution WxH ...` checks that
canonical state is identical at each requested size; give the longest
debug demos `--timeout 600`.

`capture_scenes.py`, with the catalogue in `capture_scenes.json`, captures
the reference scenes and writes a manifest and an HTML contact sheet for
visual review.

## Disk hygiene

Raw per-step traces are large. One checkpoint keeps about 7 GB of `.ldv` and
`.ldc` files. After each validated checkpoint, keep only the newest baseline's
raw traces:

```powershell
& C:\msys64\mingw64\bin\python.exe -B tools\lameduke\prune_artifacts.py --keep obj\checkpoints\LABEL
```

Receipts, summaries, logs, schedules, screenshots and archived executables are
always kept. Directory junctions are never followed.
