# LameDuke32 content and editing

## Replacement packs

LameDuke32 loads `lameduke.def` if present. Select a different primary DEF
with `-def FILE` or `-h FILE`, or set `DefFile` under `[Setup]` in
`lameduke32.cfg`. Repeat `-mh FILE` to load DEF modules in command-line
order. DEFs can use `include` and `includedefault`.

Use `-j DIR` to add a loose pack and `-g ARCHIVE` to mount a GRP or ZIP
(including PK3/PK4). Build resolves loose files before archives. Enable the
launcher's **Enable "autoload" folder** checkbox to load archives in
`autoload/`, `autoload/lameduke/`, and `autoload/<archive-name>/`. The
option starts off. Use `-noautoload` for a single launch. See the
[sample DEF pack](../../tools/lameduke/fixtures/defpack/README.md).

Polymost supports hightiles, palette variants, alpha cutoffs, detail and
glow maps, skyboxes, MD2/MD3 models, and voxels. Bind model frames to the
final picnum chosen by the prototype's actor animation. Classic supports
indexed replacements, palette remaps, and KVX sprites.

Tiles 49, 570, and 1408 keep their live ring or camera pixels. Tile 572
keeps its indexed reflection mask. If editing the ART used for a
heightmap, keep the first 4,096 column-major samples in the height and
color tiles as a 64×64 field. For parallax types 1 and 2, hightiles use
the legacy projection and skyboxes use Build's cube projection.

## Historical map editing

Open a map with `lamemapster32 --data DIR FILE.MAP`. The editor reads
version 4 and 5 boards. Keep a working copy of a map in a writable folder.

In 3D mode, aim at a floor and press **Alt+G** to toggle groudraw (the
historical heightmap renderer). Press **Alt+V** to choose the height tile
and **V** for the visible texture. Edit them independently. **E** toggles
the v5 texture un-expansion flag on the aimed floor or ceiling. Inspect
the **Bump-map number** for either surface in the 2D information panel or
with **F7**. The 1994 renderer draws groudraw on floors. The editor also
preserves the ceiling fields.

An alternate wall link follows its target when the editor changes wall
indices. Deleting the target clears that link. A sector split keeps the
original heightmap fields on both sides. A join keeps the first selected
sector's fields. The extras table keeps stable indices during geometry
edits, and undo and redo restore the historical fields with the geometry.
