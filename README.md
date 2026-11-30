# LameDuke32

LameDuke32 adds the December 30, 1994 Duke Nukem 3D prototype ("LameDuke") to
NBlood as another supported Build game, alongside Blood, Redneck Rampage and
PowerSlave. The game module (`source/lameduke/src`) runs the historical CON,
actors and gameplay on NBlood's shared Build engine. A 1994 engine
compatibility mode, `ENGINE_19941230`, follows the pattern of PowerSlave's
`ENGINE_19950829`. The module loads the original data files directly. On
all 83 recordings it matches the reconstructed reference implementation
frame for frame, and that reference is itself verified against the original
DOS executable.

The migration is in progress; see the
[roadmap](docs/lameduke/MODERNIZATION_ROADMAP.md). `lameduke32.exe` is
playable on the shared frontend, with the following:

* the original attract demos, menus and level flow;
* MACT keyboard, mouse and controller input;
* the startup launcher, console, cfg settings and native saves;
* AudioLib sound and music;
* the shared classic renderer or Polymost.

The prototype's special renderer effects (water reflection, dynamic
lava/water rings, camera screens, heightmaps, 1994 parallax) are the next
checkpoint. Until then they render as plain textures.

## Build and play

Install the MSYS2 MinGW-w64 x64 C/C++ toolchain. Build from the repository root in PowerShell.

```powershell
$env:PATH = 'C:\msys64\mingw64\bin;' + $env:PATH
mingw32-make -j8 lameduke SHELL=cmd.exe HAVE_SH=0 CC=C:/msys64/mingw64/bin/gcc.exe CXX=C:/msys64/mingw64/bin/g++.exe
.\lameduke32.exe
```

On the first launch, point the setup window at the extracted December 30, 1994 LameDuke data folder containing `GAME.CON`, `TILES000.ART`, and the other original files. Choose a resolution, windowed or fullscreen mode, Classic or OpenGL Polymost, and your sound and MIDI options. Select **Start** to watch the original attract demos. Press **Esc**, choose **Begin a New Game**, and select an episode and skill.

Use `--setup` to reopen the launcher. To launch directly from a particular content folder, run `lameduke32.exe --data D:\Games\LameDuke --no-setup`. Use `--classic` or `--polymost` and `--windowed` or `--fullscreen` to override the saved choices for that run.

| Default controls | Action |
| --- | --- |
| Up and Down, Left and Right | Move forward and back, turn |
| Comma and period, Shift | Strafe left and right, run |
| Mouse, left click, right click | Look, fire, open or use |
| Left Ctrl, Space, A, Z | Fire, open or use, jump, crouch |
| 1 through 5, Tab, I, P | Select a weapon, overhead map, inventory, pause |
| Esc, F2, F3 | Menu, save, restore |
| Backtick, Alt+Enter, F12 | Console, toggle fullscreen, screenshot |
| Controller left and right sticks | Move and strafe, turn and look |
| Controller A/B/X/Y, right trigger, Start | Jump/crouch/open/inventory, fire, menu |

The Windows profile lives in `%APPDATA%\lameduke32`. `lameduke32.cfg` stores launcher and game settings and the keyboard, mouse, and controller bindings. `lameduke32_cvars.cfg` stores console variables and aliases. Use `bindkey` in the console to change keyboard bindings, or edit the profile cfg while the game is closed. The save and restore menus use eight `.lds` slots, `game0000.lds` through `game0007.lds`. The same slots are available through console commands such as `save 0` and `load 0`. Set `--userdir DIR` to use a separate writable profile outside the data folder.

For diagnostics, use `--map-view --data DIR L1.MAP` to explore a map and `--headless --data DIR --userdir PROFILE --demo FILE` to replay a recording without opening a game window.

The reference build (`source/lameduke/reference`) is the validation reference:

```powershell
& C:\msys64\mingw64\bin\python.exe -B tools\build_lameduke.py --cc C:/msys64/mingw64/bin/gcc.exe --release
.\lameduke32-reference.exe --data D:\Games\LameDuke --userdir D:\Games\LameDuke32-user --sound
```

Keep writable user directories outside the original asset directory.

## Reference implementation and validation history

The gameplay validation milestone is complete for the recorded corpus. Debug
and optimized native builds agree in all 83 recordings after audited pointer
normalization, with no cosmetic mask in that cross-build check.

The validation corpus covers all 29 playable v5 maps, eight shipped demos and
75 unique additional recordings. The shipped demos have exact input, frame
and clock schedules: one is strict-equal to DOS and seven pass the documented
hidden-LASERSITE cosmetic policy. Raw strict differences remain visible.

