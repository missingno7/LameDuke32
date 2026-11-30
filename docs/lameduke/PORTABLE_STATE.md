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

Retirement gate: when CON storage migrates, replace process-address words with
stable script references and remove the current address-consistency bridge.
Keep the value-kind/label provenance and semantic observations. Do not retain
address/index variants as competing runtime modes or add an automatic fallback.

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

`actor_state.c` owns the current historical-long binding and private identity
table. `actor_metadata.c` supplies portable update/observation rules using the
CON reference kinds. Neither source infers identity from address ranges or the
current sprite picture. A scalar whose value happens to equal a script address
remains scalar. Each raw LDV snapshot checks every declared actor reference
against the actual value; invalid metadata fails export with a precise cell.
Unclassified/address-expression cells are reported while raw bytes remain
available, and their semantic observations refuse canonical interpretation.

The old raw save reader has no type information. Its actual read count now
marks every touched cell unclassified, including a partly overwritten cell.
Failed/empty reads leave identity alone. Copies/updates of unknown data retain
that status; an explicit known store can replace it. No pointer-range scan or
new importer attempts to repair a legacy save. This keeps the existing x86
path's behavior without claiming portable or DOS-save support. Remove this
restore hook together with the raw save path at the agreed native-save gate.

This remains value provenance, not a verifier for arbitrary C/CON arithmetic
or a complete canonical snapshot. Reference use in numeric roles still needs
the operand audit described above. The native save schema must retain cell
identity explicitly, and content identity must precede reference reconstruction.
Retire the long-lvalue/address binding when actor runtime storage migrates;
keep the explicit store/copy/update semantics, without parallel runtime modes.
CON runtime references and full canonical export remain subsequent gates before
the complete x64 game. Animation and text reference storage have migrated below.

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
addresses. Transitional saves still have their old layout. Their writer zeros
the music word in the saved copy, and their reader clears every music slot it
touches, including a partially read word. Playback was never restarted by
this load path, so the next authored song selection establishes the ID.
The transitional read/write handling retires with the raw save path.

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
`scriptptr` pointer words at observation time. The reference-valued bytecode
words and raw actor cells still need migration. Branch validation checks the
bytecode bits against their provenance. Remove that address consistency check
and the compiler's address projection once bytecode stores IDs directly.

Migrate bytecode values and actor action/move cells together. The constructor
copies, action/move opcodes, identity comparisons, renderer and actor motion
must agree on the value representation. Current dereferences in
`game/gamedef.c` and `game/game.c` consume reference-valued actor cells,
while many sector effects use the same cells as numbers. Audit the operand
roles before changing either side. Keep scalar values independent of
reference identity and report address expressions at the consuming operand.

An instrumented replay audit covered the bytecode reads through
`instruction_word` and 274 direct actor-cell reads in the five gameplay
units. All 83 recordings completed with the same schedules as the regular
optimized build. The only observed reference-valued reads were the action
and move presence checks, dereferences and comparisons listed below.

| Reads consuming references | Representation required at cutover |
|---|---|
| `CON_IFACTION`, `CON_IFMOVE` | Compare typed actor and script identities. Keep scalar zero distinct from any real script word. |
| `move_actor`, `execute`, `animatesprites` | Resolve known references against the script array with the span needed by each action or move consumer. Keep the existing null behavior. |
| Branches and state calls | The interpreter already resolves these from compiler provenance through a cursor ID. |
| Numeric opcode and sector-effect operands | The corpus observed no reference-valued reads at these sites. Custom content and stale save cells outside the corpus still require explicit policies. |

The audit hooks ran in a test-only executable and returned the original
values. The probe script is `obj/lameduke/audit_con_roles.py`. The raw logs,
generated sources and schedules are retained under
`obj/lameduke/con-role-audit/`. Replay coverage alone cannot prove that
unrecorded maps or arbitrary CON scripts avoid unsupported mixed roles.

### Remaining state/reference work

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
