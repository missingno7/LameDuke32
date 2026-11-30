# Native foundation validation

This is a measured checkpoint for the historical game/renderer baseline.
Shared NBlood/Rednukem service integration is progressing incrementally.

## Shared-engine integration spike

LameDuke runs as an NBlood game module on the shared Build engine and
frontend (`ldspike`, `source/lameduke/nblood`):

* the historical CON, actors, player, sectors and game loop, compiled as
  C++;
* `ENGINE_19941230` in the shared engine, following the PowerSlave
  `ENGINE_19950829` pattern;
* maps loaded through `engineLoadBoardV5V6`, with a small v5 sidecar.

The 1994 mode reproduces the standalone engine exactly on 22,272
differential queries across the 29 maps: `inside`, `updatesector`,
`clipmove`, `getzrange`, `hitscan`, `cansee`, `neartag`, sprite lists,
`clipinsidebox`, `krand`, `ksqrt` and the original sine/radar-angle
tables. The 1995 and EDuke32 modes reproduce their archived results bit
for bit, and exhumed, rr, duke3d and blood still link.

A mode-gated logical scan and mask feed in the shared classic traversal
reproduces the 1994 sprite candidate, tile-use and palette order.

| Gate | Result |
|---|---|
| Shipped demos, canonical LDC0001 traces and schedules vs the standalone oracle | 8/8 exact |
| Additional recordings, canonical traces and schedules vs the oracle | 75/75 exact, including the 5 documented UB cases |
| All 29 maps render in the shared classic renderer and Polymost | yes |

The DOS classifications carry over transitively, because the oracle
itself is verified against DOS: shipped 1/7 and additional 52/18/5. The
detached sprite-list head is the one representation difference, and the
canonical projection maps it back explicitly.

Receipts are in `obj/spike-verify/`. Lane notes are in
`obj/lameduke/lane-notes/spike/` (`spike-bringup.md`, `spike-diff.md`,
`compat1994.md`, `gameport.md`, `converge.md`). Reproduce with
`tools/lameduke/replay_shared.py`.

## Projection refactor and intended water reflection

The software projection follows EDuke32's two-parameter model,
`viewingrange` and `yxaspect`. One `renderSetAspect`/`dosetaspect`-style
function derives every per-primitive scale, and floor and ceiling spans
use an offset-indexed reciprocal row table. Three high-resolution bugs
reported in play are fixed: wall-aligned sprites drifted while turning,
floor and ceiling textures floated against walls, and flat sprites used
the wrong focal length. Classic and logical projections keep their
historical integer arithmetic.

The tile-572 water reflection now matches the author's evident intent.
Every marker pixel reflects the scene above its own water edge in the
same column. The original scanned only from row 99, so looking down left
raw magenta markers, and it carried runs across columns.
`--original-water` keeps the exact original compositor; see R13 in
[RECON_FEEDBACK.md](RECON_FEEDBACK.md).

`tools/lameduke/test_projection.py` renders a synthetic room at five
sizes and five yaws: gridded walls, floor and ceiling, all three sprite
types and a heightmap patch. The original 5c build failed all 20
native-resolution views, with grid agreement as low as 30% and wall
sprites up to 21 pixels off. The refactored build passes all 25 views.

| Gate | Debug | Release |
|---|---|---|
| x86 vs `renderer`, existing pointer normalization, no cosmetic mask | 83/83 | 83/83 |
| Exact input and frame/clock schedules | 83/83 | 83/83 |
| x86/x64 canonical traces and conversion proof | 83/83 | 83/83 |
| Shipped DOS: strict / cosmetic | 1 / 7 | 1 / 7 |
| Additional DOS: strict / cosmetic / documented UB | 52 / 18 / 5 | 52 / 18 / 5 |
| 29-map sweep (release) | — | 29/29 |

These additional checks ran on all four builds (x86 and x64, debug and
release):

* classic framebuffers with `--original-water` are 148/148 byte-identical
  to `renderer`;
* the 5a replay and purity proofs pass on 83/83 recordings;
* canonical state at 1280x720 and 2560x1080 is identical to classic on
  83/83 recordings;
* the projection test passes on the x64 release build.

A crafted look-down demo on O1's pool shows that the original and
corrected reflections are identical at a level view, while the corrected
one removes the placeholder markers when looking down. Receipts are in
`obj/checkpoints/refactor*/`, `obj/water-lookdown-refactor/` and
`obj/lameduke/lane-notes/projection-refactor.md`.

The archived executables have these SHA-256 hashes:

- `lameduke32-refactor-debug.exe` `ba7892bc0a45e18254aed0733db373ca9e3cd8cf60d8c3030a020e1c7cc1b4fa`
- `lameduke32-refactor-release.exe` `0f2ade53783a94342ce62e950d96674baf51190f10878f3017fc14124f8460db`
- `lameduke32-refactor-x64-debug.exe` `e52ec9523fc7c8fee5a77d6b42a9d121d13339eb2e14c0c1563543352e72d335`
- `lameduke32-refactor-x64-release.exe` `4366f6a91a8db8bc3a80bdb0237cc2704c2e2d5d821f609469cced70cce845c0`

## Modern software renderer (milestone 5c)

The renderer draws natively at any resolution and aspect. Widescreen uses
calibrated Hor+, the UI is anchored, and the water reflection is scaled
in logical units. See section 7 of [RENDER_EFFECTS.md](RENDER_EFFECTS.md).

| Gate | Debug | Release |
|---|---|---|
| x86 vs the preceding `visibility` build, existing pointer normalization, no cosmetic mask | 83/83 | 83/83 |
| Exact input and frame/clock schedules | 83/83 | 83/83 |
| LDV0001 + tags converted to LDC0001 == native LDC0001 | 83/83 | 83/83 |
| x86 vs x64 canonical traces and schedules | 83/83 | 83/83 |
| Shipped DOS: strict / cosmetic | 1 / 7 | 1 / 7 |
| Additional DOS: strict / cosmetic / documented UB | 52 / 18 / 5 | 52 / 18 / 5 |
| 29-map sweep (release) | — | 29/29 |

These additional checks ran on all four builds (x86 and x64, debug and
release):

* **5a proofs.** Event replay and raster purity pass on 83/83 recordings.
* **Classic framebuffers.** All 148 pairs are byte-identical to
  `visibility`.
* **Presentation invariance at classic resolution.** All six presentation variants pass on 83/83 recordings, covering 44,459 logical frames and 39,419 views per build.
* **Resolution invariance.** At 640x400, 1280x720, 1920x1080, 2560x1080
  and 1366x767, all 83 recordings give canonical traces and schedules
  identical to classic: 83/83 on every build. Debug builds at 2560x1080 needed a 600-second per-recording timeout for the longest demo.
* **Synthetic heightmap.** It runs at all six sizes with debug range
  checks. A 2560x1080 grid-step overflow found during visual review was
  fixed: the step setup now uses 64 bits.
* **Other ports.** EDuke32, Rednukem, NBlood and PCExhumed still compile
  and link with x86_64 MinGW-w64 after the shared presenter change.
* **Visual review.** The reference scenes were inspected at 320x200,
  1280x720 and 2560x1080. Central framing is the same at all sizes,
  widescreen adds scene at the sides, and the HUD is bottom-centered with
  edge anchors. The camera screens, water reflection, heightmap steps and
  weapon scale are all correct.

Receipts:

* the checkpoint summary, `obj/checkpoints/renderer/summary.json`;
* the proofs and framebuffers, `obj/checkpoints/renderer-{proofs,framebuffers}/`;
* the invariance runs, `obj/checkpoints/renderer-{invariance,resolutions}/`;
* the captures, `obj/lameduke/renderer-captures/`;
* the build receipts, `obj/lameduke/build-renderer-{debug,release,x64-debug,x64-release}.json`.

The archived executables have these SHA-256 hashes:

- `lameduke32-renderer-debug.exe` `e31f995b6335175578c0b6c19dba2c784277263085b4ce505664d1e9a99b800f`
- `lameduke32-renderer-release.exe` `063f3b611ded0cb85af98f10849a1c714bd688cbadb011b14021279c54eba4a6`
- `lameduke32-renderer-x64-debug.exe` `d95c67b7057c297372a4b3f4e441af486c46a9ebb5121929001af655685502a0`
- `lameduke32-renderer-x64-release.exe` `4fae87d2cbeb092768753c6911b338b2a34a8feee364d0f3fa91fdec0636fa3e`

## Presentation-independent gameplay (milestone 5b)

Render effects now take their visibility from a logical traversal-only
pass at the historical projection. Presentation draws captured snapshots
and can run any number of times at any window. ART residency for the
lava, mirror and 572 gates is a logical latch. Sound voices are logical
and advance on the simulation clock. See section 6 of
[RENDER_EFFECTS.md](RENDER_EFFECTS.md) and [AUDIO.md](AUDIO.md).

| Gate | Debug | Release |
|---|---|---|
| x86 vs the preceding `effects` build, existing pointer normalization, no cosmetic mask | 83/83 | 83/83 |
| Exact input and frame/clock schedules | 83/83 | 83/83 |
| LDV0001 + tags converted to LDC0001 == native LDC0001 | 83/83 | 83/83 |
| x86 vs x64 canonical traces and schedules | 83/83 | 83/83 |
| Shipped DOS: strict / cosmetic | 1 / 7 | 1 / 7 |
| Additional DOS: strict / cosmetic / documented UB | 52 / 18 / 5 | 52 / 18 / 5 |
| 29-map sweep (release) | — | 29/29 |

The following ran on all four builds (x86 and x64, debug and release):

* **Presentation invariance.** All 83 recordings ran normally and with
  six presentation-only variants: one or three extra presentations,
  presenting every 2nd or every 5th logical frame, and two different
  output windows. Canonical traces and schedules were identical in every
  case. Each build checked 44,459 logical frames and 39,419 classic 3D
  views. The 5a probe had found divergence in 40 of 72 such runs.
* **Visibility equivalence.** On every frame, the logical visibility
  record equals the classic draw's record at the reference window.
* **5a proofs.** Event replay and raster purity pass: 83/83 recordings, with 44,459 replayed frames and 88,918 suppressed draws per build.
* **Framebuffers.** Classic framebuffers are identical to `effects`:
  148/148 pairs.
* **Logical audio.** The sound-32 passenger fixture and `MYDEMO_0.DMO`
  give identical canonical state and voice traces with real WASAPI
  output, muted output, headless mode, device failure and a mid-sound
  restart. Voice-limit, stealing and priority cases pass, and saving and
  loading with sound 32 active continues identically.
* **Native save v2.** It stores the logical voices and rejects v1 saves,
  which cannot be reconstructed exactly.
* **Fixtures and harnesses.** All 13 render fixture groups match
  `effects`. Every harness passes on i686 and x86_64 in both profiles.

Receipts:

* the checkpoint summary, `obj/checkpoints/visibility/summary.json`;
* the proofs and framebuffers, `obj/checkpoints/visibility-{proofs,framebuffers}/`;
* the invariance, audio, fixture and harness runs, `obj/gate5b/receipt.json`;
* the build receipts, `obj/lameduke/build-visibility-{debug,release,x64-debug,x64-release}.json`.

The archived executables have these SHA-256 hashes:

