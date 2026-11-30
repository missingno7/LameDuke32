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
all engine arithmetic or pointer APIs. Animation targets now use typed world
references and fixed-width values as described below. Player, CON and other
pointer-bearing records remain separate work. Packed world storage also remains
necessary for the documented historical adjacent-record compatibility views.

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

### CON emission identity: implemented boundary

`gamedef.c` now routes compiler word stores, copies, label definitions and
branch fixups through typed emission helpers. `ld_con_metadata.h` defines the
game-owned semantic value: scalar, script-word reference, or an address-derived
expression. `game/con_metadata.c` contains the portable observation/OR rules.
No integer-range scan decides a word's identity. Original compiled values and
the interpreter remain unchanged; metadata is checked against every allocated
script word after compilation. A mismatch identifies the offending word.

Labels propagate their identity through aliases and nested includes before the
compiler releases its text/label cache. Actual stores replace the destination
kind. Recompilation resets the scratch label table, but preserves word metadata
where the original compiler leaves values untouched, including the unused tail
and discarded scratch words. `script[0]` has an explicit end-reference identity.
Word/label capacity overruns now fail before their corresponding metadata/value
store instead of writing outside those arrays; this is not a general CON input
validator.

Symbolic OR preserves a reference only for identities independent of its host
address: OR with scalar zero, or the same reference with itself. Other mixed
OR operations retain their original numeric result and carry an address-expression
kind. Canonical observation reports that case explicitly as unportable; it does
not guess a target or silently reinterpret it as a scalar. A numeric literal
equal to a real script address remains a numeric literal.

This is provenance, not full operand-role/type validation. A historical label
used in a numeric opcode or flag position can still be address-dependent even
when its origin is a simple reference. Audit those uses before changing the
interpreter/storage semantics. The actor scratch-cell values still need
portable runtime storage, in addition to the provenance described below.
The full canonical snapshot/export gate and x64 game remain incomplete.

The read-only semantic observation API can already produce address-independent
compiled-word observations. The original game assets yield 786 reference words
and 5,358 scalar words across the full 6,144-word allocation, identically in
debug and optimized builds. Original LDV extents and the old comparator remain
unchanged; they do not yet serialize this metadata or represent portable saves.

Rednukem's `gamedef.cpp` uses `bitptr`, `scriptWriteValue`,
`scriptWriteAtOffset` and `scriptWritePointer` for the same emission-time
distinction, including relocation during script resizing. Those are static
helpers over its modern VM/global/compiler types, not a reusable standalone
compiler service. LameDuke keeps its earlier grammar, untyped aliases and
retained-word semantics; importing that VM would change the authoritative core.

Retirement gate, now passed: CON storage holds fixed historical values with
tag identity, and the process-address bridge is gone (see below). The
value-kind/label provenance and semantic observations remain; there is one
runtime representation and no fallback.

### Actor-cell identity: implemented boundary

All five `hittype` cells now retain value provenance, including rows that are
free or reused. Eight constructor/interpreter stores copy the actual source
CON word's identity. Direct cell copies preserve it. Explicit scalar stores
replace it, while compound updates and self-negation of references become
address-expression observations instead of being guessed back into references.
Scalar updates stay scalar. Original values and prefix/postfix results remain
unchanged; sprite deletion itself does not clear cells or their identity.

The audited production boundary covers 281 ordinary mutations, eight CON-word
stores, two cell copies and one raw restore across `actors.c`, `game.c`,
`gamedef.c`, `premap.c` and `sector.c`. It includes the `t`/`data` row aliases.
The lexical write guard rejects raw mutations through these reviewed names and
checks the known bulk-restore boundary. It is not a general C alias/taint
analyser; new aliases, pointer escapes or operand roles still require review.

`actor_state.c` owns the fixed-width cells and their private identity
table. `actor_metadata.c` supplies portable update/observation rules using the
CON reference kinds. Neither source infers identity from address ranges or the
current sprite picture. A scalar whose value happens to equal a script address
remains scalar. Each raw LDV snapshot checks every declared actor reference
against the actual value; invalid metadata fails export with a precise cell.
Address-expression cells are reported while raw bytes remain available, and
their semantic observations refuse canonical interpretation. The untyped raw
save restore and its unclassified kind are retired with the raw save path;
native saves carry each cell's tag explicitly.

