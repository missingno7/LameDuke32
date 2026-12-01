# LameDuke32 validation tools

## Windows builds

Build the product and symbol-bearing debug executable with MinGW-w64.
The reconstructed executable is an opt-in test target.

```powershell
$env:PATH = 'C:\msys64\mingw64\bin;' + $env:PATH
$make = @('SHELL=cmd.exe', 'HAVE_SH=0',
  'CC=C:/msys64/mingw64/bin/gcc.exe', 'CXX=C:/msys64/mingw64/bin/g++.exe')
New-Item -ItemType Directory -Force obj/lameduke-module-debug
mingw32-make -j8 lameduke RELEASE=0 obj=obj/lameduke-module-debug lameduke_game_output_dir=obj/lameduke-module-debug/ @make
mingw32-make -j8 lameduke lamemapster32 RELEASE=1 obj=obj/lameduke-module-release @make
python -B tools/build_lameduke.py --cc C:/msys64/mingw64/bin/gcc.exe --release
```

The wrapper publishes `lameduke32-reference.exe` and writes the build
receipt under `obj/lameduke/reference`. Use `--clean` to rebuild reference
profiles.

## Module checkpoint

Use Python with NumPy, Pillow and SciPy for the framebuffer checks. Use a
fresh output directory outside `obj/lameduke`. `--reference-work`
supplies the field catalogue and original `replay` tree. Use
`--capture-root` if the recordings live elsewhere.

```powershell
$p = 'tools/lameduke'
$assets = 'D:/Prog/lameduke_recon/assets'
$reference = './lameduke32-reference.exe'
$debug = 'obj/lameduke-module-debug/lameduke32.exe'
$release = './lameduke32.exe'
python -B "$p/run_checkpoint.py" module --debug-exe $debug --release-exe $release --oracle $reference `
  --assets $assets --reference-work D:/Prog/lameduke_recon/build/workers/exeval/f2 `
  --output-root obj/checkpoints/module --jobs 8 --framebuffer-check --live-diff
```

The checkpoint covers canonical equality, Classic and Polymost presentation,
the can-shot flags fixture and, when selected, framebuffer and live comparisons.
The world-extension stage sets `LD_CHECK_WORLD_EXTENSIONS=1` in both profiles
and requires the diagnostic completion marker as well as exact replay output.
The receipt records executable hashes, cases, schedules and per-stage logs.
See the [validation matrix](../../docs/lameduke/VALIDATION.md).

`replay_shared.py` runs one demo (`--demo N`), a supplied DMO
(`--recording FILE`), the eight shipped demos (default) or all 83
(`--all`). Add `--presentation --mode classic` or `--presentation
--mode polymost` to compare appearance. `--framebuffer-out` on the games
and `compare_framebuffers.py` provide the indexed Classic checks. Retained
LDP0003 streams can be read with `compare_presentation.py`.

### Interactive checks

Use the debug binary for debugger symbols. Run the scripts with a working
SDL desktop and give each its own output directory.

```powershell
$live = @('--port', $debug, '--assets', $assets)
python -B "$p/live_checks/check_live.py" @live --reference $reference --output obj/live-checks
python -B "$p/live_checks/check_pages.py" @live --output obj/pages-wide
python -B "$p/live_checks/check_pages.py" @live --resolution 640x400 --output obj/pages-640
python -B "$p/check_interpolation.py" @live --output obj/interpolation
python -B "$p/live_checks/check_frontend.py" @live --output obj/frontend
python -B "$p/live_checks/check_laser_palette.py" @live --output obj/laser-palette
python -B "$p/live_diff.py" @live --reference $reference --output obj/live-diff
foreach ($renderer in @('classic', 'polymost')) {
  $out = (New-Item -ItemType Directory -Force "obj/smoke-$renderer").FullName
  & $release --data $assets --no-setup --windowed "--$renderer" --userdir $out --smoke $out
}
```

The live differential compares exact native commands and state against
the oracle, and DOS gameplay observations at named milestones.
`check_laser_palette.py` deliberately changes the world palette in two
controls and disables the field invariant for those controls.

### Saves and maps

Run `test_shared_save.py --port EXE --assets DIR --build-log LOG --output DIR
--check-audio` for the product. Capture the build command transcript with
`mingw32-make -n -W source/lameduke/src/lameduke.cpp lameduke` and the same
build flags. Use `test_native_save.py` for the reference save suite.
`test_map_roundtrip.py --exe ./lamemapster32.exe --assets DIR` verifies the
v4/v5 editor round trips. `test_v5_io.py` checks the oracle wire codec and
`run_map_sweep.py` checks the 29 playable v5 maps.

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

### Recordings and map inspection

With debug mode off, run `recorddemo [NAME.dmo]` in the console before
starting a stock level. `stopdemo` writes the recording to the profile.
Each recording covers a continuous level segment. Menus, pause, view-size
changes, restore, level transitions, and quit end the segment. Use
`--no-debug` for headless replay of a new recording.

Use `--map-view --data DIR L1.MAP` to inspect a board and
`--headless --data DIR --userdir PROFILE --demo FILE` to replay without
a game window. Use `--debug` or `ld_debug 1` to enable the prototype's
debug mode.

## Component checks

Reference-focused scripts check CON metadata, actor cells, animation targets,
song and quote identities, timing, audio and render effects. Use each tool's
`--help` for its build and input options. The original trace comparisons retain
all observed differences. See the [DOS comparison policy](../../docs/lameduke/COMPATIBILITY.md).

`prune_artifacts.py` inventories generated validation data and can remove
unneeded outputs. Keep the receipt and intended comparison artifacts with
the executable hashes.
