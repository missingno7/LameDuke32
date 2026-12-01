# LameDuke32 module

LameDuke32 runs the December 1994 prototype on shared Build, MACT and AudioLib.
Build `lameduke` for the game and `lamemapster32` for the editor. See
the [root README](../../README.md#lameduke32) for data and profile setup.

The gameplay, frontend and editor code live in [src](src). Core gameplay
uses the `game.cpp`, `actors.cpp`, `player.cpp`, `sector.cpp`, `premap.cpp`
and `gamedef.cpp` structure used by the other ports. `engine_1994.cpp`
adapts Build to gameplay and `v5_io.cpp` handles historical map records.
Windows resources are in [rsrc](rsrc).

The [test oracle](../../tools/lameduke/oracle) builds as the opt-in
`lameduke-reference` target. See the [tool guide](../../tools/lameduke/README.md)
for replay, map and live checks and the [architecture notes](../../docs/lameduke/ARCHITECTURE.md)
for module ownership.