- `lameduke32-visibility-debug.exe` `59a89f544876e50b58df4a3d51df074bfbf609467eabb64ba87ddedb426331fe`
- `lameduke32-visibility-release.exe` `a3c606289a13490634c022a5abae79514e58db1253ad0271a5e1fb1db519d7f8`
- `lameduke32-visibility-x64-debug.exe` `68ec53c4b3444a77cb0e744dbcbf110bb8e2dfeea3613868b3a43ed67bc7b05c`
- `lameduke32-visibility-x64-release.exe` `b1dcce77369790b26ba048fb617b4f3c03eace32a2f5e97e5fcf36ac0c02842b`

## Render-effects boundary (milestone 5a)

All authoritative writes made while drawing a view now go through
`render_effects.c` at their historical points. The classic raster draws
from per-view copies and reports visibility explicitly. See section 5 of
[RENDER_EFFECTS.md](RENDER_EFFECTS.md).

| Gate | Debug | Release |
|---|---|---|
| x86 vs the preceding `portable` build, existing pointer normalization, no cosmetic mask | 83/83 | 83/83 |
| Exact input and frame/clock schedules | 83/83 | 83/83 |
| LDV0001 + tags converted to LDC0001 == native LDC0001 | 83/83 | 83/83 |
| x86 vs x64 canonical traces and schedules | 83/83 | 83/83 |
| Shipped DOS: strict / cosmetic | 1 / 7 | 1 / 7 |
| Additional DOS: strict / cosmetic / documented UB | 52 / 18 / 5 | 52 / 18 / 5 |
| 29-map sweep (release) | — | 29/29 |

Two proofs ran on each of the four builds (x86 and x64, debug and
release), over all 83 recordings:

* **Event replay.** For every view frame, the proof restores the
  pre-frame state and replays the recorded events without drawing. The
  resulting state must be byte-identical to the real post-frame state:
  canonical extents, tags, gotpic, the libc RNG and the supplemental
  effect fields. This held for 44,459 frames per build, covering
  1,588,889 events, 142,189 RNG calls and 379 logical sound requests.
* **Raster purity.** Drawing twice with effect application suppressed
  leaves authoritative state unchanged. This held for 88,918 draws per
  build.

All 148 classic framebuffer pairs (initial map frames and demo end frames)
match the `portable` build. All 13 render fixture groups produce the same
canonical state and framebuffer hashes before and after 5a.

The DOS corpus runs headless with audio disabled. Render-time sound
requests therefore show up as logical requests only; a fixture covers
logical allocation and completion.

Receipts:

* the checkpoint summary, `obj/checkpoints/effects/summary.json`;
* the proofs, `obj/checkpoints/effects-proofs/`;
* the framebuffer comparison, `obj/checkpoints/effects-framebuffers/`;
* the fixtures, `obj/render-fixtures/`;
* the build receipts, `obj/lameduke/build-effects-{debug,release,x64-debug,x64-release}.json`.

The archived executables have these SHA-256 hashes:

- `lameduke32-effects-debug.exe` `2a466c248efd49d2f3ba76b651c0ea5111d0557d9cf6c8f3bfaed4b8362b0cad`
- `lameduke32-effects-release.exe` `2ff8f6bedce0c3b18a0582bb2b931e13cfa4326555e43e77d5fbdbae41c9b565`
- `lameduke32-effects-x64-debug.exe` `947bdb2927d6785b9fd54ecb7851a848ad11031e8aa50f6bcec35834512c9393`
- `lameduke32-effects-x64-release.exe` `742204f4bbbb6035f26c0f74006abe1967ab099c9157963822b5a4a5f0584610`

## Canonical state trace and Windows x64

The full game builds and runs as Windows x64 (PE32+, LLP64) as well as x86.
Host addresses held in integers use `intptr_t`/`uintptr_t`, following the
EDuke32 Build convention: tile and palette offsets, `frameplace`, the
column buffers and the C replacements for the original assembly routines.
Implicit pointer/integer conversions are compile errors on both targets.
Gameplay arithmetic keeps its 32-bit values.

`LDC0001` is an address-free canonical trace. It uses the LDV0001 sparse
page and input record format, but its extent table holds only names and
sizes. Pointer-bearing state is encoded semantically:

* animation targets as world kind/index/field triples for all 512 slots;
* player rows with their song and chat IDs, and the user-quote source ID;
* script words and actor cells as their historical values plus explicit
  tag extents.

`obj/lameduke/lane-notes/canonical-extent-audit.md` documents every
extent's type, encoding and width evidence. A raw LDV0001 trace cannot
distinguish a scalar from a reference with the same bits. The game
therefore also writes an `LDT0001` tag companion for the conversion proof.

| Gate | Debug | Release |
|---|---|---|
| x86 vs preceding native build (`con-cells`), existing pointer normalization, no cosmetic mask | 83/83 | 83/83 |
| Exact input and frame/clock schedules | 83/83 | 83/83 |
| LDV0001 + tags converted to canonical == native LDC0001, byte for byte | 83/83 | 83/83 |
| x86 vs x64 canonical traces and schedules identical | 83/83 | 83/83 |
| Shipped DOS: strict / cosmetic | 1 / 7 | 1 / 7 |
| Additional DOS: strict / cosmetic / documented UB | 52 / 18 / 5 | 52 / 18 / 5 |
| 29-map sweep (x86 release) | — | 29/29 |

The x64 lane also ran all eight shipped demos with exact DOS schedules on
both x64 profiles, ran the 29-map sweep, and compared 74 framebuffer pairs
against the `con-cells` x86 renderer; all matched.

One layout-dependent read diverged on x64 and is now explicit. `cansee`
read `sector[-1]` for a player with sector −1 (`certnavL2`, cursor 739). It
now uses the original sprite-tail alias already used by the geometry
queries; see O5 in [RECON_FEEDBACK.md](RECON_FEEDBACK.md).

All LameDuke harnesses pass on i686 and x86_64 in both profiles
(`obj/lameduke/harness-portable/receipt.json`).

The orchestrator is `tools/lameduke/run_checkpoint.py --canonical-proof
--x64-debug-exe ... --x64-release-exe ...`. Its summary and raw captures
are in `obj/checkpoints/portable/summary.json`. The x64 lane's evidence is
in `obj/lameduke/lane-notes/windows-x64.txt`. Build receipts are
`obj/lameduke/build-portable-{debug,release,x64-debug,x64-release}.json`.
The archived executables have these SHA-256 hashes:

- `lameduke32-portable-debug.exe` `25543715157a4a0bb66df582cba3ee401b3b66bfc22f4cf191ddf404b286980a`
- `lameduke32-portable-release.exe` `59aa1cdc065e1c1c26b03eb64ce77f6e0716020010a0ada3f3291546aade51f8`
- `lameduke32-portable-x64-debug.exe` `e091e87ecc1b718fc092f879b83ba75496a6790163057465066971e37f7f4094`
- `lameduke32-portable-x64-release.exe` `0d5b795bfe31f7aabe919f2599acf01c5f3d19a4a22bffe769fc8d24c8557930`

Linux LP64 still needs `long` replaced by fixed-width types in the legacy
engine arithmetic and APIs. Windows keeps the `sizeof(long) == 4` assertion
for now.

## CON bytecode words, actor cells and native save v1

`script[]` and `hittype[]` are now `int32_t`. They hold the original
executable's 32-bit values, with references at the fixed DOS script base
`0x0026B6C8`, and identity comes from the provenance tags. Native save v1
replaces the raw save dump. All 84 DOS captures confirm the base. The
checkpoint runner records that evidence for each capture.

Native traces now contain the same action/move values as the DOS traces,
for example `0x0026E664`. The `script` extent is declared at the historical
base, so the existing comparator's pointer normalization still applies
unchanged.

Debug and release each match the preceding native build
(`con-emission`) in **83/83 recordings**, including auxiliary state and
exact input, frame and clock schedules. The comparison uses the existing
pointer normalization with no cosmetic mask. Shipped DOS comparisons keep
1 strict match and 7 cosmetic-only results. The additional DOS comparisons
keep 52 strict, 18 cosmetic-only and the same 5 documented original
undefined-behavior recordings, at the same first cursors. The 29-map sweep
passes.

The first checkpoint run failed. Shipped demo 3 crashed at cursor 646 in
both profiles because the ownerless hand bomb read `hittype[-1][0]`. Moving
the array's definition had changed which memory precedes it. Preceding
native builds matched only because zero padding happened to sit there. The
port now reads the original layout's alias (`ps[16]` bytes `0x9c`–`0x9f`)
explicitly; see O6 in [RECON_FEEDBACK.md](RECON_FEEDBACK.md). The failed
run's raw results are kept in `obj/checkpoints/con-cells-failed1/`.

Integration harnesses pass in debug and release (O0/O2):

* compiler oracle against the preceding compiler, including historical-base
  fixtures for address-like scalars, mixed expressions, null and end
  references, malformed operands and retained words;
* actor state, plus Windows x64 semantics;
* native save: 40 continued ticks identical across processes, and 12
  rejection controls;
* text references, animation state, v5 I/O over all 29 worlds and the actor
  write audit;
* primitives, compat, player rays, live, input, attract (synthetic and real
  assets) and platform.

Comparator controls catch a changed action cell, a changed script
reference word and a shifted schedule.

The checkpoint orchestrator is `tools/lameduke/run_checkpoint.py`. Its
summary and raw captures are in `obj/checkpoints/con-cells/summary.json`.
The integration receipts are in `obj/lameduke/integration-rjtmy07y/receipt.json`.
Build receipts are in `obj/lameduke/build-con-cells-{debug,release}.json`.
The archived executables have these SHA-256 hashes:

- `lameduke32-con-cells-debug.exe`
  `88f28ed5c17afe6d08cc1df4316109ae153151cf2bc1c841e2d233a1711ca1fd`
- `lameduke32-con-cells-release.exe`
  `211e0a18f621e3b217333265e06747e1a1eb74bca13d40d021bea6fa01734f59`

## CON compiler cursor and label migration

The compiler writes and patches bytecode by checked script ID. Label scratch
holds 32-bit payloads and uses IDs for reference-valued aliases. It still
emits the incumbent bytecode representation. The compiler cursor's LDV0001
extent contains the same historical pointer word.

The compiler oracle compares every emitted word, actor root and final cursor
for the original and custom scripts in debug and release. The fixture also
checks nested states, a label alias and a scalar that equals a reference ID.
The capacity controls, actor constructor and interpreter tests, all 29 maps,
and the original attract/menu flow pass.

The separate operand audit build instrumented the bytecode reads and 274
actor-cell value reads. All 83 recordings matched the preceding native
schedule. Reference-valued reads were observed in the action and move
presence checks, dereferences and comparisons. The instrumented corpus
did not observe references consumed as numeric operands. Its raw logs,
commands and source copies are in `obj/lameduke/con-role-audit/receipt.json`
and the adjacent files.

Debug and release each match the preceding native build in **83/83
recordings**, including auxiliary state and exact schedules. The comparison
uses existing pointer normalization with no cosmetic mask. Shipped DOS
comparisons retain 1 strict match and 7 cosmetic-only results. Additional
DOS results retain 52 strict matches, 18 cosmetic-only results and the
same 5 documented original undefined-behavior deviations.

Raw results are under
`obj/lameduke/validation/{shipped,additional,baseline-cross}-con-emission-{debug,release}/`.
`obj/lameduke/con-emission-controls.json` verifies build hashes, trace extent
order and widths, and the absence of projection errors. The release symbol
table confirms the old `scriptptr` and `labelcode` globals are absent.