The additional corpus has 52 strict-equal recordings, 18 cosmetic-only, and
five intentional deviations caused by original undefined behavior. These
cases use deterministic native rules rather than incidental stack contents
or invalid addresses from one executable:

| Recording | Original first unexplained cursor | Native rule |
|---|---:|---|
| `certcourse-N2` | 91 | Zero player translation while crane-carried |
| `certflight-O1` | 460 | Omit laser markers whose starting sector is invalid |
| `certL2-slime-gate` | 163 | Same invalid-start guard |
| `certL3-DRONE1-2` | 71 | Define no-wall output; retain the prototype miss-spark gameplay |
| `certnavL2` | 391 | Same invalid-start guard |

[Undefined-behavior decisions](docs/lameduke/UNDEFINED_BEHAVIOR.md) document
each cause, intentional change and later Duke3D reference. Deterministic
original bugs and gameplay quirks remain. DOS comparison reports retain every
changed field; no broader cosmetic exclusion or per-demo workaround is used.

The accepted [modernization roadmap](docs/lameduke/MODERNIZATION_ROADMAP.md)
integrates shared runtime/build services, Windows x64, VFS, configuration and
portable state before broader input and UI work. Early Linux portability checks
are included. Renderer-effect separation precedes widescreen and independent
presentation. An isolated shared-VFS probe passes in both optimization modes;
production file access has not switched yet.
Shared allocator/division-table lifetime now belongs to the application and
survives audio device restarts. Host performance counters are shared with the
existing ports; historical pulse scheduling and RNG remain game-owned.
The private Win32 window/event/DIB backend has been removed. Existing ports
consume the same extracted SDL2 host and software presenter. The remaining
Windows asset-path resolver awaits the shared-VFS/content cutover.
Portable state export and historical pointer
migration remain necessary before the full game can build as x64.
The [portable-state foundation](docs/lameduke/PORTABLE_STATE.md) now provides
single-owned fixed-width v5 world records and production little-endian board
codecs, checked on Windows x86/x64 and Linux LP64.
CON compilation now preserves explicit value/reference identity through labels
and fixups, with original emitted values and gameplay unchanged. Actor-cell
stores, copies and updates now retain that identity too. Animation targets now
use stable world-record/field identities. Song selection and chat quotes also
use stable identities, removing their process addresses from live state.
CON actor definitions, compiler cursors and interpreter cursors use checked
script indices. The compiler also stores label references as IDs. Bytecode
words and actor cells are fixed-width values: references hold the original
DOS script addresses, and identity comes from compiler/actor tags rather
than process pointers. The raw save dump is replaced by a versioned native
save format with content identities and transactional loading. An address-free
canonical trace (LDC0001) proves x86/x64 equivalence on all 83 recordings
in both profiles; the full game builds and runs as Windows x64. Linux LP64
still needs fixed-width replacements for the legacy engine's `long`
arithmetic. Gameplay no longer depends on presentation (milestones 5a and 5b).
Render-time effects go through one effect module and are driven by a
logical visibility pass at the historical projection. Presentation draws
captured snapshots any number of times at any window. Sound voices are
logical and advance on the simulation clock. All 83 recordings give
identical state with extra, skipped or resized presentation. The
software renderer draws natively at any resolution with Hor+ widescreen
(`--resolution WxH`, `--fov DEG`). The classic 320x200 profile stays
pixel-identical, and every recording produces identical game state at
every tested resolution. Interpolation and the modern Polymost renderer
([plan](docs/lameduke/POLYMOST_PLAN.md)) come next.
The recorded corpus does not cover every renderer path: an original reflective
water invalid read is documented as R6 in the reconstruction feedback and remains
deferred to the renderer audit.

See the [validation results](docs/lameduke/VALIDATION.md),
[architecture and roadmap](docs/lameduke/ARCHITECTURE.md),
[audio semantics](docs/lameduke/AUDIO.md), and
[compatibility notes](docs/lameduke/COMPATIBILITY.md).
Reconstruction findings and original-bug evidence are collected in
[RECON_FEEDBACK.md](docs/lameduke/RECON_FEEDBACK.md); the separate reconstruction
repository remains read-only.

## Upstream ports

The inherited NBlood, Rednukem and PCExhumed targets and documentation follow.

## NBlood
Blood port based on EDuke32.

<img width="320" height="240" alt="screenshot" src="https://github.com/user-attachments/assets/f517d412-ac7f-4002-ab47-35e41bab9f26" />

### Installing
If you have a digital copy of Blood installed, such as from Steam or GOG, no installation is necessary! Otherwise:

1. Extract NBlood to a new directory
2. Copy the following files from Blood 1.21 to NBlood folder:
   * BLOOD.INI
   * BLOOD.RFF
   * BLOOD000.DEM, ..., BLOOD003.DEM (optional)
   * CP01.MAP, ..., CP09.MAP (optional, Cryptic Passage)
   * CPART07.AR_ (optional, Cryptic Passage)
   * CPART15.AR_ (optional, Cryptic Passage)
   * CPBB01.MAP, ..., CPBB04.MAP (optional, Cryptic Passage)
   * CPSL.MAP (optional, Cryptic Passage)
   * CRYPTIC.INI (optional, Cryptic Passage)
   * CRYPTIC.SMK (optional, Cryptic Passage)
   * CRYPTIC.WAV (optional, Cryptic Passage)
   * GUI.RFF
   * SOUNDS.RFF
   * SURFACE.DAT
   * TILES000.ART, ..., TILES017.ART
   * VOXEL.DAT

3. Optionally, if you want to use CD audio tracks instead of MIDI, provide FLAC/OGG recordings in following format: bloodXX.flac/ogg, where XX is track number. Make sure to enable Redbook audio option in sound menu.
4. Optionally, if you want cutscenes and you have the original CD, copy the `movie` folder into NBlood's folder (the folder itself too).
If you have the GOG version of the game, do the following:
   * make a copy of `game.ins` (or `game.inst`) named `game.cue`
   * mount the `.cue` as a virtual CD (for example with `WinCDEmu`)
   * copy the `movie` folder from the mounted CD into NBlood's folder
5. Launch NBlood (on Linux, to play Cryptic Passage, launch with the `-ini CRYPTIC.INI` parameter)

### Notes
NBlood now uses nblood_cvars.cfg instead of settings.cfg. Please rename your settings.cfg if you need to retain settings from a previous version.

## PCExhumed
A port of the PC version of Exhumed based on EDuke32.

<img width="320" height="240" alt="screenshot" src="https://github.com/user-attachments/assets/43ec8959-a6e6-4d8c-a4a9-3d3f9f08d65a" />

### Installing
If you have a digital copy of PowerSlave (DOS Classic Edition) installed, such as from Steam or GOG, no installation is necessary! Otherwise:

1. Extract PCExhumed to a new directory.
2. Copy the following files from the PC retail version of Exhumed or Powerslave (Exhumed preferred), or the Powerslave demo available at http://www.jonof.id.au/build.games/ps. Beta, pre-release or other demo versions not supported.

   * STUFF.DAT
   * DEMO.VCR
   * BOOK.MOV

3. Recommended (but optional) - Add the games CD audio tracks as OGG files in the format exhumedXX.ogg or trackXX.ogg (where XX is the track number) to the same folder as
   pcexhumed.exe. The game includes tracks 02 to 19.
   These will provide the game with its music soundtrack and add storyline narration by the King Ramses NPC.

4. Launch PCExhumed.

### Notes
Demo playback is not yet working.

### Adjusting settings
We are currently working on fancy new menus for the game. In the meantime, you can edit the settings.cfg file in the game directory that's created on first run.

To invert the mouse, add the line 'in_mouseflip 0' to settings.cfg.
To change the FOV, add a new line to settings.cfg, e.g. 'fov "120"' where 120 is the desired FOV value between 60 and 140.

## Rednukem
A port of several BUILD Engine games derived from the Duke Nukem 3D codebase, based on EDuke32.

<img width="320" height="240" alt="screenshot" src="https://github.com/user-attachments/assets/e7650c88-3907-47c3-81eb-2fb012435ca2" />

### Supported games

* Duke Nukem 3D: Atomic Edition
* Redneck Rampage
* Redneck Rampage: Rides Again
* Duke Nukem 64
* NAM/NAPALM
* World War II GI

### Installing
1. Extract Rednukem to a new directory.
2. Copy game data files:
    * Duke Nukem 3D: DUKE3D.GRP, DUKE.RTS
    * Redneck Rampage: REDNECK.GRP, REDNECK.RTS, optionally CD audio tracks as OGG file in the format trackXX.ogg (where XX is the track number)
    * Duke Nukem 64: Duke 64 cartridge ROM dump, optionally MIDI tracks extracted from DUKE3D.GRP
    * NAM: NAM.GRP, NAM.RTS, CON files
    * World War II GI: WW2GI.GRP, WW2GI.RTS, CON files
3. Launch Rednukem

## Building from source
See: https://wiki.eduke32.com/wiki/Main_Page

## Acknowledgments
  See AUTHORS.md