This remains value provenance, not a verifier for arbitrary C/CON arithmetic
or a complete canonical snapshot. Reference use in numeric roles still needs
the operand audit described above. The native save schema must retain cell
identity explicitly, and content identity must precede reference reconstruction.
The long-lvalue binding is retired: cells are `int32_t` with the same explicit
store/copy/update semantics and no parallel runtime mode. Full canonical
export remains a subsequent gate before the complete x64 game. Animation and text reference storage have migrated below.

### Animation world references: retired pointer storage

`ld_world_ref.h` defines versioned semantic IDs: object kind, record index and
field ID, each a `uint32_t`. These are neither native addresses nor member byte
offsets. `engine/world_ref.c` resolves sector ceiling/floor Z, wall X/Y and sprite
X/Y/Z against supplied historical-world backing. A reference can rebind to new
storage without changing identity. Null is the all-zero tuple; malformed kinds,
fields and indices fail rather than becoming null or arbitrary pointers.

The animation list now owns only these identities. Its old `animateptr` array,
pointer-taking registration/lookup API and historical-long numeric list storage
are removed. Goals, velocities and count are `int32_t`; sector numbers are
`int16_t`. Registration and lookup compare tuples. Stepping accesses the actual
world field through checked read/write operations. No modern world or new
animation algorithm is substituted.

Bounds use allocated world capacity, not active map counts: inactive entries
and original references to allocated inactive records survive. The documented
`wall[-1]` view has its own object kind, with index zero and X/Y field IDs. Its
coordinates map to bytes 2/6 of the final allocated sector record. Codec-backed
access preserves that exact little-endian cross-field view without depending
on host byte order or accepting general negative-index references.

Completion, reverse traversal, compaction and level reset retain historical
inactive slots. The 511-entry registration limit is checked before retarget
lookup, retargeting still returns `animatecnt-1`, and rider displacement uses
the full velocity/tics delta before overshoot clamping. Lift callbacks still
observe the old floor value before the field write. Those deterministic quirks
remain authoritative.

The LDV0001 observer synthesizes the original 512 pointer words at registration
and every snapshot, retaining extent name, size, order and inactive entries.
Projection refuses invalid identities or addresses wider than its 32-bit wire
format. This validation-only view is never read by gameplay and is not a save
relocator, runtime fallback or canonical exporter. The complete x64 game still
requires the remaining reference migrations and canonical observation schema.

Tests compare the actual production functions against separately compiled
previous pointer-function bodies, including all list slots, world/player bytes
and ordered callbacks. Portable field tests check rebinding, malformed inputs,
unaligned packed fields and wall-tail bytes on ILP32, LLP64 and LP64. Evidence
and raw-corpus comparisons are in [VALIDATION.md](VALIDATION.md).

### Song and chat references

The player record stores a 32-bit song ID. Zero means no selection, 1–40 select
episode/level rows, and 41–50 select environment rows. This keeps the old
identity comparison even when CON places the same filename in several rows.
The game resolves the selected name at playback and passes it to the existing
audio path. A malformed song selection skips the playback request. An invalid
environment selection still advances the effect and leaves the current song.

The chat source is either none or the shared typing buffer. The packet handler
still clears the first byte after setting the timer. Drawing reads the current
buffer on each frame, and help quotes still use the existing player quote
index. Neither the runtime nor a future save needs a pointer into these tables.

Raw LDV0001 snapshots preserve the 176-byte player rows and original pointer
words for music and chat. The observer reports invalid IDs instead of guessing
addresses. Native saves store the song and chat IDs directly; the
transitional raw-save handling is retired. A restored song ID starts new
device playback from the beginning.

### CON actor roots and interpreter cursor

