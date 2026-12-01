# LameDuke32

LameDuke32 adds the December 30, 1994 Duke Nukem 3D prototype ("LameDuke") to
NBlood as another supported Build game, alongside Blood, Redneck Rampage and
PowerSlave. The game module (`source/lameduke/src`) runs the historical CON,
actors and gameplay on NBlood's shared Build engine. A 1994 engine
compatibility mode, `ENGINE_19941230`, follows the pattern of PowerSlave's
`ENGINE_19950829`. The module loads the original data files directly. On
all 83 recordings its canonical gameplay state and replay schedules match
the reconstructed reference. The reference's DOS results and documented
original quirks are part of the validation history below.

The migration is in progress; see the
[roadmap](docs/lameduke/MODERNIZATION_ROADMAP.md). `lameduke32.exe` is
playable on the shared frontend.

It includes the original attract demos and level flow, Rednukem-style menus
with LameDuke's art and fonts, MACT input, the startup launcher, console and
native saves. AudioLib handles sound and music. Classic and Polymost both
support interpolated 3D rendering.

Checkpoint 3 brings the prototype's renderer effects to Classic and
Polymost: water reflection, dynamic lava and water rings, mirror and camera
screens, heightmaps, 1994 parallax and per-view sprite appearance.

## Build and play

Install the MSYS2 MinGW-w64 x64 C/C++ toolchain. Build from the repository root in PowerShell.

```powershell
$env:PATH = 'C:\msys64\mingw64\bin;' + $env:PATH
mingw32-make -j8 lameduke SHELL=cmd.exe HAVE_SH=0 CC=C:/msys64/mingw64/bin/gcc.exe CXX=C:/msys64/mingw64/bin/g++.exe
.\lameduke32.exe
```

The PCExhumed-style launcher opens by default. Point it at the extracted
December 30, 1994 LameDuke data folder containing `GAME.CON`,
`TILES000.ART` and the other original files. The OpenGL build defaults to
fullscreen Polymost at desktop resolution. The launcher also offers Classic,
windowed modes, other resolutions, and sound and MIDI settings. Select
**Start** to watch the original attract demos. Press **Esc**, choose
**Begin a New Game**, and select an episode and skill.

Use `--setup` to reopen the launcher. To launch directly from a particular content folder, run `lameduke32.exe --data D:\Games\LameDuke --no-setup`. Use `--classic` or `--polymost` and `--windowed` or `--fullscreen` to override the saved choices for that run.

**Game Options** has video, sound, mouse, controller and keyboard pages.
Use **Keyboard Setup → Configure Keys** to change the primary and secondary
bindings. Both layouts can be restored there, or with `ld_keys_default` for
modern keys and `ld_keys_classic` for prototype keys in the console.

Choose **Begin a New Game → User Map** to browse `.map` files in the data
folder and profile. Pick a file and skill to start it.

| Action | Modern (default) | Classic |
| --- | --- | --- |
| Move forward and back | W, S | Up, Down |
| Turn | Left, Right | Left, Right |
| Strafe | A, D or Alt + turn | Right Ctrl + turn |
| Run | Shift | Shift |
| Jump, crouch | Space, Left Ctrl | A, Z |
| Fire, open or use | Right Ctrl, E | Left Ctrl, Space |
| Weapon selection, overhead map, inventory | 1–6, Tab, I | 1–6, Tab, I |

Mouse aiming is on by default. Move the mouse to turn and look, left-click
to fire and right-click to use. F7 toggles aiming in either layout. With
aiming enabled, the view responds on each 3D frame and retains vertical aim
while walking. Center View and hard landings return the view to level.
With aiming off, vertical motion moves forward or backward and horizontal
motion uses the original turn scaling. Use `in_aimmode 1` for hold-to-aim
and `in_mouseflip` to change the pitch direction.
Esc opens the menu, backtick opens the console, Alt+Enter toggles fullscreen
and F12 takes a screenshot. Controller defaults include left-stick movement,
right-stick view, right-trigger fire and Start for the menu.

Debug is off by default. Use `--debug` at launch or `ld_debug 1` in the console
to enable the original debug mode. The shipped `GAME.CON` separately enables
god mode through the player actor's `strength 999` directive. Comment out that
line in a private copy of the data if you want to play with normal damage.
The original **High Scores** menu reads scores that the game saves in the
profile's `USERDEFS.TMP`.

Simulation, menus and 2D pages use a 30 Hz cadence. In live 3D play,
`r_interpolate 1` (the default) blends between updates and `r_interpolate 0`
uses the latest pose. `r_maxfps` caps the independent 3D frame rate
(`0` is unlimited). `r_vsync` selects synchronization (`0` off, `1` on).
Frame Rate Limit and VSync are also available under **Video**.

The Windows profile lives in `%APPDATA%\lameduke32`. `lameduke32.cfg` stores
game and launcher settings and input bindings. `lameduke32_cvars.cfg` stores
console variables and aliases. The thumbnail-free save and restore lists
show the episode, level and timestamp from each native `.lds` slot. Slots
are numbered 0–7 in the menus, console and filenames, from `game0000.lds` through
`game0007.lds`. Set `--userdir DIR` to use a separate writable profile.

Run `recorddemo [NAME.dmo]` in the console before starting a new game on a
shipped map with debug off. `stopdemo` writes the recording to the profile.
Each native demo contains the fixed-update commands for one continuous level
segment, using the original mouse command format. Opening a menu, pausing,
changing view size, restoring, leaving the level or quitting ends the
segment. Add `--no-debug` to the headless replay command below when playing
back a new recording.