Test receipts under `obj/lameduke/` are
`con-metadata/check-2dhp77o8/receipt.json` and
`actor-state/check-i07zhdmn/receipt.json`. The map sweep is
`validation/maps-con-emission-release/map-sweep.json`.
Build receipts are `build-con-emission-{debug,release}.json` with 66 linked
objects per profile. Archived executable hashes are:

- `lameduke32-con-emission-debug.exe`
  `dd5b4f9268fcd083747e6325d5d330cdd7edd62524d05612bf485f14449481f3`
- `lameduke32-con-emission-release.exe`
  `fe1b18ef2b11ce17a0b11af09d7bd651933b973972e959e7350ffad5fc864940`

## CON actor roots and interpreter cursor migration

Actor roots, the compiler's active actor and the interpreter cursor now
store nullable script indices. Raw LDV0001 projects their legacy addresses
for the existing comparator. Conditional branches and state calls resolve
jump operands from compiler provenance. Numeric operands and the historical
action/move cell values keep their current representation.

At both optimization levels, the real compiler matches the preceding
compiler across the original and custom CON fixtures, including every
actor root. A compiled test actor exercises nested state calls, both arms of
a conditional, and the retained stop cursor. The real actor harness rejects
incomplete headers, one-past instruction reads and a scalar jump operand
whose bits match a script address. Portable span and provenance checks pass
on Windows x86/x64 and Linux LP64. All 29 maps, the original attract/menu
flow, and the PLAYER ray checks pass.

The raw DOS comparisons preserve the same exact schedules and classifications.
The shipped demos have 1 strict match and 7 cosmetic-only results. The 75
additional recordings have 52 strict matches, 18 cosmetic-only results,
and the same 5 documented original undefined-behavior deviations. The raw
reports retain all five `unexplained` entries.

Both builds match the previous native checkpoint in **83/83 recordings**,
including auxiliary state and exact schedules. The native comparison uses
the existing pointer normalization with no cosmetic mask. The controls
receipt `obj/lameduke/con-cursors-controls.json` verifies extent names, order
and widths, build hashes, and the absence of reference projection errors.
The release symbol table also confirms that the three old pointer globals
are gone.

Raw results are under
`obj/lameduke/validation/{shipped,additional,baseline-cross}-con-cursors-{debug,release}/`.
Build receipts in `obj/lameduke/build-con-cursors-{debug,release}.json` record
the 66 linked objects per profile. The archived executables have these
SHA-256 hashes:

- `lameduke32-con-cursors-debug.exe`
  `341aa09c788b666c861fdfc82ad495f011aeb7bd55077a75c4d0cba081f81cf9`
- `lameduke32-con-cursors-release.exe`
  `c5eccd9294f19d17c5b56274afc04581689edd98c13aed1b1a80576882695dba`

Test receipts are under `obj/lameduke/`:

- `con-metadata/check-9fkrgxzi/receipt.json` for the real compiler and the
  interpreter fixture.
- `actor-state/check-86ye95k9/receipt.json` for constructors, parser handlers
  and invalid reference boundaries.
- `con-metadata/check-8d_i0szw/receipt.json` (Windows x64) and
  `con-metadata/check-mllwlife/receipt.json` (Linux LP64).
- `validation/maps-con-cursors-release/map-sweep.json` for the map sweep.

## Music and chat reference migration

Song IDs preserve identity by music table row, including rows with identical
filenames. Chat retains a source ID for the shared typing buffer. LDV0001
projects these two fields to their historical pointer words while preserving
the extent order, sizes and existing comparison policy.

The debug and release integration checks exercise the actual music-effect
transitions, volume callback, mutable chat buffer, and partial legacy save
reads. Malformed song requests skip playback, and old save pointer words are
cleared when loaded. Portable song row tests pass at O0 and O2 on Windows
x86/x64 and Linux LP64. The map sweep passed all 29 maps. Attract/menu and
the real AudioLib VOC and MIDI lifecycle harnesses also passed.

The test commands and results are under `obj/lameduke/text-refs/` in
`check-l80_lmn4/runs.json` (Windows x86 and integration),
`check-71koqmaf/runs.json` (Windows x64) and `check-bambrw7w/runs.json`
(Linux LP64). Device and attract logs are `text-refs-audio.log` and
`text-refs-attract.log`. The original/custom CON checks passed and recorded
`con-metadata/check-8wwbv2vg/receipt.json`. Map evidence is
`validation/maps-text-refs-release/map-sweep.json`.

The DOS results retain 1 strict-equal and 7 cosmetic-only shipped demos.
The additional 75 recordings retain 52 strict-equal results, 18 cosmetic-only
results and the same 5 documented original-UB deviations. All input, frame
and clock schedules match. The raw additional reports retain the five
`unexplained` classifications.

Both profiles match the preceding native build in **83/83 recordings**.
The comparison includes numeric and auxiliary state with the existing
pointer normalization and no cosmetic mask. `text-refs-controls.json`
verifies the extent order and widths, source/build hashes, and absence of
reference projection errors.

Archived products under `obj/lameduke/` use these SHA-256 hashes:

- `lameduke32-text-refs-debug.exe`
  `e8f10188a6de500b2d911aa71d6ddc0a2025a6d69684b525c07590c727dc335f`
- `lameduke32-text-refs-release.exe`
  `596184b27487302cfa65210054712afb6806ff62b1c0751d2b0b044947f0929f`

The corresponding `build-text-refs-{debug,release}.json` receipts record
the 65 linked objects and their common Make commands. Raw DOS and native
comparison results are under
`validation/{shipped,additional,baseline-cross}-text-refs-{debug,release}/`.

## Animation target storage migration

Production animation targets now store explicit world kind/index/field IDs,
replacing the pointer array and pointer-taking API. Goals, velocities, count
and sector IDs have explicit widths. The raw LDV0001 observer projects the same
512 legacy pointer words, including inactive slots; schema, comparison policy
and cosmetic masks are unchanged. Invalid identities and unrepresentable
legacy addresses fail export rather than being guessed or omitted.

The actual-game O0/O2 harness compares production functions against the actual
preceding pointer-function bodies from `bceb0823731556414e6679fe318825c78a28963e`,
compiled separately as a test oracle. Each profile passes 4,986,881 assertions
over registration, lookup, retargeting, stepping, complete list contents,
world/player bytes and ordered lift callbacks. Cases include zero/multiple
tics, both directions, rider overshoot, callback-before-write order, capacity
guard-before-retarget, reverse compaction, inactive-slot retention, allocated
inactive world records, the historical wall-tail alias and 2,000 deterministic
generated operations. Invalid public boundaries are also checked. Production
`sector.o` has no `animateptr` symbol; no pointer backend survives.

Portable field tests pass at O0/O2 on Windows x86, Windows x64 and Linux LP64.
They cover every supported field, packed/unaligned storage, reference rebinding,
nulls, malformed object/field/index combinations and exact legacy wall-tail
bytes. These tests establish the field-reference boundary, not full x64 game
support or portable save/load. The original actor/CON regressions, all 29 v5
map load/render checks and real attract/menu/live-return integration pass.

| Corpus check | Each profile |
|---|---|
| Against preceding actor-state native baseline | **83/83 equal**, complete numeric/auxiliary state and exact schedules; no cosmetic mask |
| DOS shipped corpus | 8/8 complete with exact schedules; 1 strict equal, 7 cosmetic-only |
| DOS additional corpus | 75 exact schedules; 52 strict equal, 18 cosmetic-only and the same 5 documented original-UB deviations |
| Actor-reference and animation-projection diagnostics | Zero mismatches, unresolved actor origins or failed animation projections |

Raw captures and reports remain in
`validation/{shipped,additional,baseline-cross}-world-refs-{debug,release}/`.
The additional aggregates still report `failed`, retaining all five raw
`unexplained` classifications with their existing documented UB decisions.
No comparison omission, broader mask or new intentional gameplay deviation was
introduced. `world-refs-controls.json` checks current source/header/build/object
hashes, archived product hashes, object uniqueness, corpus results and the
portable test receipts. Map evidence is
`validation/maps-world-refs-release/map-sweep.json`.

Archived products and matching common-build receipts under `obj/lameduke/`:

- `lameduke32-world-refs-debug.exe`, SHA-256
  `f2e8be3d33d5589bb288f85c4c0ac74174f1884971367d1739c2831b6d988d1d`.
- `lameduke32-world-refs-release.exe`, SHA-256
  `699441a0869b821f7091a50a99ae348e43e2e710dcf1e43112adc8937d2a7306`.
- `build-world-refs-{debug,release}.json` records source/header/build hashes,
  actual common compile/link commands and all 64 linked objects.

Final world-reference test receipts are in `world-refs/check-xbzn62bp/receipt.json`
(Windows x86 and actual-game oracle), `check-1_z34aia/receipt.json` (Windows x64)
and `check-8jskrsgq/receipt.json` (Linux LP64). The actor and CON rerun receipts
are `actor-state/check-4cei9dls/receipt.json` and
`con-metadata/check-wexuii9n/receipt.json`. Raw corpus and map results are retained
under `validation/*-world-refs-*`; the full-game pointer-width and canonical
export gates remain in [PORTABLE_STATE.md](PORTABLE_STATE.md).

## Actor-cell reference identity

Actor stores, copies and updates now maintain provenance alongside the original
five-cell rows. The audited boundary covers 281 ordinary mutations, eight
CON-word copies, two cell copies and one raw restore across the five game units.
Original values, prefix/postfix results and free-row retention are unchanged.
An untyped legacy read marks exactly the cells its returned byte count touches
as unclassified; it does not infer references or implement a save importer.

Every raw LDV snapshot validates declared actor references. Inconsistent tags
fail with a cell diagnostic; unknown/address-dependent origins are reported
while raw bytes remain available. Both full-corpus runs have **zero reference
metadata mismatches and zero unresolved actor-origin diagnostics**. This is
reference consistency coverage, not a claim that the full canonical snapshot
format or portable save/load exists. The legacy LDV schema and comparator
normalization/cosmetic policies are unchanged.

| Check | Result |
|---|---|
| Debug against preceding CON-metadata baseline | **83/83 equal**, complete numeric/auxiliary state and exact schedules; no cosmetic mask |
| Optimized against preceding CON-metadata baseline | **83/83 equal**, same comparison policy |
| DOS shipped corpus, each build | 8/8 complete with exact schedules; 1 strict equal, 7 cosmetic-only |
| DOS additional corpus, each build | 75 exact schedules; 52 strict equal, 18 cosmetic-only and the same 5 documented original-UB deviations |
| Original v5 maps and attract/menu | 29/29 load/render; real original demo transitions, new-game menus and live return pass |
| Actual actor binding, O0/O2 | Real map initialization, EGS/spawn, CON action/move handlers, PC increments, scalar/address collisions, copies, free-slot reuse, partial legacy-read boundaries and negative controls pass |
| Portable metadata rules | O0/O2 pass on Windows x86/x64 and Linux LP64, including wide references and unknown/address-expression rejection |
| Mutation guard | Reviewed `hittype`, `t` and `data` writes have no unwrapped mutations; nested-index/prefix/compound and comment/string controls pass |
| CON compiler regressions | Original/custom compiled values and actor roots still match the preceding compiler; original semantic images match between profiles |
| Live production pacing | Optimized headless 60-frame run completes with clock 240/240, exit 0; total wall time 2.140 seconds includes startup |

