# LameDuke32 maintenance roadmap

Keep the game and editor on the shared NBlood build and services. Keep
December 1994 collision, rendering and map semantics in `ENGINE_19941230`,
with the game-side adaptation in `engine_1994.cpp`. The logical world, CON
interpreter, original DMO cadence and save schema belong to LameDuke.

Run the [module validation matrix](VALIDATION.md) for changes to gameplay,
presentation or the host boundary. Treat DOS save import and original
multiplayer as outside the supported product scope.

## Code consolidation (2026-12-01)

Counts are added and deleted lines in each stage's patches. Net is the
number of lines the stage removed from the tree.

| Stage | Change | Added | Deleted | Net removed |
|---|---|---:|---:|---:|
| 1 | Unified menus and removed unreachable code | 179 | 1,659 | 1,480 |
| 2 | Shared logging and diagnostic cleanup | 51 | 63 | 12 |
| 3 | Removed matching-era scaffolding and retired adapter hooks | 868 | 1,564 | 696 |
| 4 | Aligned file names, headers, frontend symbols and debugger probes | 2,703 | 2,957 | 254 |
| 5 | Updated and condensed the project documentation | 353 | 4,642 | 4,289 |

The shared sprite-palette resolver supplies the 1994 sector ceiling palette
under parallax and the floor palette elsewhere. The game applies the bullet's
zero palette before animation and the conditional player-owner override.
These are draw values. The underlying shared Build sprite palette keeps
its world default.

The module checkpoint repeats canonical replay with
`LD_CHECK_WORLD_EXTENSIONS=1`. Every simulation return checks sprite palette,
blend, offsets, clipping distance and high cstat bits, sector fog and
stat extension bits, and wall palettes. See [the rendering rules](RENDER_EFFECTS.md)
and [gate details](VALIDATION.md).
