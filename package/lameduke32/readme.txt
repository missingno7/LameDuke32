LameDuke32 and LameMapster32
==========================

LameDuke32 runs the December 30, 1994 Duke Nukem 3D prototype.

Installing
----------

Extract this archive to a new folder. Use one folder to hold these files
from the original prototype archive. It may be the same as the extracted
program folder.

  GAME.CON, DEFS.CON, MUSIC.CON
  PALETTE.DAT, LOOKUP.DAT, TABLES.DAT
  TILES000.ART through TILES007.ART
  L1.MAP through L8.MAP, M1.MAP through M7.MAP,
  N1.MAP through N8.MAP, O1.MAP through O4.MAP, WAR1.MAP, WAR2.MAP

For audio, keep the original VOC files except COPTER.VOC and the
BROWNEYE.MID, E2M1.MID, FASTWAY.MID, and MISTACHE.MID music files.
Keep MYDEMO_0.DMO through MYDEMO_7.DMO for the attract demos.
L9.MAP and M8.MAP are optional v4 user maps. USERDEFS.TMP is optional
for importing high scores, and SETUP.DAT is optional legacy setup data.

On Windows, run lameduke32.exe and choose the data folder in the
launcher. Use --setup to reopen it. On Linux, run
./lameduke32 --data /path/to/lameduke. Press Esc, choose Begin a New Game,
and select an episode and skill.

Controls and options
--------------------

Modern defaults use W/A/S/D, mouse aim, left-click to fire, and E or
right-click to use. Under Game Options, Keyboard Setup switches to the
classic arrow-key layout or lets you rebind keys. Shift runs, Caps Lock
toggles autorun, F7 toggles mouse aim, F6 quicksaves, F9 quickloads, and
backtick (grave accent) opens the console. F12 takes a screenshot.

Video settings include Classic software rendering and Polymost OpenGL.
Open Begin a New Game, then User Map, to play a custom board. Run
lamemapster32 --data /path/to/lameduke L1.MAP to open the editor.
On Windows, use lamemapster32.exe for that command.

Credits and licensing
---------------------

Thanks to the original developers, Ken Silverman, and the EDuke32,
NBlood, Rednukem, PCExhumed, and LameDuke reconstruction contributors.
See gpl-2.0.txt and buildlic.txt for the code licenses.
Supply the original game data separately.

More information
https://github.com/missingno7/LameDuke32