The actual-game harness exercises the real constructor/interpreter/list
implementations and deliberately creates an inconsistent reference to prove
validation fails. Unknown data persists through copies/updates and is replaced
only by known writes. Observer and native pointer-source bounds are checked.
The mutation guard is a lexical check over reviewed aliases, not general C
alias or taint analysis. Numeric operand-role validation remains separate.

Archived products and matching common-build receipts in `obj/lameduke/`:

- `lameduke32-actor-state-debug.exe`, SHA-256
  `9116df780d6e3f75dae4f9aac128daf7aee4cc49fe39aec94093dfce636c386e`.
- `lameduke32-actor-state-release.exe`, SHA-256
  `5b89743f3559e7ca25e41f60c4df0f3a223512f295787b5a62a454a4f1358aed`.
- `build-actor-state-{debug,release}.json` records current source/header/build
  hashes, actual compile/link commands and all 63 linked objects.
- `actor-state-controls.json` verifies those inputs, product hashes, object
  uniqueness, corpus classifications and absence of actor-origin diagnostics.

Raw corpus evidence remains in
`validation/{shipped,additional,baseline-cross}-actor-state-{debug,release}/`.
The raw additional aggregates still report `failed`, retaining the five raw
`unexplained` classifications and their documented UB explanations; no exclusion
was added. Map results are in `validation/maps-actor-state-release/map-sweep.json`.

Actor test receipts are in `actor-state/check-vhnttobb/receipt.json` (Windows
x86/actual game), `check-7z9hvhf1/receipt.json` (Windows x64 rules) and
`check-su3_ceh1/receipt.json` (Linux LP64 rules). The CON regression receipt is
`con-metadata/check-w75vn_kd/receipt.json`. Its old compiler oracle now has
fail-fast bindings for native metadata symbols it does not implement; those
must never execute in a compile-only comparison and are never production code.
The migration inventory with before/after source hashes is
`actor-write-migration.json`; live output is `actor-state-live.json`.

The full game is still x86. The long-cell binding and raw restore hook retire
at the typed-storage/native-save gates in [PORTABLE_STATE.md](PORTABLE_STATE.md).
No new persistent format, user-facing feature or alternative gameplay path is
introduced by this step.

## CON compiler reference identity

The real compiler now records word/label provenance at emission, copy and
fixup sites. Original word values and the interpreter remain unchanged. The
semantic observation distinguishes numeric scalars, script-word references
and address-derived expressions; it never infers identity from numeric ranges.
Original assets have 786 references and 5,358 scalars over all 6,144 allocated
words, with identical complete semantic observations across optimization modes.
This is not the complete canonical state exporter or a portable save format.

The Windows x86 harness links the actual game/compiler/cache objects from the
common Make graph and a second test executable using unchanged `gamedef.c`
from `44ac883a8`. It requires different actual script addresses and checks all
compiled words and actor roots using the new explicit identities. Scalar bits
must remain exact, even when a scalar equals a genuine script address in the
same process. Reference targets must agree as word indices. Known branch,
action/move header and state/alias slots also have explicit expected identities.
The original compiled image is checked semantically between debug/release.

Fixtures cover aliases, nested includes, branch/else fixups, overwritten
references, discarded words, retained tails after recompilation, symbolic OR
identities and address-dependent OR. Address expressions retain their original
numeric result; semantic observation rejects them explicitly as unportable.
Both word-capacity and label-capacity overflow reject with exit 3. The existing
nested-include warning is acknowledged using a wrapped space key in the test;
compiler parsing, cache and emitted values are real. R7 in
[RECON_FEEDBACK.md](RECON_FEEDBACK.md) records its pending DOS provenance.

The independent pure metadata tests run at O0/O2 on Windows x86, Windows x64
and Linux LP64. They exercise references above 4 GiB without truncation,
numeric/address collisions, one-past end references, arithmetic overflow,
invalid kinds/targets and explicit address-expression rejection. This does not
make the full historical compiler or game x64-safe.

Receipts under `obj/lameduke/con-metadata/` retain source/asset/artifact hashes,
commands, outputs, compiler versions, test executables, baseline compiler source
and per-word observations. The final real-compiler run is
`check-xo6f5pyi/receipt.json`; portable x64 and LP64 receipts are identified in
`check-k_ljk4it/receipt.json` and `check-xqh0ecx5/receipt.json`, respectively.
Earlier attempts are retained separately. The old compiler exists only in the
test directory, not as a production alternative or fallback.

Archived products and common-graph build receipts under `obj/lameduke/`:

- `lameduke32-con-metadata-debug.exe`, SHA-256
  `1505c8f5547e31b5c73e52fa9ddafb3fc9d2ea543d2415b161b90b005e61a14f`.
- `lameduke32-con-metadata-release.exe`, SHA-256
  `432b96c86a04874152fc435fd28fff51a1793823c164ea0806aa0979c701a893`.
- `build-con-metadata-{debug,release}.json`, 61 linked objects, records the
  raw-corpus products before the manifest-only correction below.

Final review corrected role-component compile-command reporting: the manifest
now uses the same parent component as Make's object rules. Previously the
`lameduke_game` entry reported generic C defaults while actual compilation used
the correct historical flags. Both CON and v5 harnesses now consume the real
Make command directly, removing their repeated historical include/flag setup.
The corrected-prefix CON compiler and complete v5 round-trip harnesses pass.
Their logs are `con-metadata-corrected-receipt-tests.log` and
`con-metadata-v5-tests.log`; the v5 receipt is `v5-io/check-6fzdpu56/receipt.json`.

`con-receipt-fix.json` proves all 61 objects in each profile are byte-identical
before/after that reporting correction and the link commands are unchanged.
Every executable byte is identical except the PE timestamp/checksum fields
(offsets 136/137 and 216/217); no binary was modified. The full corpus above was
run against the preserved pre-correction archives, rather than silently assigning
their hashes to a later rebuild. Final current-source/build receipts are
`build-con-metadata-final-{debug,release}.json`, with products:

- `lameduke32-con-metadata-final-debug.exe`, SHA-256
  `2cf675fc43dafa57fde3847f5335ad3af8decda2355ea4b8c123e067edd6bc81`.
- `lameduke32-con-metadata-final-release.exe`, SHA-256
  `37edbe6d689f38f9bfe764bd728eea1c67d046653581d3f0f930f92862e0c344`.

The original map/render sweep passes 29/29, and the original attract/menu/live
return harness passes. Raw DOS results retain shipped 1 strict equal and
7 cosmetic-only, plus additional 52 strict equal, 18 cosmetic-only and the
same five documented UB deviations, with exact schedules throughout. The raw
additional aggregate still reports `failed` and those five retain the raw
`unexplained` classifier. Full evidence lives in
`validation/{shipped,additional,baseline-cross}-con-metadata-{debug,release}/`.
Both profiles compare **83/83 equal** against their preceding v5-world products,
including all numeric/auxiliary state and exact frame schedules, with only the
existing typed-pointer normalization and no cosmetic mask in that comparison.
The LDV extent schema and comparison/masking policies are unchanged. Actor-cell
identity, other reference families and the full canonical snapshot gate remain
pending as specified in [PORTABLE_STATE.md](PORTABLE_STATE.md).

## Fixed-width v5 world and production wire I/O

The historical game and engine now use one fixed-width world definition.
Production board loading/saving uses explicit little-endian codecs instead of
native structure reads/writes. The old duplicate definitions and reader/writer
are removed. This is a portable-state prerequisite; pointer-bearing game
records, canonical trace export and the full x64 game remain pending.
The reference audit and remaining gates are in [PORTABLE_STATE.md](PORTABLE_STATE.md).

The real codec passes 90,045 record round trips per configuration: all record
bytes from the 29 maps, plus 1,024 synthetic records covering byte patterns,
signed limits, flag bytes and distinct wall-neighbor pairs. It runs at O0/O2
with signed/unsigned plain char on Windows ILP32, Windows LLP64 and Linux LP64.
This is a linked/running Linux check without SDL dependencies, not an ELF object
compile alone. No big-endian runtime was available; byte order is explicit in
the production code.

The production harness links common Make objects and the actual historical
sprite-list/sector functions. Both builds load, save and reload all 29 complete
worlds, retaining every active sector/wall/extra byte and every sprite record.
The comparison accounts for the original saver ordering sprites by status;
this is not a promise of identical whole-map byte order. Original assets remain
unchanged; all output goes to isolated writable test directories.
Truncated headers/records, oversized counts, invalid negative list heads and
3,000 failed version probes pass rejection/descriptor-ownership checks. The
explicit sector-minus-one compatibility view remains supported. Failure can
still leave partial world changes, as documented in the state contract.

Final product archives under `obj/lameduke/`:

- `lameduke32-v5-world-debug.exe`, SHA-256
  `7a438277455ebcbfbd8c1764f5a4fe52b588e9b8e83caa0557a40c12403f6c94`.
- `lameduke32-v5-world-release.exe`, SHA-256
  `acc48f9f2b44baacc149752e5246e7a071f9bc8128440ac74d0ecc75956540a5`.
- Matching source/header/object/command receipts:
  `build-v5-world-{debug,release}.json` (60 common-graph objects; current source,
  header and build-tool hashes verified).

Codec/production receipts are in `v5-io/check-4u6i6mnm/receipt.json` (Windows
x86 and both production profiles), `check-2k5n7y41/receipt.json` (Windows x64
codec) and `check-yyta0c3i/receipt.json` (Linux LP64 codec). Each records its
actual source hashes, commands, compiler, output and original map hashes;
earlier harness revisions remain separate. Full map/render and original
attract/menu/live-return checks pass, as do the original adjacent-record
compatibility contracts. Logs use the `v5-world-` prefix; map receipts are in
`validation/maps-v5-world-release/map-sweep.json`.

Raw DOS comparisons and strict comparisons against the preceding SDL2 products
are retained in `validation/{shipped,additional,baseline-cross}-v5-world-{debug,release}/`.
Neither the pointer-normalization policy nor the cosmetic policy changes in
this cutover. These traces remain the original LDV format, rather than a
premature save/canonical format based on address-range guesses.
Both profiles retain the DOS classifications: shipped 1 strict equal and
7 cosmetic-only with exact schedules; additional 52 strict equal, 18 cosmetic-only
and the same 5 documented original-UB deviations, with all 75 schedules exact.
The raw additional aggregate still reports `failed`; those five reports remain
`unexplained` in the raw classifier and are explained in the UB documentation.
Both debug and optimized products compare **83/83 equal** against their
preceding SDL2 products, including all numeric/auxiliary state and exact frame
schedules. Only the existing typed-pointer normalization applies; no cosmetic
mask is used in these native baseline comparisons.

## Shared SDL2 host cutover

LameDuke and the modern SDL frontend now consume the same window/mode/event/
capture/key-map/software-presentation services. The private LameDuke Win32
window/input/DIB implementation is deleted, with no production fallback.
The remaining Windows file resolver is isolated as `paths_win32.c`, pending
the shared-VFS/content gate. AudioLib now selects its existing SDL PCM driver
through the common SDL2 profile; Windows MIDI and historical voice rules remain.

The cutover also fixes shared software-scaler defects: sampling now begins at
source pixel zero, downscaling cannot underflow the row-repeat count, packed
24-bit pixels use three bytes, and destination pitch/masks are explicit. These
are presentation fixes, without changes to the historical world renderer.