`ld_con_ref.h` defines a 32-bit nullable script ID. Zero is null, and nonzero
values store the script word index plus one. An empty span may observe an
end cursor. Reads require the full requested span, including all four words
of an actor header. The compiler replaces the actor table on recompile and
records the current actor header as an ID. Constructors and render effects
borrow the corresponding header at the point of use.

The interpreter advances an index and saves a return index across state
calls. Conditional branches, else branches and state calls resolve the actual
operand only when compiler provenance identifies it as a valid script
reference. A malformed tile declaration, out-of-buffer read or invalid jump
stops with a specific diagnostic. An out-of-range runtime tile has no actor
definition. The opcode sequence, numeric operands, and action/move value
copies retain their historical semantics.

The compiler write cursor and saved branch fixup positions now use the same
nullable IDs. Reading or writing a word requires a one-word span. Constructing
the final reference can use the empty span at the end. Label references use
IDs in a four-byte scratch table, alongside the existing label provenance.
When a label or branch enters the current bytecode, the compiler turns its ID
back into the old reference word. The cache allocation order and size, emitted
scalars and reference targets, alias identity, and unused tail are preserved.

LDV0001 projects the original `actorscrptr`, `insptr`, `parsing_actor` and
`scriptptr` words at observation time through `ld_con_reference_bits()`.

### CON bytecode words and actor cells: fixed-width storage

`script[6144]` and `hittype[4096][5]` are `int32_t`. Every word and cell holds
its historical 32-bit value. A scalar holds its exact bits. A reference to
script word `k` holds `ld_con_reference_bits(k)`, which is
`LD_CON_HISTORICAL_SCRIPT_BASE + 4*k`. The base is `0x0026B6C8`, the linear
address of `script[]` in the original D3D.EXE under its calibrated DOS/4GW
layout. All 84 DOS captures in the corpus confirm it: their `scriptptr`,
actor roots and action/move cells are this base plus a word offset.
`ld_con_reference_base()` in `game/con_ref.c` is the only source of the
projection. No process address remains in either array.

Identity comes only from provenance. The compiler's word metadata and the
actor-cell tags carry scalar, script-reference (word index) or
address-expression kinds. No code classifies an integer by its range. The
bytecode semantic version is 2.

This is a deliberate refinement of the earlier plan to store raw word
indices. Saves and canonical observations encode a reference as kind plus
index. The runtime keeps the historical bits so that every numeric use of a
reference reproduces the original executable's value, without a second
projection step at each consumer. That covers retained compiler OR
arithmetic, an address-like scalar compared with an action, and a sector
effect reading a stale action cell as a number. The fixed base also makes
mixed address expressions portable bits.

| Operand role | Implemented rule |
|---|---|
| Branches, else arms, state calls | Resolved from the compiler tag only. A missing or non-reference operand stops with a specific diagnostic. |
| Numeric opcode operands | The signed 32-bit word. A reference or expression in a numeric position yields its deterministic historical value. |
| `CON_ACTION`, `CON_MOVE`, actor constructors | Copy the source word's bits and tag into the cell (`ld_actor_from_script`, by word index). |
| `CON_IFACTION`, `CON_IFMOVE` | Compare the 32-bit values. With one fixed base, this equals identity comparison for two references. It reproduces the DOS numeric result for mixed scalar/reference cases. Scalar zero never equals a real reference. |
| `execute`, `animatesprites` (action, 5 words), `move_actor` (move, 2 words) | `ld_actor_script_span(row, cell, words)` resolves tagged references whose full span fits. Scalar zero is the historical null. |
| Any other value at a dereference | An address-like scalar, an address expression, or a reference without its span behaves as null. The first occurrence emits a diagnostic, and a counter tracks the rest. The original would read arbitrary memory there (see R11). The corpus never reaches this rule. |
| Sector effects and other numeric cell uses | Unchanged numeric arithmetic on the stored bits. Compound updates of a reference cell become address expressions. |

Free and reused rows keep their tags until historical code writes them. The
lexical write audit now rejects any raw bulk read into the cells. The raw
save restore hook and the unclassified kind are retired with the raw save
path. That kind's former tag value is still rejected at observation and
import. The branch address-consistency check now compares tags with the
fixed projection rather than with process addresses.

