# Polymost integration

In `ENGINE_19941230`, shared Polymost uses the December 1994 geometry,
sprite appearances and compatibility flags. The game supplies logical
visibility, ART, palette and effect updates through the same view path as
Classic. GPU FOV, culling and draw submission are local to presentation.

V5 maps retain two neighbor pairs. The historical wall traversal uses pair
1 for openings and bottom swap. Indexed heightmap geometry and colors come
from the authored ART samples, even with hightile replacements. Legacy
projection applies to parallax types 1 and 2, with shared cube composition
for skyboxes.

Shared DEF definitions can replace ordinary texture, sprite and model
materials. Tiles 49, 570 and 1408 use live effect pixels. Tile 572 keeps its
indexed reflection mask. Model frames bind to the final display picnum
selected by the 1994 animation and rotation code.

Run the module checkpoint with a real OpenGL context. It compares all 83
recordings against the Classic oracle by sprite/surface appearance and
ordered overlay, with exact replay schedules. See [render effects](RENDER_EFFECTS.md)
and the [tool guide](../../tools/lameduke/README.md).