| Check | Result |
|---|---|
| DOS shipped corpus, debug/optimized | 8/8 complete, exact schedules; 1 strict equal, 7 cosmetic-only |
| DOS additional corpus, debug/optimized | 75 unique exact schedules; 52 strict equal, 18 cosmetic-only, same 5 documented original-UB deviations |
| Native gameplay-foundation baseline | **83/83 equal in each profile**, complete numeric/auxiliary state and exact schedules; typed-pointer normalization only, no cosmetic mask |
| Real-assets startup and maps | Original demo/menu/live-return transitions pass; 29/29 playable v5 maps load/render |
| SDL host/input/software contracts | Pass scan-code translation, event ownership, focus/minimize/close resets, capture failure/recovery, cancelled-close recapture, relative deltas and historical palettes |
| Shared software formats | Pass 1:1/up/downscaling, 15/16/24/32-bit output, RGB masks, odd pitch and guarded output bounds |
| Native Windows window | Hidden native SDL window presents and resizes correctly without capturing desktop input; passes x86 and x64 |
| Existing Windows input frontend | Shared Win32 mouse lifecycle/real registration and modern Raw Input adapter pass |
| Real SDL PCM + Windows MIDI | Production AudioLib device selection, authored loops, completion callbacks, four-voice priority/pan, MIDI controls and device/runtime restarts pass |
| Existing ports | NBlood, Rednukem and PCExhumed Windows x64 SDL/OpenGL builds link with `LTO=0` |
| Linux LP64 | Shared SDL host/key map/software surface and LameDuke adapter compile with bundled SDL declarations; linked SDL run remains blocked by missing development package |

The input harness uses real SDL events, windows and surfaces. Only relative
capture's hardware call is wrapped because dummy SDL cannot implement it and
the native hidden-window check must not seize the desktop. The native hidden
check exercises the Windows video driver, rather than treating dummy output as
native-window coverage. The x64 check exposed DOS `inp`/`outp` declarations in
the native host header; they now remain in the historical compatibility header.
This does not make the historical world x64-safe.

Final archived products and Make-derived receipts under `obj/lameduke/`:

- `lameduke32-sdl2-cutover-debug.exe`, SHA-256
  `459494f872ad4228a4f05e94a4068c2e5645f7e315e0c79bd3b14a3ffe8e7cfb`.
- `lameduke32-sdl2-cutover-release.exe`, SHA-256
  `c8b064e3937224c1d632d97d167507232f6e166fa5ac566731e5728e5abcc5d4`.
- `build-sdl2-cutover-{debug,release}.json` records source/header/object/product
  hashes and common build commands. The graph links shared `software`/`sdlhost`
  components and excludes the removed Win32 backend and modern world.
- `sdl2-cutover-controls.json` verifies current source/header/build hashes,
  all 58 linked/declared objects, unchanged case-fold data and project XML.

Full raw corpus evidence lives in
`validation/{shipped,additional,baseline-cross}-sdl2-cutover-{debug,release}/`.
The additional DOS aggregate deliberately retains `failed` and the five raw
`unexplained` classifications; the explanation remains in
[UNDEFINED_BEHAVIOR.md](UNDEFINED_BEHAVIOR.md), without widening any masks.
Earlier review candidates remain under `*-shared-sdl2*`; their hashes are not
the final products above. Service logs include `sdl2-input-cutover.log`,
`sdl2-input-final-release.log`, `sdl2-audio-cutover.log`,
`sdl2-platform-final.log`, `sdl2-attract-cutover.log`, `sdl2-modern-review.log`
and `sdl2-x64-tests.json`.
Final map receipts are in `validation/maps-sdl2-cutover-release/map-sweep.json`.

`sdl2-linux-lp64.json` records compiler, commands, source/object hashes and ELF64
identification for the four Linux objects. These are compile-only evidence,
using repository headers without a Linux SDL development installation.
No package was installed.
Windows/Apple source inventories include the extraction; XML parsing is not
a claim that MSVC or Apple products were built here.

The corpus still does not cover every renderer path or sound-enabled DOS
simulation. The original reflective-water invalid read remains documented as
R6 in [RECON_FEEDBACK.md](RECON_FEEDBACK.md), with original disassembly and
guard-page reproduction retained. No buffer padding or renderer workaround is
part of this host cutover.

## Shared host-counter cutover

The existing SDL2/QPC/RDTSC counter implementations are extracted into the
world-independent `timer_counter.cpp` service. LameDuke's private QPC sampling
is removed. Historical pulse delivery and libc RNG now belong to game units,
while the modern engine retains its distinct clock/fraction/callback adapter.
Both consumers use the shared counter lifecycle. The Win32 window/events/video
backend is still pending SDL2 integration; no replacement window backend or
automatic private fallback is introduced by this cutover.

| Check | Result |
|---|---|
| New debug vs pre-cutover gameplay-foundation debug | **83/83 equal**, complete numeric/auxiliary state and exact schedules; existing typed-pointer normalization only |
| New optimized vs pre-cutover gameplay-foundation optimized | **83/83 equal**, same comparison policy and no cosmetic mask |
| DOS shipped corpus, each build | 8/8 complete with exact schedules; 1 strict equal, 7 cosmetic-only |
| DOS additional corpus, each build | 75 unique complete schedules; 52 strict equal, 18 cosmetic-only, the same 5 documented original-UB deviations |
| Playable v5 maps, optimized | 29/29 load/render |
| Shared counter + real modern clock, WIN and SDL2 profiles, x86/x64 | Pass monotonicity/rate, selector checks, SDL reference ownership, clock fractions, tick/callback accounting, CVAR hand-off, rate changes and shutdown/reinit |
| Linux x64/LP64 shared counter | Builds/runs with GCC 15.2 and the existing RDTSC backend; Linux SDL2 check pending unavailable development files |
| Real-assets attract/menu and platform/input contracts | Pass original demo transitions, menus/live return, path/timer cadence and shared/modern mouse checks |
| Real AudioLib and live production run | Device/voice/MIDI restart checks pass; hidden live `--sound` run completes 60 frames, clock 240/240 in 2.003 s, exit 0 |
| Existing ports | NBlood, Rednukem and PCExhumed Windows x64 SDL/OpenGL builds link with `LTO=0`; native Win32 frontend also compiles |

The raw additional DOS aggregates still say `failed` and the five intentional
cases retain their raw `unexplained` classification. Neither exclusions nor the
comparison policy were widened. Modern `timerUpdateClock` and callback-setting
bodies are unchanged; modern timer shutdown now explicitly releases its counter
ownership and clears callbacks, and frontend initialization propagates failures.
The 100 ms TSC calibration retains its sampling/overhead adjustment but uses a
host monotonic reference instead of depending on ENet/Build state.

Archives and matching receipts under `obj/lameduke/`:

- `lameduke32-shared-counter-debug.exe`, SHA-256
  `ad434fcf3e07ef048c88a26876a7b48323ef7479cf2af327e775b2c4447d4e03`.
- `lameduke32-shared-counter-release.exe`, SHA-256
  `6833895606d341f075d684bb953771bd00f847fbc4a4ec01c69146ef7f108d1e`.
- `build-shared-counter-{debug,release}.json` records Make-derived component
  membership and C/C++ commands, plus sources, headers, objects and product
  hashes. `shared-counter-product-control.json` verifies all 54 declared objects
  match the linked graph and no-op builds preserve object timestamps.

Full corpus receipts are under `validation/` in
`{shipped,additional,baseline-cross}-shared-counter-{debug,release}/`, plus
`maps-shared-counter-release/`. Counter/modern-clock test receipts are in
`shared-counter/check-kh1eh9de/receipt.json` (x86) and
`shared-counter/check-3vlwp35r/receipt.json` (x64). The Linux ELF64 executable,
source hashes, command, compiler and output are retained in
`shared-counter/linux/receipt.json`. No Linux packages were installed; both
available Ubuntu environments lack the SDL2 development metadata.

Further logs use the `shared-counter-` prefix: `modern-build.log`,
`winlayer-compile.log`, `platform-final.log`, `input-final.log`, `attract.log`,
`audio.log` and `live-audio.{stdout,stderr}.log`. Windows project XML parses and
both Apple source phases include the extracted counter. These checks certify
the service boundary, not a complete x64 LameDuke or Linux game frontend.

## Shared build and application runtime checkpoint

The product now uses the common GNUmakefile/Common.mak graph. World-independent
host services and startup-message formatting are explicit components consumed
by the existing ports too. Application initialization owns the shared heap and
division tables; AudioLib no longer creates/destroys those services. The
historical world is still Windows x86, and production VFS has not switched.

Archived products and matching common-build receipts:

- `obj/lameduke/lameduke32-shared-runtime-debug.exe`, SHA-256
  `6de05780eab6946ec9c4ab183962764faff9ceaf8b6a7c0d04428f17579d322b`.
- `obj/lameduke/lameduke32-shared-runtime-release.exe`, SHA-256
  `fe114adc818d55eda7b91edb93fd903fc71bbca1d2ad8f0cc564f85bb51740c0`.
- `obj/lameduke/build-shared-runtime-{debug,release}.json` contains the effective
  component commands, compiler versions, source/header/object hashes and product
  hashes. Current profile receipts live in `native32/{debug,release}/build.json`.

Both products retain the established DOS results: shipped demos complete with
exact schedules (1 strict equal, 7 cosmetic-only); the additional corpus has
52 strict equal, 18 cosmetic-only and the same five documented intentional
original-UB differences, with all 75 unique schedules exact. Raw additional
aggregates still report `failed` and classify those five as `unexplained`;
the policy and raw results were not changed. The release map sweep passes 29/29.
Receipts are under `obj/lameduke/validation/` in
`{shipped,additional}-shared-runtime-{debug,release}/` and
`maps-shared-runtime-release/`.

Each new build also matches its corresponding pre-cutover gameplay-foundation
build in **83/83 complete native traces and exact schedules**. This check covers
all audited numeric state and auxiliary extents, with only the existing typed
pointer normalization and no cosmetic mask. Per-case comparisons and aggregates
are in `baseline-cross-shared-runtime-{debug,release}/` under the validation root.

Build controls in `obj/lameduke/shared-build-controls-final/receipt.json` verify
that a no-op build preserves all 51 object timestamps, changing compiler flags
rebuilds every object, restoring the flags rebuilds them again, and switching
back from release publishes the debug executable without rebuilding its objects.
Profiles retain their separate products, preventing a newer release executable
from accidentally satisfying a debug build.

Real-device integration passes for Windows x86 debug/release and x64 shared
runtime/audio builds: authored VOC repeats, queued owner-thread callbacks,
four-voice priority/pan, MIDI play/pause/resume/stop, device recreation and heap
survival. Audio rejects initialization before the application runtime exists.
The x64 check links/runs the real services and adapter, not the historical world.
Logs are `obj/lameduke/runtime-audio-test.log`,
`shared-runtime-audio-release.log` and `shared-runtime-audio-x64.log`.
The original real-assets attract/menu integration and platform path/timer checks
also pass (`shared-runtime-attract-debug.log`, `shared-runtime-platform.log`).
A hidden production attract run with real sound completes 60 frames and exits
0, exercising device shutdown before window/heap teardown; its logs are
`shared-runtime-production-audio.{stdout,stderr}.log` under the same object root.

