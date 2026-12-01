# NBlood / Rednukem / PCExhumed / LameDuke32

This fork brings LameDuke32 to the NBlood family of Build game ports,
alongside NBlood, Rednukem, and PCExhumed.

## LameDuke32

LameDuke32 runs the December 30, 1994 prototype of Duke Nukem 3D on the
shared Build engine. The prototype has its own levels, weapons, and
effects, including animated lava, water reflections, and camera screens.

![LameDuke32 in Classic mode on the first level](docs/lameduke/screenshot.png)

### Installing

1. Download the `lameduke32_` archive for your platform from
   [Releases](https://github.com/missingno7/LameDuke32/releases) and extract it
   into a new folder.
2. Keep the following files from the original December 30, 1994 release
   together in one data folder. You can use the folder you already extracted
   or copy the files next to LameDuke32.

   * `GAME.CON`, `DEFS.CON`, and `MUSIC.CON`. The latter two are included by
     `GAME.CON`.
   * `PALETTE.DAT`, `LOOKUP.DAT`, `TABLES.DAT`, and
     `TILES000.ART` through `TILES007.ART`.
   * `L1.MAP` through `L8.MAP`, `M1.MAP` through `M7.MAP`,
     `N1.MAP` through `N8.MAP`, `O1.MAP` through `O4.MAP`, and
     `WAR1.MAP` and `WAR2.MAP`. Keep `L9.MAP` and `M8.MAP` to play or
     edit the optional v4 boards.
   * All original `.VOC` files except `COPTER.VOC` for sound effects.
     For music, copy `BROWNEYE.MID`, `E2M1.MID`, `FASTWAY.MID`, and
     `MISTACHE.MID`.
   * `MYDEMO_0.DMO` through `MYDEMO_7.DMO` for the original attract demos.
   * `USERDEFS.TMP` optionally imports the original high score table.
     `SETUP.DAT` is optional legacy setup data.

3. On Windows, run `lameduke32.exe`. Select the data folder in the launcher,
   choose a video mode, and click **Start**. Use `--setup` to reopen the
   launcher, or run `lameduke32.exe --data "D:\Games\LameDuke" --no-setup`
   to start directly.
4. On Linux, run `./lameduke32 --data /path/to/lameduke`.
5. Press **Esc**, choose **Begin a New Game**, and select an episode and skill.

Windows stores settings and saves in `%APPDATA%\lameduke32`. Linux uses
`$XDG_CONFIG_HOME/lameduke32` or `~/.config/lameduke32`. The original game
data is supplied separately. You can leave the DOS executables in the
original archive.

### Features

* The Windows launcher, in-game settings, and rebindable keyboard, mouse,
  and controller controls.
* Mouse aim, autorun, interpolated movement, and an uncapped 3D frame-rate
  option. Set the frame-rate limit to 0 and turn off VSync for uncapped play.
* Classic software rendering, Polymost OpenGL, and DEF texture replacements.
  See the [replacement pack guide](docs/lameduke/CONTENT.md).
* Native saves, quicksave, and level-entry autosaves. Play custom maps from
  **Begin a New Game → User Map**.
* LameMapster32 for map editing, including historical floor heightmaps.
* Windows and Linux builds, with support for the v4 maps `L9.MAP` and
  `M8.MAP`.

### Accuracy

Gameplay and demo determinism are checked against a reconstruction of the
original executable. The [validation notes](docs/lameduke/VALIDATION.md)
describe replay coverage and the comparison rules for the two renderers.

### Controls

Switch layouts or rebind keys under **Game Options → Keyboard Setup**.

| Action | Modern (default) | Classic |
|---|---|---|
| Move forward and back | W / S | Up / Down |
| Turn | Left / Right | Left / Right |
| Strafe | A / D or Alt + turn | Right Ctrl + turn |
| Run / toggle autorun | Shift / Caps Lock | Shift / Caps Lock |
| Jump / crouch | Space / Left Ctrl | A / Z |
| Fire / use | Right Ctrl / E | Left Ctrl / Space |
| Weapons / map / inventory | 1–6 / Tab / I | 1–6 / Tab / I |
| Quicksave / quickload | F6 / F9 | F6 / F9 |
| Toggle mouse aim | F7 | F7 |
| Menu / console | Esc / backtick (grave accent) | Esc / backtick |

Mouse aim is on by default. Left-click fires and right-click uses doors
and switches. The controller defaults use the left stick for movement,
right stick to look, right trigger to fire, and Start for the menu.
Alt+Enter toggles fullscreen and F12 saves a screenshot.

### LameMapster32

Run `lamemapster32 --data /path/to/lameduke L1.MAP` (use
`lamemapster32.exe` on Windows). In 3D mode, aim at a floor and press
**Alt+G** to toggle its historical heightmap and **Alt+V** to choose its
height tile. Press **V** to choose the visible texture. See the
[editing guide](docs/lameduke/CONTENT.md#historical-map-editing).

### Building

#### Windows MSYS2

In the MSYS2 MinGW x64 shell, run these commands from the checkout.

```sh
pacman -S --needed git make mingw-w64-x86_64-toolchain
make -j2 lameduke lamemapster32 SDLCONFIG= LTO=0 obj=obj/lameduke-ci
```

#### Linux

On Ubuntu, run these commands from the checkout.

```sh
sudo apt-get update
sudo apt-get install build-essential pkg-config git python3 libsdl2-dev \
    libgl-dev libasound2-dev libflac-dev libvpx-dev
make -j2 lameduke lamemapster32 STARTUP_WINDOW=0 obj=obj/lameduke-ci
```

### Credits and license

Thanks to the original LameDuke developers, Ken Silverman for Build, and
the EDuke32, NBlood, Rednukem, PCExhumed, and LameDuke reconstruction
contributors. See [AUTHORS.md](AUTHORS.md). The port code is distributed
under the [GNU GPL version 2](package/common/gpl-2.0.txt) and the Build
engine has its own [license](package/common/buildlic.txt). The release
archive contains no original game data.

### Development

See the [module architecture](docs/lameduke/ARCHITECTURE.md) and
[validation tools](tools/lameduke/README.md) for the test oracle,
replay checks, and developer commands.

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