An earlier instrumented replay audit (`obj/lameduke/con-role-audit/`)
covered the bytecode reads and 274 direct actor-cell reads across all 83
recordings. It observed reference-valued reads only at the action and move
presence checks, dereferences and comparisons. The rules above are explicit
policies for content outside that coverage.

### Native save format v1

The raw `saveplayer`/`loadplayer` record dump is removed. Slots 1–8 now
write `SAVE___n.LDS` in the user profile through a sibling temporary file,
then replace the slot. A file contains:

* the `LDSAVE` magic, format version 1, the CON semantic version and the
  payload size;
* FNV-1a 64-bit content identities of the compiled CON image and of the
  resolved board source. The CON identity covers every word value and tag,
  the actor roots and the song tables;
* a little-endian payload of at most 1 MiB, followed by a CRC-32.

The payload uses the `engine/v5_io.c` record codecs for the full world
backing and both sprite-list families. It also stores:

* player rows, with song and chat IDs;
* actor cells as bits plus tags;
* animwall, msx and msy;
* active animations, as stable world references in slot order;
* both RNG states and `randomstash`;
* the logical clocks and command state;
* CON runtime globals and near-tag results;
* pause and camera state;
* pending lava, mirror and water effects. The lava drop schedule changes
  the number of libc RNG draws.

Loading validates the whole file into temporary state first. That covers
counts, list topology and acyclicity, and every script, world, player, song
and chat reference. Only then does it replace the live session and restart
live pacing from the restored clocks. Truncated, oversized, corrupt,
wrong-version and wrong-content files are rejected with a message, and the
live session is left untouched. Old `.SAV` files are left in place and
reported as unsupported; DOS save import remains deferred.

There are three known v1 limits:

* A save while sound 32 is active is refused. Its completion affects
  sector-effector passengers, and that needs device-independent logical
  completion state.
* The board identity is recomputed at save time instead of being captured
  at level load.
* Authored sprite sector −1 is rejected. No original board uses it.

`tools/lameduke/test_native_save.py` saves and then continues 40 ticks.
A fresh process loads the save and replays the same 40 ticks; both must be
byte-identical in debug and release. It also runs 12 rejection controls.

### Remaining state/reference work

The current x86 comparator relocates values that fall inside known target
extents at audited candidate slots. That established policy remains unchanged.
It is not a serializer: a range test cannot distinguish every scalar from a
reference in mixed storage, and it cannot reconstruct unexported session state.
Do not turn it into save relocation or widen it to arbitrary words.

| Storage | Actual meaning and required native representation |
|---|---|
| `script[]` | Implemented: `int32_t` historical values plus compiler tags, bytecode semantic version 2. References are projected at the fixed original base; canonical form is kind + word index. |
| `labelcode`, compiler text/cache pointers | Compiler scratch, freed/popped after `loadefs`; not a live-world save schema. Compilation must produce the reference metadata needed after that storage disappears. |
| `hittype[][1]` and `[4]` | Implemented: `int32_t` cells with tags following assignments, copies and updates; dereferences resolve tags only; native saves store bits plus tags. Numeric effect uses are unchanged. |
| `actorscrptr`, `insptr`, `parsing_actor` | Implemented nullable script IDs with checked spans. Raw validation retains the legacy words. |
| `scriptptr` | Implemented as a checked compiler emission ID, including the final cursor and one-past end semantics. Raw validation projects the legacy word. |
| Animation targets (formerly `animateptr`) | Implemented world kind, record index and field ID, with allocated-capacity and allowed-field checks. Runtime pointer storage is retired; inactive slots remain observed through validation-only legacy projection. Full canonical wire export remains pending. |
| `ps[].music` | Implemented song ID identifying an exact music table row independently of its filename. Canonical saves will also need content identity. |
| Chat source (formerly `user_quote`) | Implemented nullable typing-buffer source ID. The actual assignment site always selected the buffer start. Help quotes already use the separate player quote index. |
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