NBlood, Rednukem and PCExhumed compile/link as Windows x64 with the shared graph
using their default SDL/OpenGL features and `LTO=0`. `kextract.exe` also links,
checking recursive tool/host dependencies without importing modern world state.
These are build checks, not complete runtime tests of those games. Logs are
`obj/lameduke/modern-ports-build.log` and `shared-build-tool.log`. Windows project
XML parses, both Apple source phases include the extracted formatter, and the
formatter body is byte-equivalent after newline normalization to its old body.
Final trailing blank-line cleanup produces byte-identical debug/release objects;
the source hashes and checks are in
`obj/lameduke/startup-output-whitespace-control.json`.
The SDL build exposed and fixed a missing `FX_Installed` declaration in the
previously extracted FX CVAR unit. The initial failed incremental-build control
also led to a corrected configuration-file dependency; passing controls retain
their own final logs.

## Gameplay foundation completed

The five remaining extended-demo cases are explained as original undefined
behavior, with deterministic native rules in
[UNDEFINED_BEHAVIOR.md](UNDEFINED_BEHAVIOR.md). No genuine reconstruction or
porting error remains unexplained in this validation corpus. This completes
the gameplay milestone under the clarified criterion; it is not a claim of
byte equality with one executable's incidental memory contents or proof for
every possible world/input.

Final Windows x86 archives and matching build receipts are:

- `obj/lameduke/lameduke32-gameplay-foundation-debug.exe`, SHA-256
  `b15979344f39a0daabf5586cae2904a735926e8691b546cf84a52873af5d7e7b`.
- `obj/lameduke/lameduke32-gameplay-foundation-release.exe`, SHA-256
  `987b91ab7eec5f79ffe5d86c5b4acd2213fb6c78998b0da4830b7fc8bf61574d`.
- `obj/lameduke/build-gameplay-foundation-{debug,release}.json` records the
  source, headers, build tools, flags and executable hashes.

| Check | Result |
|---|---|
| Shipped demos against DOS, each build | 8/8 complete, exact schedules; 1 strict equal and 7 cosmetic-only |
| Additional recordings against DOS, each build | 75 unique complete traces, exact schedules; 52 strict equal, 18 cosmetic-only, 5 reviewed intentional deviations |
| Native debug against optimized | **83/83 equal**, complete traces and exact schedules; only audited typed pointers are normalized |
| Playable v5 maps, release | **29/29** load and render |
| Real PLAYER ray functions, O0/O2 | Contract checks pass for untouched miss outputs, invalid starts, preserved miss sparks, wall/floor/sprite hits and firing sound |

The additional selection contains 76 IDs: `certsample` is the exact duplicate
of `certN2.route`. The native cross-build check compares all 92 audited state
extents plus auxiliary extents, including all numeric sprite/player/world,
CON, RNG and list bytes. It applies no cosmetic mask. Its positive/negative
controls catch changed numeric state, truncated traces, missing/incorrect
extent tables and changed schedules.

Raw DOS reports are retained without a new exclusion or changed pass rule.
Their existing classifier still calls the five non-cosmetic differences
`unexplained`, and the additional aggregate retains `status=failed`; the
source review and explicit native decisions explain those cases here. Both
builds now report the same first non-cosmetic fields:

| Recording | Cursor | Raw first field (native / DOS) |
|---|---:|---|
| `certcourse-N2` | 91 | `sprite[222].y`: 14321 / 14322 |
| `certflight-O1` | 460 | `sprite[249].x`: 13975 / 14232 |
| `certL2-slime-gate` | 163 | `sprite[264].x`: 41586 / 218 |
| `certL3-DRONE1-2` | 71 | `sprite[175].yvel`: -1 / 128 |
| `certnavL2` | 391 | `sprite[264].x`: 36008 / 11 |

For L3, the complete DOS comparison differs only in the sprite extent at six
simulation returns. Health, CON state, RNG, world and sprite-list state match.
An earlier no-impact experiment removed the prototype's deterministic 5-point
CON self-damage and changed RNG; it was rejected. The final rule preserves
the spark and its gameplay while defining the no-wall value and no-water
environment. Sound 31 remains; the residue-enabled sound-30 gate is removed.

For the crane case, the exact canonical original replay starts the cursor-91
ray at X=46468, while the native zero-vector policy starts at X=46416. Y,
Z, sector and the full ray vector agree. In a diagnostic-only native run,
restoring that original X origin and the corresponding player X used by the
repeat-size calculation reproduces all 38 bytes of the original marker. This
closes the one-pixel difference as a consequence of the movement policy rather
than a ray-math error. No recording/cursor hook enters production code.
The canonical capture's entire `steps.bin` is byte-identical to the reference
(21,256,712 bytes; SHA-256
`c4549dc71df590ec32dd74552fa0c285e74a1bc96a18bd969c2cd2fc07ca8beb`).

Current receipts are under `obj/lameduke/validation/`:
`shipped-gameplay-foundation-{debug,release}/suite.json`,
`additional-gameplay-foundation-{debug,release}/additional-recordings.json`,
`maps-gameplay-foundation-release/map-sweep.json`, and
`native-cross-gameplay-foundation/native-build-suite-comparison.json`.
Comparator controls are in `native-build-comparator-controls/controls.json`.
The ray test extraction/source hashes are in
`obj/lameduke/player-rays-source.json`; crane diagnostic evidence is in
`obj/lameduke/game-divergence/c91-hitscan-capture5/` and
`c91-native-player-ray-counterfactual/receipt.json` under that divergence root.

## Shared filesystem component pilot

The next infrastructure step has a passing standalone x86 VFS check at O0
and O2. Original `GAME.CON`, `L1.MAP` and `ELEV1.VOC` reads match disk bytes,
and their before/after hashes are unchanged. Directory precedence, case/slash
lookup, listing, seeks/EOF, missing files, real GRP mount/read/list/uninit and
a stored ZIP member pass using the actual shared library and host services.
The overlap negative control rejects an input/output collision before changing
directory contents. No production game I/O or renderer/world component changes.

The immutable receipt is
`obj/lameduke/shared-vfs/pilot/run-jvqiojac/receipt.json`, with executable,
source/header/probe hashes and per-mode build/exercise logs. The overlap
control is `obj/lameduke/shared-vfs/overlap-control.json`.
See the architecture notes for the remaining C bridge and host-lifetime work;
this component check does not claim in-game archive loading or launcher UI.

## Earlier checkpoints

## Historical numeric invalid-index alias experiment

An intermediate sector-query and sector-list adapter mapped audited negative indices
through the original numeric address layout into live native arrays. Both
optimization modes pass the compatibility checks, including cross-field wall
head words, neighboring-byte preservation, dynamic tile/list backing, and
the writable saved keyboard selector.

The archived executables are `obj/lameduke/lameduke32-numeric-alias-debug.exe`
(SHA-256 `3eed4ce3267682c4bc9e15f214614a537a07f5ac1895d4baffc01b73ee7a2253`)
and `obj/lameduke/lameduke32-numeric-alias-release.exe`
(`f089982c4047fbab2436fb4f7433e906bd3ee8288f37e140e46ad11301c6b194`).
Each completed the eight shipped demos (1 strict equal, 7 cosmetic-only) and
all five focused failing recordings with exact schedules. No unsupported-view
diagnostic occurred. The same five unexplained fields/cursors remain: this is
preparation for the stack producers, not a compatibility resolution.
Receipts are in `obj/lameduke/validation/` under
`shipped-numeric-alias-{debug,release}` and
`additional-numeric-alias-{debug,release}`. The previous complete 75-recording
checkpoint below remains the full-suite measurement. This experiment was
removed after the project chose deterministic guards for original undefined
behavior rather than emulating incidental negative indices. Its commits,
executables and raw receipts remain available as historical evidence.

## Shared native audio checkpoint

The game now uses shared AudioLib for effects and MIDI through a sized native
adapter. Windows x86 archives and matching build receipts are:

- Debug: `obj/lameduke/lameduke32-native-audio-sector-debug.exe`, SHA-256
  `3987e2bbe9cf0889b006d55688b99dca0e02c04a2ecd5e0741b38a4b6f547ce2`.
- Optimized: `obj/lameduke/lameduke32-native-audio-sector-release.exe`, SHA-256
  `507b150625c75a7db946db7594b4f3f1e218388a201ca7d7508b00c4c2688fb9`.

The production bridge passes real DirectSound/MME checks in both optimization
modes: authored ELEV2 looping beyond three sample durations, three natural
completions for one sound ID queued until main-thread polling, synchronous
stop/steal accounting, original four-voice priority and oldest-first selection,
stale/invalid handles, independent pan updates, and MIDI position through
play/pause/resume/stop and device restart. Logs, source hashes and standalone
test executables are in `obj/lameduke/shared-audio/integration-results`.
The allocator remains alive across device restart and is destroyed at final
process teardown. Shared division-service units compile for Windows x86/x64;
receipts are in `shared-audio/division-service-check` under the same object root.
This does not certify a full modern-port runtime or exact DOS audio output.

The final debug executable completed a real-clock, sound-enabled 2,100-frame
session in 106.703 seconds, naturally advancing demo1 (L6) to demo2 (O4),
including the next song load. The optimized executable also passed default
attract and explicit demo playback with actual audio devices. Live 60-frame
checks consumed 240 simulation tics in 2.002 seconds with sound and 2.024
seconds silent. These runs used hidden normal windows, not `--headless`:
MME initialization was observed and no window became visible. Commands,
hashes and logs are in `obj/lameduke/shared-audio/sector-final-game/receipt.json`.
The real original-menu integration also passes in both optimization modes;
its logs are in `shared-audio/final-menu-tests` under the object root.

| Final differential suite (both builds) | Strict equal | Cosmetic-only | Unexplained | Complete traces / exact schedules |
|---|---:|---:|---:|---:|
| Eight shipped demos | 1 | 7 | 0 | 8/8 |
| 75 unique additional captures | 52 | 18 | 5 | 75/75 |

The optional reviewed policy passes all eight shipped demos and 70 additional
captures. The same five additional failures remain strict: course-N2 at cursor
91; flight-O1 at 460; L2-slime-gate at 163; L3-DRONE1-2 at 71; navL2 at 391.
Their exact fields and layout-sensitive values remain in the per-case reports.
The aggregate additional receipts intentionally have `status=failed` for those
five complete divergences. No comparison policy or extent changed. The final
optimized map sweep passes all 29 boards.

Receipts are under `obj/lameduke/validation/`:
`shipped-native-audio-sector-{debug,release}/suite.json`,
`additional-native-audio-sector-{debug,release}/additional-recordings.json`,
and `maps-native-audio-sector-release/map-sweep.json`.

During integration, the larger native layout exposed four access violations
in these already-divergent extended routes. `sector[-1]` was reading unrelated
native camera-buffer pointers. The original address map proves that this
37-byte view aliases bytes 1–37 of sprite 4095. The collision query adapter now
uses that actual backing record and its existing legacy sector-head view.
The compatibility unit passes in both modes and all four focused recordings
complete again with exact schedules. No invalid sector is mapped to a valid
sector or replaced with a zero-filled object. See O5 in
[RECON_FEEDBACK.md](RECON_FEEDBACK.md); the intermediate crash receipts remain
under `*-native-audio-final-*` for provenance.