For diagnostics, use `--map-view --data DIR L1.MAP` to explore a map and `--headless --data DIR --userdir PROFILE --demo FILE` to replay a recording without opening a game window.

### LameMapster32

Open a v5 board with `lamemapster32 --data DIR FILE.MAP`. In 3D mode, aim at a
floor and press **Alt+G** to toggle groudraw. Ken's editor used **G**. Mapster32
uses **G** for numeric texture entry. **Alt+V** opens the tile picker for the
floor's height tile and **V** selects the surface texture. The choice of height
tile and the groudraw flag can be edited independently.

**E** toggles the v5 texture un-expansion flag on the aimed floor or ceiling.
Classic and Polymost apply it to flat textures. Groudraw uses its own fixed
height grid and texture sampling, as in the December 1994 renderer. The 2D
sector information and **F7** show **Bump-map number** for both surfaces. In
F7, the flags row includes groudraw (hex value `2`). The 1994 renderer only
draws floor groudraw. The editor preserves the ceiling fields in the map.

Alternate wall links follow the target wall when its index changes. Deleting
that wall clears both fields to `-1`. A sector split inherits the original
sector's heightmap fields on both sides. A join uses the first selected
sector's attributes. The extras table keeps stable indices during geometry
edits, and undo and redo restore the historical fields with the geometry.

The reference build (`source/lameduke/reference`) is the validation reference:

```powershell
& C:\msys64\mingw64\bin\python.exe -B tools\build_lameduke.py --cc C:/msys64/mingw64/bin/gcc.exe --release
.\lameduke32-reference.exe --data D:\Games\LameDuke --userdir D:\Games\LameDuke32-user --sound
```

Keep writable user directories outside the original asset directory.

### Linux

On Ubuntu, run these commands from the root of a Linux checkout.

```sh
sudo -n apt-get update
sudo -n apt-get install build-essential pkg-config git python3 \
    libsdl2-dev libgl-dev libasound2-dev libflac-dev libvpx-dev
make -j"$(nproc)" lameduke lamemapster32
./lameduke32 --data /path/to/lameduke --windowed --classic
./lamemapster32 --data /path/to/lameduke L1.MAP
```

The x86-64 build uses the shared C rasterizer. Install `nasm` for an x86
build that uses assembly. Vorbis support is bundled. The Linux LameDuke
targets use the shared build with the startup window disabled. The game
accepts the same data, profile and video switches as on Windows. The
Linux profile defaults to `$XDG_CONFIG_HOME/lameduke32` or
`~/.config/lameduke32`.

To link-check the other NBlood ports with their GTK startup windows, install
`libgtk2.0-dev` and use a separate object directory.

```sh
sudo -n apt-get install libgtk2.0-dev
make -j"$(nproc)" duke3d rr exhumed blood obj=obj/linux-nblood
```

WSL2 can build in a clone under the Linux home directory and read the
original data through `/mnt/d`. See the [WSL replay, smoke and editor
checks](tools/lameduke/README.md#linux-validation-from-windows) for validation.

## DEF files and replacement packs

LameDuke loads `lameduke.def` through the shared Build filesystem. Use
`-def FILE` or `-h FILE` to select a different primary DEF. A profile can set
`DefFile` under `[Setup]` in `lameduke32.cfg`. Repeat `-mh FILE` to add DEF
modules in command-line order. DEFs can use `include` and `includedefault`.

Use `-j DIR` to add a loose pack and `-g ARCHIVE` to mount a GRP or ZIP
(including PK3/PK4). DEF includes and asset names resolve through Build's
search paths, which prefer loose files over archives. Use a loose
directory or ZIP for replacement images.
The [generated fixture pack](tools/lameduke/fixtures/defpack/README.md)
shows both the definitions and a capture command.

The launcher's **Enable "autoload" folder** checkbox starts off and persists
in the profile. It enables archives in `autoload/`, `autoload/lameduke/`,
and `autoload/<archive-name>/` for explicitly mounted archives. These
folders can live in the working directory, game data, profile or added
search paths. Use `-noautoload` for a single launch. Headless replay accepts
the explicit pack switches with autoload disabled.

Polymost uses Build's `texture` and `tile` hightiles, palette variants and alpha
cutoffs, detail and glow maps, skyboxes, MD2/MD3 models and voxels.
Specular and normal map definitions are parsed by Build. Their material
passes belong to Polymer. Define model frames against each final picnum
drawn by the 1994 CON appearance and rotation code. In Classic, imported
indexed tiles, palette remaps and KVX sprite replacements use the shared
software paths.

Tiles 49, 570 and 1408 keep their live ring or camera pixels. Tile 572
keeps its indexed reflection mask. Texture and model replacements,
voxel bindings and `tilefromtexture` leave those four IDs available to
the renderer effects. Sectors with heightmaps derive geometry and color from their
indexed tiles. A hightile leaves those samples intact. When deliberately
editing the underlying ART, keep the first 4096 column-major samples in
the geometry and color tiles as a 64×64 field. For parallax types 1 and 2,
a hightile follows the legacy sky projection and a skybox uses Build's
cube projection for that sky.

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

The standalone work established portable v5 world and CON state, native saves,
and x86/x64 canonical equivalence. The shared-engine module then took over as
the game target, followed by interactive play on the shared frontend and the
checkpoint 3 renderer effects. Validation now covers ordered Classic
presentation, Polymost appearance by draw identity, Classic framebuffer
regressions and tick-exact native live input and state. DOS live observations
are compared at gameplay milestones. See the [validation results](docs/lameduke/VALIDATION.md)
and [modernization roadmap](docs/lameduke/MODERNIZATION_ROADMAP.md).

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

