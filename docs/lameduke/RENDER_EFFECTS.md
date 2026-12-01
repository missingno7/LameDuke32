# Rendering and gameplay effects

`view.cpp` drives the logical traversal and records the appearance needed for
display. `render_effects.cpp` owns the writes tied to original view calls.
It preserves their order with the demo and live simulation clocks. Extra
displays, interpolation, FOV changes and GPU culling leave gameplay state
intact.

| Effect | Logical behavior |
|---|---|
| Discovery and ART | Reference visibility decides exposed sectors, walls and sprites, tile use and logical residency. |
| Animated sprites | The logical pass applies timing, CON action, visibility, flip and palette rules before display. |
| Lava and water rings | Tile 49 uses a 128×128 logical field and the historical drop schedule. Visibility and ART residency control its RNG draws. |
| Cameras | Tiles 570 and 1408 take the 1994 camera viewport. Camera sprite state, horizon and screen selection advance in the logical pass. |
| Reflection | Tile 572 is an indexed coverage mask. The reflection follows the prototype's column and run rules with bounded framebuffer reads. |
| Walls and HUD | Forcefield and wall animation, weapon visibility, quotes and pause/sign pulses advance at their original call sites. |
| Sound | The effects boundary delivers logical sound requests; mixer availability does not drive gameplay. |

## Palette and sprite flags

In 1994 mode Build calls the game resolver for the initial sprite palette.
The resolver reads the sector's ceiling palette under parallax and its floor
palette elsewhere. Invalid sector indices give zero. The bullet uses zero before
animation. An APLAYER without a valid action can use its owner's palette
when the sector is valid and its floor palette is different from 2. Classic
and Polymost receive the same resolved values. World sprite palette storage
keeps its default even for laser tracers, casings and sprites reused after
a level change.

The 1994 draw path uses byte-wide world cstat. The settled can debris bit
7 toggle remains in gameplay state. Draw candidates clear it because shared
Build would otherwise vertically center those sprites. The can-shot fixture
compares the full 16-bit draw flags in both renderers.

## Presentation

Classic preserves the ordered 320×200 reference presentation stream.
The current viewport scales virtual 320×200 UI anchors, view margins and
camera outputs to the display mode. Interpolation breaks at teleports,
camera changes and sprite reuse. The demo gate uses exact simulation poses.

Polymost uses shared Build for accelerated presentation. It compares
appearance by draw identity while preserving overlay order. See
[Polymost](POLYMOST_PLAN.md) for material and projection behavior and
[validation](VALIDATION.md) for the trace and framebuffer contracts.