The original assets and reconstruction tree remain read-only. DOS differential
captures have audio disabled; they do not establish sound-enabled DOS state
equality. [AUDIO.md](AUDIO.md) records the source defects, original voice rules,
MIDI buffer lifetime, native presentation choices and gameplay coupling.
The root executable is restored from the pinned debug archive above with its
matching `obj/lameduke/build.json` and verified source/header/tool hashes.

## Earlier original startup checkpoint

Default launch now begins `MYDEMO_1.DMO` in MODE_DEMO and uses the original
menus to enter a game. The tested Windows x86 archives are:

- Debug: `obj/lameduke/lameduke32-original-startup-debug.exe`, SHA-256
  `e3415dfbccb1251381fd4aebe03c2b6bf69b74699d9bc4f58e1bc1797e99b6fd`.
- Optimized: `obj/lameduke/lameduke32-original-startup-release.exe`, SHA-256
  `93874547d2b1dcf1e51271ba161e0e94358b0208664afd680cd0dd4cf4d9f410`.

`--test-attract` and `--test-live` pass in both modes. Attract checks cover
initial presentation, event-only polling, input bytes, the N−1 outer limit and
zero-tic drain through record N, the full 1–7, 0 cycle, and mode transitions.
The real-assets `--test-attract-assets` check also passes in both modes:
natural demo1→demo2 rollover, Escape/main menu, actual new-game/episode/skill
handlers into MODE_GAME, live pause and Quit to Main Menu back to demo1, and
Q into MODE_END. It uses the real platform/game code with controlled clock
and scan-code input, and sets the original debug flag to skip the modal bonus
screen. Each run presents 2,089 attract frames and 9 live frames.
Logs are under `obj/lameduke/validation/original-startup-tests`.

Separate final-executable CLI checks use default startup without debug mode,
with `--sound` absent/present, for both builds. Since these runs are headless,
audio is disabled in either case. All start on demo1's L6 map and return
through the 12-frame budget in about 0.58 seconds. Their hashed commands and
logs are in `obj/lameduke/validation/original-startup-cli/receipt.json`.
These checks do not claim visible foreground cursor observation.

A longer headless default session with the `--sound` flag completed 2,100 frames in
106.266 seconds and naturally advanced demo1 (L6) to demo2 (O4), using the
real Windows performance-counter clock; headless mode did not open audio
devices. Demo1 contains 12,540 recorded tics
(104.5 seconds at 120 Hz). This checks clock continuity across the original
level setup, beyond the controlled-clock integration test. Its receipt is
`obj/lameduke/validation/original-startup-clock-rollover/receipt.json`.

Both pinned executables retain the same complete differential results:

| Suite | Strict equal | Cosmetic-only | Unexplained | Exact schedules |
|---|---:|---:|---:|---:|
| Eight shipped demos | 1 | 7 | 0 | 8/8 |
| 75 unique additional captures | 52 | 18 | 5 | 75/75 |

The opt-in policy therefore passes all eight shipped demos and 70 additional
captures. The same five additional failures remain visible and strict; no
comparison policy changed. The aggregate additional receipt intentionally has
`status=failed` for those five cases. The optimized map sweep passes all
29/29 boards. Receipts are under
`obj/lameduke/validation/shipped-original-startup-{debug,release}/suite.json`,
`additional-original-startup-{debug,release}/additional-recordings.json`, and
`maps-original-startup-release/map-sweep.json` in that validation directory.
At that checkpoint, the root `lameduke32.exe` was restored from its pinned
debug archive with the matching build receipt and source/header hashes.

## Earlier foundation checkpoint

Debug executable SHA-256: `e8d561eecc92703c9a626cee8210cc1cb2c6f647a2e2a86cf0036ee2e5b4f725`.

Optimized executable SHA-256: `c8bf986b63c06f2c35966b179fbc9246aa7ed311205a6054fe8c77e0ad3934c4`.

Both are Windows x86 MinGW-w64 builds (`-O0` / `-O2`), archived under
`obj/lameduke/lameduke32-foundation-*.exe`. The newer shared-input checkpoint
below records the subsequent executable.

The original assets and `D:\Prog\lameduke_recon` remained read-only. Replay
uses native `--debug`, matching the accepted DOS `/d` captures, audio disabled,
and separate writable user directories. Each build completed and compared
18,688 simulation returns. All eight rendered-frame/cursor/clock/IRQ schedules
match, and all 29 originally playable v5 maps load and render.

| Demo | Paired steps | Raw strict result | Reviewed classification | First raw difference |
|---|---:|---|---|---|
| 0 | 2064 | divergent | cosmetic_only | cursor 94: `sprite[158].x` |
| 1 | 2959 | divergent | cosmetic_only | cursor 369: `sprite[486].x` |
| 2 | 212 | divergent | cosmetic_only | cursor 59: `sprite[163].x` |
| 3 | 773 | equal | equal | None |
| 4 | 2217 | divergent | cosmetic_only | cursor 1791: `sprite[504].x` |
| 5 | 1648 | divergent | cosmetic_only | cursor 68: `sprite[294].x` |
| 6 | 5266 | divergent | cosmetic_only | cursor 33: `sprite[299].x` |
| 7 | 3549 | divergent | cosmetic_only | cursor 69: `sprite[268].x` |

The explicit `--allow-cosmetic` policy accepts all eight complete traces in
both builds. All 91 non-sprite extents remain strict and equal throughout.
Within the sprite extent, only reviewed hidden LASERSITE x/y/z and repeat-size
bytes differ. Retained free-list bytes are eligible only after an observed
paired hidden marker, with provenance cleared on reuse or changed metadata.
All owner, sector/status, collision flags, links, actor state, clocks, RNG and
other fields remain strict. There is no unexplained first difference.

Raw strict status and the first changed field remain in every report: strict
byte equality is still 1/8, not 8/8. The native ordinary-miss fallback is an
intentional cosmetic policy, not a reconstruction correction. See
[COMPATIBILITY.md](COMPATIBILITY.md) for the source cause, limits and rules.
Invalid-start paths and gameplay-dependent invalid-memory cases are not
included in this exception.

## Shared-input integration checkpoint

The native target now links the hardware mouse/cursor service also used by
the modern Windows Raw Input frontend. The archived tested
debug build has SHA-256
`98345cf8673d8c6ea588a1d6d012335e7a368ee36c2011ef5a0d88f1551db2f0`.
The optimized build is
`aa0181af7dca8d85f38edcf960565e2d90d9c07085d29cac7925cfd1871c49b3`.
Both are archived as `obj/lameduke/lameduke32-shared-input-*.exe` with matching
build receipts, including source and header hashes.

Both builds completed all 18,688 shipped-demo simulation returns and matched
every frame schedule. Results remain raw strict 1/8, reviewed cosmetic 8/8,
with no unexplained difference. Receipts are under
`obj/lameduke/validation/shared-input-final-{debug,release}`. The optimized
build also loaded/rendered all 29 maps; its receipt is
`obj/lameduke/validation/maps-shared-input-release/map-sweep.json`.

`--test-input` passes for debug and optimized builds. It exercises the actual
native message adapter, the shared cursor lifecycle with controlled host calls,
and real Raw Input registration/retarget/removal with hidden windows. Checks
include physical button mapping, bounded short motion, foreground gating,
balanced cursor visibility, failed registration/centering, focus and suspended
capture, shutdown and stale menu-click removal. The shared lifecycle and real
registration checks also pass as x64 programs. A harness of the actual modern
Raw Input consumer passes in x86 and x64: initialization failure/retry, HWND
replacement, requested capture, physical button/callback mapping, stale input
release, nested suspension, malformed packets and shorter keyboard records.
The changed modern
`rawinput.cpp` and OpenGL-enabled `winlayer.cpp` compile for x86 and x64;
this is not a full modern-game runtime certification. The desktop test launcher
could not give its visible probe foreground ownership, so interactive cursor
hiding/recentering was checked through the controlled host, rather than claimed
from that probe.

Live optimized checks consumed 240 simulation tics in 60 frames: 2.023 seconds
silent and 2.004 seconds with sound. Logs and executable hash are in
`obj/lameduke/validation/shared-input-live/receipt.json`. Live-loop and platform
timer/path checks also pass. The shared integration does not broaden the
cosmetic comparison policy or resolve the additional routes below.

## Additional original recordings

Three additional route/feature recordings were replayed against their accepted
full-state DOS captures: N2 route, L3 DRONE1-2, and L2 slime-gate. These used the
archived foundation debug executable (SHA-256
`e8d561eecc92703c9a626cee8210cc1cb2c6f647a2e2a86cf0036ee2e5b4f725`),
`--debug` to match the reference `/d` launch, each capture's exact DMO alias,
and a private native user directory seeded with the capture's `SETUP.DAT`.
Every base asset hash in the three reference `inputs.json` files matched the
read-only `assets` directory; the DMO and SETUP overlay hashes also matched.
All native/reference frame/IRQ schedule rows match exactly when parsed with
`replay_schedule.py` (the TSV files use different line endings).

| Recording | Stored inputs | Paired returns | Schedule frames | Raw strict result / classification | First raw difference | First unexplained difference |
|---|---:|---:|---:|---|---|---|
| N2 route | 222 | 221 | 222, equal | divergent / cosmetic_only | cursor 71: `sprite[222].x` | None |
| L3 DRONE1-2 | 499 | 498 | 499, equal | divergent / unexplained | cursor 71: `sprite[175].yvel` | cursor 71: `sprite[175].yvel` |
| L2 slime-gate | 1,141 | 1,140 | 1,141, equal | divergent / unexplained | cursor 55: `sprite[264].x` | cursor 163: `sprite[264].x` |

The L3 cursor-71 row is tile 1210, status 4, sector −1, owner 168; its
`yvel` is −2816 in the native snapshot and 128 in DOS, while the other row
fields match. This is consistent with the already tracked missed-hitscan
stack-home path in [COMPATIBILITY.md](COMPATIBILITY.md). The row's `yvel`
gates `spritesound(30,i)` on its next update at cursor 72, before unlink, so
the mismatch is audio-observable. A subsequent original write-watch identifies
the producer for this call as the shell movement's popped `walldist=128`
argument; a general native last-writer model remains unimplemented, so the
trace stays unexplained and strict. In the L2
cursor-163 row, tile 214/status 5, native
coordinates and sector are `12477411, 35794, 20992, 351`; DOS has
`218, 4757526, 4757444, -7540`. The row's remaining fields match. This stays
unexplained and strict, consistent with the existing invalid-sector LASER and
sector-list diagnostics; it receives no cosmetic exception.

The L2 capture differs across these paired states by extent in 448 sprite,
448 wall, 448 `headspritesect`, 977 `prevspritesect`, and 448 `nextspritesect`
steps; 117 sprite-step differences are classified cosmetic. The L3 capture
has six unexplained sprite-difference steps and one cosmetic sprite step. The
N2 route has four sprite-difference steps, all classified cosmetic. Raw
first-difference fields and per-extent counts are preserved in the reports.
Full state, schedule, comparison and hash receipts are under
`obj/lameduke/additional-recordings`; the aggregate receipt is
`additional-recordings.json`. The final exact-SETUP runs are in the
`*-setup-matched` folders; the unsuffixed folders are provisional runs made
before copying the reference SETUP overlay. This is a representative sample,
not a pass claim for every recording in the reconstruction corpus.

### Canonical additional capture corpus (wall-alias checkpoint)

