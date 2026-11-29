# Portable state foundation

This is the implementation contract for the x64/state work, not a claim of
portable saves or a complete canonical snapshot exporter. The full game is
still x86. Original LDV/DOS captures and their existing comparison policy stay
available throughout migration.

## World records: first completed boundary

`include/ld_world.h` now owns LameDuke's sector, wall, sprite and extra records.
The engine and game consume that single definition instead of maintaining two
copies. All members have explicit integer widths and signedness, including
unsigned byte flags/panning and both wall-neighbor pairs. Packed sizes remain
37, 35, 38 and 10 bytes. No modern Build world records are substituted.

The field lists also define `engine/v5_io.c`'s explicit little-endian codecs.
They preserve every record byte, including unused bits and inactive neighbor
fields. `engine/v5_board.c` uses those codecs in production, replacing the raw
structure reads/writes previously inside `engine.c`. Header positions and counts
also have explicit wire encoding. Historical status-list save order, sprite
insertion and post-load `updatesector` ordering remain.

This removes a native-`long`/plain-`char` dependency from world records, not from
all engine arithmetic or pointer APIs. Animation APIs still take historical
`long *`; they must migrate to fixed-width values and typed world references
before an LP64 game can run. Player, CON and pointer-bearing records remain
separate work. Packed world storage also remains necessary for the documented
historical adjacent-record compatibility views.

The production board adapter still uses the current CRT/path policy. The VFS
cutover replaces its descriptor operations; it keeps these historical codecs.
There is no second raw-structure reader/writer or automatic fallback. No new
asset discovery, map-selection route or save format is introduced.

Malformed boards now fail on short headers/records, counts beyond array
capacities and invalid sprite-list heads. Unsupported versions close their
file descriptor instead of leaking it. Sector -1 retains the existing explicit
compatibility backing; more-negative sector heads and negative status heads are
rejected. These are deterministic invalid-input policies, not changes to valid
map gameplay. The loader still mutates the current world while reading, as the
historical path did; this is not transactional level replacement. Content/level
integration must validate a load before replacing a live session.

## Pointer audit and canonical export gate

The current x86 comparator relocates values that fall inside known target
extents at audited candidate slots. That established policy remains unchanged.
It is not a serializer: a range test cannot distinguish every scalar from a
reference in mixed storage, and it cannot reconstruct unexported session state.
Do not turn it into save relocation or widen it to arbitrary words.

| Storage | Actual meaning and required native representation |
|---|---|
| `script[]` | Mixed opcodes, numeric operands, action/move data, labels and branch/state references. `script[0]` is the compiled end pointer. Track scalar/reference identity when the compiler emits or copies a value; preserve it through label aliases, includes, overwritten scratch words and branch fixups. Encode references as script-word indices with an explicit bytecode version. Never infer them from the integer's address range. |
| `labelcode`, compiler text/cache pointers | Compiler scratch, freed/popped after `loadefs`; not a live-world save schema. Compilation must produce the reference metadata needed after that storage disappears. |
| `hittype[][1]` and `[4]` | Action/move references for CON actors, but also sector numbers, counters, shades, coordinates and `msx` indices for other effects. Reused/free rows may retain old values. A current sprite type alone does not prove every retained cell's origin. Reference kind must follow assignments/copies and resets; scalar writes must clear that kind. Preserve numeric values even if equal to a valid process address. |
| `actorscrptr`, `scriptptr`, `insptr`, `parsing_actor` | Actual nullable script references. Use checked script indices and explicit null/end semantics; retain inactive/stale state that the regression profile currently observes. |
| `animateptr` | Pointers to historical world scalar fields. Use world kind, record index and field ID, with active-range and field-width checks. A raw byte offset is insufficient if native layout changes. Audit inactive slots too; do not silently drop them from comparison. |
| `ps[].music` | A reference into the music-name tables. Encode table/row/position or another stable content reference; do not serialize the process pointer or copy a borrowed string as its identity. |
| `user_quote` | Nullable reference into `typemessage` or the fixed quote table. Retain target identity and offset independently of text contents. |
| Tile/framebuffer/cache/device addresses | Runtime resources. Rebuild or bind them from stable identities; they are not gameplay integers merely because the current code stores them in `long`. Renderer side effects still require the separate schedule audit. |

Source anchors: `game/gamedef.c` (`transword`, `transnum`, `parsecommand`,
`loadefs`, `parse`, `execute`); `game/{premap,sector,actors,game}.c` actor-cell
writes; `game/sector.c` animation targets; `validation.c` extent registration;
`tools/lameduke/compare_native.py` candidate-slot normalization.

The next canonical exporter must describe fixed-width scalar fields and tagged
references explicitly, without exposing native struct offsets or addresses.
The wire version must identify its schema and reference/command semantics.
Unknown references must produce a precise validation error, not a guessed
target, omitted field or disabled check. Native fixed-width values retain the
prototype's arithmetic behavior; host pointers retain the platform's full width.

Before pointer-width changes, export old and canonical observations together
and compare the complete corpus semantically, including auxiliary state,
inputs and frame schedules. Test address-like numeric literals, state/action/
move aliases, stale actor rows, nulls, end references, malformed references and
changed content. Do not declare the canonical gate complete merely because
existing numeric addresses happened to normalize successfully.

The canonical observation schema can share field/reference definitions with
native saves, but a trace is not a complete save. Save/load continuation also
needs content identity, CON/animation/RNG/clocks, logical audio observations,
session state and resource reconstruction. Keep physical devices and persisted
configuration out of saved gameplay. DOS save import remains deferred; no new
writer may continue the process-pointer format as a second shipping system.