The wall-alias debug and release builds were run against all canonical
`replay/cert*` captures, excluding shipped `cert0`–`cert7`; `prefix-*` and
non-`cert` pilot directories were not selected. The runner deduplicated the
identical `certsample` / `certN2.route` startup configuration, so 76 selected
IDs produced 75 native replays (27,465 stored DMO inputs). Every selected
recording's base asset, alias, and SETUP hashes matched its `inputs.json`, and
both builds matched all 75 native/DOS schedules exactly. `certsample` was deduplicated
against `certN2.route` only after confirming identical startup/SETUP/alias
metadata and identical DOS oracle hashes: `steps.bin`
`843abef97fda3584dcefc7ee895603eeb79399f83c944c477eedfbb1cf0b1815`,
`schedule.tsv`
`561bcd7e59aaeeba5709fa5e094d1257bf955b31e9a8042a80bb944818b8fbaf`, and
`observer.cfg`
`f9ae224d98ba66dfd4dcdde4b779875b800556e607b3cdae53ab8cb0ff7a32b5`.

| Coverage result | Count |
|---|---:|
| Selected IDs | 76 |
| Unique native replays | 75 |
| Strict-equal in debug and release | 52 |
| Raw strict divergent in both builds | 23 |
| Cosmetic-only under explicit hidden-LASERSITE policy | 18 |
| Unexplained state differences in both builds | 5 |
| Complete passes with the explicit policy | 70 |
| Exact schedule matches | 75 / 75 |
| Deduplicated capture | `certsample` → `certN2.route` |

The wall-alias builds' five remaining unexplained first differences are preserved below. The
sprite fields remain unexplained; no additional LASERSITE exception is implied
by these results. Debug and release agree on the affected captures and counts,
although the first field can vary with build layout in `certcourse-N2`.

| Capture | Cursor | Debug first field/value | Release first field/value | DOS value |
|---|---:|---|---|---:|
| `certcourse-N2` | 91 | `sprite[222].y` = 14319 | `sprite[222].x` = 61120 | 14322 / 46629 respectively |
| `certflight-O1` | 460 | `sprite[266].x` = 12411991 | `sprite[266].x` = 14086 | 3790788 |
| `certL2-slime-gate` | 163 | `sprite[264].x` = 12411903 | `sprite[264].x` = 41537 | 218 |
| `certL3-DRONE1-2` | 71 | `sprite[175].yvel` = −2816 | `sprite[175].yvel` = 28675 | 128 |
| `certnavL2` | 391 | `sprite[264].x` = 12411886 | `sprite[264].x` = 36144 | 11 |

All five L4-JELLYFISH captures now compare strictly equal in both builds,
including animation pointers and sector state. The L3 difference is the
previously noted audio-observable missed-hitscan path. The other sprite rows
remain unexplained pending their own provenance checks.

Corpus receipts, including raw strict statuses, opt-in classifications,
per-extent counts, aliases, source hashes and DOS oracle hashes, are
`obj/lameduke/validation/additional-wall-alias-debug/additional-recordings.json`
and `obj/lameduke/validation/additional-wall-alias-release/additional-recordings.json`.
The debug executable SHA-256 is
`1c5d8ed578bf8e250e3f15692c5bccf3d7fbd9124f98e33300bcc7c81e4187e5`; release
is `5ae73638dae85fbbaa6ef7ffea749b683777ff594100d28fba1493d74ed8edca`.

## Checkpoint 3 + accuracy layers

The final gate at `4f999ebbf` includes the settled-debris renderer fix and
the WinMM MIDI fix. It compares the shared-engine module with the rebuilt
native reference using the eight shipped demos and 75 unique additional
recordings. The recorded-command stages require byte-identical schedules.

| Layer | Result |
|---|---|
| Canonical state | Debug 83/83 and release 83/83. |
| Classic presentation | Release 83/83, exact ordered LDP0002 at 320×200. |
| Polymost presentation | Release 83/83, exact sprite and surface appearance by ID within each view pass and exact ordered overlays. |
| Classic framebuffer | Release 83/83 across 44,459 frames and debug 8/8 across 16,995 frames. |
| Tick-exact live differential | 7/7 scenarios, 69/69 native checkpoints exact and 69/69 DOS milestones reached. |
| Focused live checks | 15/15 comparisons, including 57 held-fire updates and 444 high-score bytes. The port ran 38 consecutive four-tic catch-up updates after a 1.2-second stall. |
| Frontend smoke | Classic and Polymost both passed with music enabled through WinMM (Microsoft MIDI Mapper). |

The native live driver supplies deterministic SDL input at the simulation
boundary. Its gate compares the full local player record and the common v5
world projection at each checkpoint. DOS retains its variable-tic pace and
provides a milestone column. Aligning the attract draw boundary resolved
the reported flip-bit discrepancy for sprite 17, tile 1536. The first
intermission now retains recording state 2 through the transition from
attract and clears it when the live level starts. Escape in attract opens the
main menu before the current page can process it, matching the reference's
update order.

Framebuffer calibration recovers the six-bit palette DAC values, measures
the changed-pixel fraction and the largest high-contrast connected region,
and retains reviewed exceptions by recording, frame and rectangle. The
missing-sprite control produced a new region of 183 pixels at demo 0 frame
766, where the baseline's largest region had three pixels. The per-recording
summary metrics still passed, demonstrating the need for the per-frame
region check. [Framebuffer baseline](FB_BASELINE.json)

The Classic mouse check moved yaw from 792 to 800 and pitch from 94 to 100.
Polymost produced the same movement. The earlier verify lane's Polymost
smoke used a music-disabled profile after a WinMM MIDI stall. The final
run used private music-enabled profiles for both renderers. Build, gate,
focused live and smoke receipts are under `obj/checkpoints/finalize-head/`.

The presentation follow-up adds the shared renderer's full 16-bit sprite
`cstat` input to LDP0003 alongside the existing appearance field. The
reference exports the equivalent flags from its 1994 draw path. Reverting
only the bit-7 fix in a scratch release build leaves canonical validation
at 83/83 and drops both presentation stages to 79/83. The E1L1 can-shot
fixture fails in both renderers on 31 of 310 frames. The first difference
is frame 212, cursor 211, sprite 183, where `renderer_cstat` is 129 in
the scratch build and 1 in the reference. The corrected build passes
the fixture in both renderers and repeats the full module gate with
83/83 in each presentation mode. The updated receipts are under
`obj/checkpoints/finalize-cstat/full-gate/`, and the negative control is
under `obj/checkpoints/finalize-cstat/scratch/gate/`.

## Milestone 6 interpolation and menus

The merged module keeps four-tic simulation updates while Classic and
Polymost draw extra 3D frames. Menu and 2D page updates retain the 30 Hz
cadence. Restoring a saved game invalidates the displayed interpolation
history before the next presentation.

| Gate | Result |
|---|---|
| Canonical state and schedules | Debug 83/83 and release 83/83. |
| Presentation, interpolation off | Classic 83/83 exact ordered LDP0003 and Polymost 83/83 by draw identity. The separate can-shot fixture passed in both. |
| Classic framebuffer regression | Release 83/83 across 44,459 frames and debug 8/8 across 16,995 frames. |
| Moving door and Troop at 180 Hz phases | Both renderers passed all five strict interior samples and drew seven distinct poses. |
| Live differential | 69/69 tick-exact, including 13 save/restore checkpoints. |
| Focused live checks | 15/15 matched. After the induced stall the live loop caught up through 38 consecutive four-tic updates. |
| Menu and 2D pages | 69 captures per renderer at 2560×1080 with cleared margins and a full-window pointer. 68 per renderer at 640×400, the 320×200-equivalent windowed mode. Both sizes showed nine intermission shades and both key bindings survived restart. Controller pages also passed visual review with a virtual SDL gamepad. |
| State-driven smoke | Classic 3/3 and Polymost 3/3 in fresh profiles with interpolation and AudioLib OPL3 music enabled. |
| User map and recording | A profile v5 map started through the browser in both renderers. Each recording contained 47 four-tic commands and the native trailing sentinel. The decoded commands matched those sampled live across 182 3D draws with interpolation enabled in each renderer. |
| Map editor | 29 shipped v5 maps round-tripped. The extra-record fixture also preserved its opaque trailer. |
| Windows links | EDuke32, Rednukem, PCExhumed, NBlood, Mapster32, RRMapster32 and LameMapster32. |

The live attract probe sampled five four-tic menu intervals in each
renderer and observed intermediate 3D poses behind the menu. The recording
replay reproduced the live player position, angle, pitch and ammunition.
Canonical state and replay schedules also matched the standalone reference
with debug off. Each recording produced byte-identical canonical output
and schedules in four replay modes, covering the endpoint and a midpoint
in both renderers. Use `--no-debug` for newly recorded demos when replaying
against the original data profile.

The module checkpoint is under `obj/checkpoints/m6-verified/`. Live
user-map and recording results are under `obj/checkpoints/m6-verified-runtime/`.

## Live timing in the earlier shared-frontend checkpoint

Live play now has a sound-independent 120 Hz clock and four-tic updates
(30 paired simulation/render frames per second), following the later ports.
Zero-tic polling does no game or stateful renderer work. The final optimized
60-frame GUI checks measured 2.017 seconds without sound and 2.004 seconds
with sound; both consumed exactly 240 simulation tics. Results are in
`obj/lameduke/live-pacing/final/cli-results.json`.

A separate actual-game harness ran scripted movement, jumping and firing for
240 frames with the music option off/on; the semantic timelines matched byte
for byte. An explicit moving-floor fixture also matched: sector 0 moved from
8192 to 10240 at 32 units/tic, advancing 128 units per four-tic frame. These
are native input/timing checks, not additional DOS equivalence claims. Receipts
are `obj/lameduke/live-pacing/receipt.json` and `moving-floor-receipt.json`.

## Controls and receipts

`--test-live` checks real wrapper call order, no work before a deadline,
paired catch-up frames, menu/resume timing, reset/wrap, and one live key/clock
tick with music enabled. `--test-platform` checks callback rates, mode changes
and asset-overlay isolation. These pass in debug and optimized modes.

Comparator controls cover identical traces, individual negative fields,
malformed/truncated/missing extents, unequal N-1/N lengths, and earlier first
difference preservation. Cosmetic controls cover each of the five eligible
fields, hidden-to-free provenance, changed hidden angles, valid-hit reuse,
non-LASERSITE records, owner/sector/status/collision flags and free-state
metadata changes. Unreviewed differences and incomplete traces still fail.
The EXEV reader was previously independently cross-checked against the
reconstruction reader for all 2,064 demo-0 snapshots and the full field catalog.
Portable primitives and WinMM VOC/MIDI lifecycle smoke tests also passed.

Earlier foundation captures and reports are under
`obj/lameduke/validation/shipped-foundation-debug` and
`obj/lameduke/validation/shipped-foundation-release`. `comparison-reviewed.json`
contains that checkpoint's policy result; raw reports remain beside it.
Matching hashed map receipts are under `maps-foundation-debug/map-sweep.json`
and `maps-foundation-release/map-sweep.json` in that validation directory.
Large/generated captures and game assets are not committed.

The bootstrap remains Windows x86. Non-`cert` pilot recordings and full
gameplay routes have not been certified. Launcher/settings, user-map UI,
higher resolutions, widescreen and interpolation follow the shared-service
integration stages in [ARCHITECTURE.md](ARCHITECTURE.md).
