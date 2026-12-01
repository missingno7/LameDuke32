# LameDuke32 integration roadmap — architecture review

The architecture review below records baseline `148e13762` (2026-11-29).
The migration checkpoints record the current implementation and next work.

Confirmed release choices: Windows x64 first, Linux portability checked early;
a versioned native save format, with original DOS save import deferred.
SDL2 is the approved platform integration path. A completed service cutover
removes its superseded production implementation without a private fallback.
The reconstruction repository remains read-only.

Implementation checkpoint after acceptance: the shared make component graph,
world-independent host/startup-output dependencies and application-owned runtime
lifetime are integrated. The private Python product compiler graph is removed.
These are cutovers within the foundation work; canonical portable state,
the full x64 game and settings/content models remain
pending. See [ARCHITECTURE.md](ARCHITECTURE.md) for the implemented boundaries
and [VALIDATION.md](VALIDATION.md) for checkpoint evidence. The assessment below
records the reviewed baseline and intended acceptance gates.

The next completed service cutover extracts existing host counters from the
modern clock/OSD implementation. LameDuke's QPC implementation is removed;
historical pulse delivery and libc RNG move into game-owned units. Counter
selection/initialization is shared with the existing ports and exercised in
SDL2/native Windows builds. Metadata membership now follows Make's actual
dependency graph instead of a second fixed list. SDL2 remains the preferred
window/frontend integration path. Its window, events, relative capture, key map,
mode management and software presenter are now extracted and consumed by both
LameDuke and the modern SDL frontend. The private Win32 window/input/DIB backend
is removed. The Windows file resolver remains scheduled for the VFS cutover.

### Retirement register

| Production ownership | Status / next gate |
|---|---|
| Standalone LameDuke game tree | Retired (2026-12-01). The reconstructed engine, game, platform, headers, tests and exporters moved to `tools/lameduke/oracle` for opt-in validation through `lameduke-reference`. The standalone launcher flow, paced demo viewing and command-line audio activation were removed. The shared-engine module owns play and distribution. |
| Python product compilation/link graph | Retired; common Make components own it. Python still configures invalidation/publication and records evidence. |
| Audio-owned shared heap/division lifetime | Retired; application startup/shutdown owns it across device restarts. |
| Private QPC sampling | Retired; shared counters feed historical game-owned pulse scheduling. |
| Private Win32 window/message loop/DIB/raw mouse | Retired; `win32.c` is deleted, with shared SDL2 services used by both frontends. No LameDuke WIN fallback. |
| Forced DirectSound device selection | Retired; AudioLib's SDL2 PCM capability profile selects the existing driver. Historical voice semantics remain game glue. |
| Duplicate engine/game v5 records and raw-struct board I/O | Retired; one fixed-width historical world definition and explicit production wire codecs. |
| Animation pointer list and pointer-taking registration API | Retired; stable world kind/index/field identities own targets. Only the existing raw regression observer synthesizes legacy pointer words. |
| Player song and HUD chat pointers | Retired. Song IDs identify table entries and the chat source ID selects the shared typing buffer. Legacy raw validation projects their historical addresses. |
| CON actor roots, interpreter cursor and compiler write pointers | Retired. Actor roots, compiler destinations and fixups, and the interpreter cursor use checked script IDs. Compiler label scratch stores IDs for references. |
| Process-address CON bytecode words and actor cells | Retired. `int32_t` words/cells hold historical values projected at the fixed original script base `0x0026B6C8`; identity is the provenance tag; dereferences resolve tags only. |
| `paths_win32.c`, CRT asset macros and map alias | Retired from production. The test oracle uses these for isolated asset overlays, map validation and live fixtures. |
| Pointer-bearing records and trace export | Retired for Windows: host addresses use `intptr_t`/typed pointers, and LDC0001 canonical traces are identical on x86 and x64 for all 83 recordings in both profiles. Retired for Linux: the shared module uses fixed-width gameplay and v5 wire types, and the Linux x86-64 build reproduces all 83 canonical traces byte for byte. |
| Actor historical-long binding and untyped-restore hook | Retired with typed actor storage and the raw save path. Explicit store/copy/update semantics remain; no inferred-reference fallback. |
| Raw native saves | Retired. Versioned native save v1 (`.LDS`, content identities, CRC, transactional load) is the only save path; DOS import remains deferred. |
| Packed legacy settings | Remain until a single-owner settings model replaces them; no second persistent format. |
| Historical key/mouse polling ownership | The host is shared now; MACT/action translation replaces game-side polling only after settings/replay contracts are ready. |

The SDL service harness runs on Windows x86/x64, including hidden native-window
presentation. Linux LP64 compilation of the host and adapter passes with bundled
SDL declarations; a linked Linux SDL run still requires the missing development
package. These checks do not complete milestone 1's full x64 gameplay gate.

The next foundation boundary unifies the historical v5 world records with
fixed-width fields and production little-endian codecs; the duplicate game/
engine declarations and raw-structure board reader/writer are retired. Codec
checks cover ILP32, Windows LLP64 and Linux LP64. This is a prerequisite for
portable state, not completion of canonical export or x64 gameplay.
[PORTABLE_STATE.md](PORTABLE_STATE.md) records the mixed CON/actor-cell audit
and explicit reference-provenance gate before the exporter or saves can be
called pointer independent. The old comparison heuristic is not a save schema.

CON emission now records explicit scalar/reference/expression identity through
labels, aliases, includes, word copies and fixups, following the same principle
as Rednukem's pointer bitmap. The original values/interpreter and raw LDV policy
remain authoritative. Actual-compiler differential fixtures cover address-like
scalars, distinct process bases and retained/overwritten words. The actor-cell
boundary follows below; the complete canonical exporter still gates pointer
migration. This does not complete the x64 or native-save milestone.

Actor-cell provenance is now attached to actual stores, copies and updates
through the original constructors, interpreter and effects. Free/reused rows
retain it until the historical code writes them. Bytecode words and actor
cells are now `int32_t` historical values with tag identity, and the raw
save path is replaced by native save v1 (see
[PORTABLE_STATE.md](PORTABLE_STATE.md)). The full canonical exporter and the
remaining pointer-bearing records (renderer resources, platform handles)
still gate the full x64 game.

Animation targets have now crossed their storage gate: fixed-width identities
replace the runtime pointer array, including retained inactive entries and the
documented historical wall-tail alias. Goals, velocities and count are fixed
width too. The raw observer retains its original schema; no parallel pointer
backend or persistent format is introduced. The player song and chat references
now use stable IDs too. CON actor roots, the active actor definition and
the interpreter cursor have also migrated, along with compiler write cursors
and label references. Bytecode and actor-cell storage,
canonical export, renderer resources and full x64 gameplay remain foundation
work before VFS/settings and wider user-facing modernization.

## Integration requirement and remaining bootstrap ownership

Clarified against `5bbe1ac6f`: the destination is a game integrated into the
shared NBlood runtime, not a separate platform implementation hosted in this
repository. The historical world does not require historical host services.
No further user-facing features should extend the private Win32 backend,
CRT asset resolver, private input polling or legacy configuration persistence.

The last cutover is a useful shared-code boundary, not completion of native
platform integration. Existing ports consume the extracted host/startup-output
components, and Make now owns product compilation/linking. LameDuke now shares
its SDL2 host; its remaining configuration/publish/receipt steps require
Python. Those remaining distinctions must be assessed individually:

| Current ownership | Required destination / retirement condition |
|---|---|
| Window, message loop, DIB conversion/presentation, focus and device polling | Retired at SDL2 cutover: both frontends consume extracted `sdl2host.cpp`, shared key translation and `softsurface.cpp`. The LameDuke adapter retains only historical semantic mapping. |
| Host timing / historical pulse scheduling | Private QPC sampling is retired. Shared host counters feed game-owned `ld_clock.c`; `ld_random.c` owns the prototype RNG. Keep this separation while replacing the remaining window/event/delay services, without binding historical clocks to modern `ClockTicks totalclock`. |
| CRT path resolver, `open`/`fopen` macros and map filename alias | Shared VFS/search paths and explicit writable-profile APIs, plus one content/level request model. Migrate asset readers to real shared handles; remove the old resolver and alias without retaining a production fallback. |
| Packed legacy settings and direct scan-code/mouse polling | Shared configuration parser/CVAR infrastructure and MACT bindings/device state. One settings owner, with a bounded projection into legacy gameplay fields. No private config parser, second live settings file or separate modern input manager. |
| `shared_audio.cpp` driver constants and `ldaudio` capability profile | Retain only the historical sound/voice semantic translation. Use shared device/configuration services and AudioLib capability/dependency definitions. Separate compilation directories are legitimate; independent source filters, device policy and codec option inventories should not proliferate. |
| Python configure/publish steps | Compilation/linking belong to Make, and metadata membership/commands now derive from its computed graph and compilation rules. Generalize the remaining build invalidation/publication policy through shared make rules/tooling. Retain Python for validation, hashes and orchestration. |
| `platform/runtime.cpp` startup ownership and console output sink | Application orchestration is legitimate game glue. As the shared frontend is integrated, consume its common startup/logging/shutdown lifecycle; do not grow a parallel runtime framework here. |
| Old save records and DOS compiler/header shims | Native versioned state with fixed-width values and explicit references; a later read-only DOS importer. Remove obsolete host/ABI macros as call sites migrate. Retain deliberate numerical compatibility operations that affect historical behavior. |

The main refactoring obstacles are concrete: `sdlayer.cpp` owns modern-world
initialization and drawing hooks; `timer.cpp` updates the modern clock object;
OSD combines CVAR dispatch with renderer-dependent drawing; MACT consumes those
platform/OSD APIs. The SDL host and software surface are now independent of the
modern world. Refactor remaining responsibilities in their existing shared
implementations. Dummy modern world globals, duplicated service bodies and
permanent fallback chains are not acceptable ways to satisfy their dependencies.

Game-specific action definitions, command translation, asset definitions,
menu appearance/callbacks, native save schema and v5 renderer/editor integration
remain appropriate. They encode actual game differences. Sharing infrastructure
does not mean copying Rednukem's gameplay/configuration schema or importing its
entire menu graph.

There is no fundamental architectural blocker and no unresolved product choice
requiring user clarification. Bounded shared-code refactoring is already within
the intended scope; existing consumers must remain buildable and be validated.
SDL2 is the recommended backend direction given the existing default and early
Linux requirement. Windows x64 remains the first complete release target.

The next foundation work should establish portable state contracts alongside
the remaining service integration. Pointer-independent trace export precedes
pointer-width changes, but completing the entire x64 world is not a prerequisite
for extracting shared frontend/timing/VFS services. The SDL2 platform cutover
proves the existing classic framebuffer and controls on shared services and
removes the private backend before adding new display/input UI features.
Each service cutover must preserve the original differential corpus and avoid
leaving two production authorities for the migrated service.

## Assessment

The proposed destination is right, but the nine stages hide several dependencies.
Shared infrastructure is not a single ready-made library: the existing engine
component owns both host services and the modern world. LameDuke must consume
the former without acquiring the latter. Configuration and content identity
need to precede their UI; pointer-independent state needs to accompany x64;
render-effect separation must precede widescreen as well as independent FPS.
Launcher work need not wait for the entire custom-content menu. A basic v5
editor need not wait for Polymost.

The current gameplay-validation milestone is complete for the recorded corpus,
subject to its documented intentional original-UB and cosmetic differences.
Keep those raw results and their classifications. This does not certify future
input formats, sound-enabled simulation, arbitrary presentation schedules or
save/load continuation; those need their own regression coverage.

## Intended ownership

* **Shared runtime:** build/platform initialization, allocator and logging
  lifetime, events, windows, monotonic time, input devices, VFS, configuration
  primitives, indexed framebuffer presentation, AudioLib and device enumeration.
* **LameDuke core:** 32-bit gameplay arithmetic, historical world and collision,
  both v5 neighbor pairs, heightmaps, CON, actor state, original demo decoding,
  logical simulation clocks and historical sound/gameplay rules.
* **LameDuke integration:** game actions, settings definitions, content profile,
  level requests, portable state schema, input translation, menu definitions,
  launcher data and renderer adaptation. These are permanent game-specific
  responsibilities, not automatically technical debt.

Do not introduce a second authoritative world to satisfy modern Build APIs.
Do not repeatedly convert v5 geometry through v7. Extract narrow shared service
interfaces with existing consumers migrated to them, rather than providing
dummy engine globals or copying a second platform backend into LameDuke.

### Existing components: actual reuse boundary

| Component | Reuse and required work |
|---|---|
| GNUmakefile/Common.mak | Reuse toolchain/platform/options/dependency machinery. Split host-service dependencies from the implicit full `engine` dependency. Retire the private Python product build; retain Python validation and receipts. |
| Shared baselayer/SDL2 or Windows frontend | Refactor world-dependent initialization and drawing hooks. SDL2 is the existing default backend and the proposed first integration path; verify its service boundary before committing to backend-specific implementation. This does not require writing a new LameDuke SDL backend. |
| Allocator/logging/async/division/mutex services | Several already link through AudioLib. Move application lifetime out of audio ownership before adding VFS/input/video consumers. Allocation ownership must be explicit; the historical tile-cache policy can remain separate. |
| VFS, kplib, klzw | Real O0/O2 pilot already passes. Integrate the existing default VFS configuration, mount order and writable domains. Cover all descriptor operations, not just open; migrate the few stdio asset reads explicitly. Do not add a second mini-VFS or a silent CRT fallback. |
| MACT controls | Reuse device collection, bindings, sensitivity, analog/deadzone machinery. Supply LameDuke actions and command translation; do not copy Duke/RR movement formulas. |
| SCRIPTLIB and OSD/CVAR | Reuse parser/registry/dispatch APIs. OSD currently couples registry and drawing to Build; separate those dependencies. Define one LameDuke settings catalog rather than copying RR's complete configuration schema. |
| AudioLib | Already the production effects/MIDI implementation. Extend shared device/configuration support and preserve logical game voice semantics; no new mixer or original DOS audio-library port is needed. |
| softsurface/glsurface | Reuse indexed framebuffer conversion/scaling or upload after dependency cleanup. GPU presentation of a software image is distinct from hardware world rendering and from true higher world resolution. |
| Menus | RR/Duke and Blood menus are game-specific systems, not a universal drop-in settings library. Reuse appropriate widgets, lists, controls and services; keep LameDuke definitions, callbacks, fonts and visual identity. Avoid importing Duke's menu/global graph or inventing a universal framework solely for this port. |
| Startup launcher | Reuse platform dialog infrastructure and useful layout/control code. RR's controller directly uses its game configuration and group scanner, so adapt it to the same content/settings/video models as LameDuke. |
| Mapster32/RRMapster32 | Reuse editor/platform/UI capabilities, but modern world-array assumptions require real adaptation. Establish v5 lossless editing feasibility before promising a small loader patch. |

## Foundational contracts missing from the original ordering

### Portable state, serialization and reference semantics

Windows x64 is not a compiler-flag change. Current code stores framebuffer/tile
addresses and CON references in `long`; actor cells mix numbers with script
references. Packed player state contains `char *music`. The trace exporter
assumes 32-bit pointers and raw historical extents. Windows LLP64 and Linux LP64
expose different mistakes.

Use fixed-width game values, typed host pointers, and explicit script/asset/world
references. Keep on-disk v5 records distinct from native pointer-bearing runtime
records; preserve original numeric widths and deterministic arithmetic. Share
the portable field/reference descriptions between trace export and saves where
appropriate without forcing both to have the same file format. Decode old DOS
captures into that semantic comparison model; never replace the raw evidence.

Native saves need explicit endianness, schema versions, bounded lengths and
indices, content identity and stable references. Rebuild device handles and
presentation caches after load. Load into validated state before replacing a
live session, and write through a temporary file with final replacement.
Continuation after load must preserve RNG, CON execution, animations, actor
links, clocks and any logical sound state that affects gameplay. Configuration
and physical device state are not saved gameplay state.

### One configuration and content model

CLI, CVARs, menus and launcher must read/write one typed settings owner with
defaults, validation and explicit application/restart behavior. Keep persisted
user choices separate from temporary launch overrides and effective runtime
state. Import historical settings once where useful; do not keep SETUP.DAT,
USERDEFS.TMP and a new config as competing live authorities. Project only needed
legacy fields into the game. High scores/progress belong to their own data.

Resolve content before CON compilation: asset discovery, ordered mounts,
mod/profile identity and CON/ART/map fingerprints. One level request represents
built-in episode/level or a user map, with the required content context. CLI,
menu, demos, saves, launcher and editor playtest consume that model. Replace
the current `--load-map` L1 filename alias at this layer; the browser comes later.
Content reload must invalidate references/caches consistently.

Choose normal user profile paths and an explicit portable mode. The current
build-tree user directory and blanket ban on writes beneath the data root do
not constitute a finished install/profile policy. Asset reads and permitted
user writes need distinct APIs and ownership, even in a portable installation.

### Modern input and replay

The old eight-byte demo command cannot represent arbitrary analog mouse pitch.
Keep its decoder and historical interpretation, and add a versioned native
command/replay format for modern controls. Both feed the same core through an
explicit adapter. Mouse aiming must not mutate unrecorded gameplay state through
a separate side channel. MACT already owns sensitivity variables; avoid an
accidental second multiplier.

Device polling and command consumption have separate rates. Sample commands at
the simulation boundary; define focus/menu/pause transitions and clear held
states on device loss. Retain LameDuke movement, turn and aiming semantics rather
than inheriting later Duke formulas. Multiplayer remains a separate future
project; the current network stubs do not become a supported protocol.

### Presentation and logical audio effects

Rendering is not passive today. `displayrooms` invokes wall/camera animation;
wall animation consumes RNG, sprite animation writes sprite flags and actor
cells, and visible tiles drive effects. Widescreen changes visibility even at
the same FPS. Therefore high resolution/widescreen cannot safely precede this
audit merely because interpolation comes later.

Separate authoritative effect progression from presentation and establish a
documented schedule consistent with the reference path. Extra draws and changed
viewports must not change gameplay/RNG. Keep the exact original demo schedule
as a permanent regression profile. Where historical effects fundamentally
depend on drawing, document and validate the chosen semantics; do not hide
differences with masks or make a second invisible legacy render the permanent
way to consume RNG. Presentation caches may still update lazily.

Audio also has gameplay observations: the presence of sound 32 affects a sector
effector's passenger movement. The existing main DOS differential corpus runs
without audio. Preserve and test the logical voice/priority/completion contract
before device restarts or unavailable devices can affect it. Host mixing and
MIDI sequencing must never drive the logical game clock. Extend the existing
adapter based on measured semantics rather than assuming audio is purely visual.

## Save compatibility in the other ports

These findings come from local source and git history, not from successful
fixture imports. Distinguish a DOS importer, an older native-format reader and
starting a new level using metadata from an incompatible save.

| Port | Current implementation and history | Consequence for LameDuke |
|---|---|---|
| NBlood | `loadsave.cpp` requires `NBSV`, BYTEVERSION (currently 109) and selected-INI CRC. It does not accept the original DOS marker. The early WIP loader used `DULB`, BloodVersion `0x115` and release 4, with unfinished fields. `3fea5a39f` replaced that legacy-layout path with the native marker/version in February 2019; it was not retained as an importer. Selected resource pointers are rebuilt from IDs or reallocated, rather than generically relocated. | Mature port integration does not imply original-save support. Rebuilding runtime resources from stable references is useful; its raw-structure stream is not our desired portable schema. |
| Rednukem (and its EDuke32 save framework) | `sv_loadheader` accepts `E32SAVEGAME`/`EDuke32SAVE`, checks native format/content versions and pointer size. `G_Util_PtrToIdx` explicitly notes incomplete 32/64 compatibility. The RR import already used that native framework. Recognizing an old EDuke32 marker is not DOS save support. Older compatibility work can extract episode/level/skill to start a new game; that is not resuming the saved world. | Reuse useful compression/I/O and descriptor ideas, not its game schema or pointer-width dependence. |
| PCExhumed | The active menu path reads `savgamea.sav`: 125 bytes of names, then raw current `GameStat` records containing player/checkpoint data, and starts the saved level. This is not a mid-level world snapshot. Its legacy-shaped record is not a verified DOS importer: `GameStat` still says “should be 75 bytes”, but embeds `Player`, which later acquired native aiming/interpolation fields (`c1392210d`, `c461fa9fb`), while loading uses current `sizeof`. Separate `save.cpp` EXSV/version-9999 snapshot work must not be mistaken for this active menu path. | A historical filename or packing comment is insufficient evidence of original-save compatibility. Freeze file schemas independently of runtime structs and verify actual fixtures. |

For LameDuke, do not keep the raw `saveplayer/loadplayer` implementation as a
second shipping save system. Its process pointers are unsafe even across x86
processes. Introduce the native schema first. Later, a read-only DOS importer
should decode explicit historical layouts, relocate only understood references,
validate companion board/content data, and produce canonical native state.
Unknown or unrecoverable references require a precise rejection, not guessing
addresses. Test load-and-continue against original saves before claiming support;
never overwrite the user's original files. This remains deferred, as agreed.

## Relevant integration history

The other ports offer precedents, not a universal order to copy:

* RR's large initial import (`314bde31b`, June 2019) already targeted modern
  Build; the immediate engine-demo quirk change (`292ca182c`) shows deliberate
  compatibility integration. LameDuke's earlier world ABI makes replacing its
  engine a materially different task.
* NBlood introduced Watcom-compatible random behavior early (`52a168e29`) and
  replaced a QAV sprite pointer with an index during x64 work (`cecb71796`).
  Shared host integration and historical semantics were separate concerns.
* VFS was extracted from cache1d in `f6c259284`/`76d1d4cdc` in October 2019.
  This supports extracting genuine shared services with existing APIs and
  consumers, rather than importing unrelated world code.
* Indexed software upscaling (`67d3b531e`, July 2018) preceded later presentation
  refinements. It is a useful permanent capability, distinct from increasing
  the software renderer's actual viewport.
* MACT sensitivity CVAR ownership moved into the common controls in
  `b51b55346`; input scaling evolved in `f7587bdaa`. Copying older per-game
  settings/input code wholesale would reproduce duplication and assumptions
  that shared infrastructure has already changed.

## Revised milestones and acceptance gates

Each cutover removes its superseded production path in the same milestone.
Keep regression profiles and supported project backend choices; do not keep
automatic private fallbacks when a new shared service fails.

| Milestone | Deliverable | Acceptance criteria |
|---|---|---|
| **0. Integration contracts and portable regression state** | Fix runtime ownership, service dependency graph, fixed-width/reference types, settings/content models and canonical trace schema. Define native save and command versions. | Existing raw DOS evidence remains readable; old and canonical exports agree semantically on the corpus; no expanded masks. Document target-owned globals and shared initialization/shutdown order. No requirement to finish every serializer before starting the host work. |
| **1. Shared runtime/build and x64 foundation** | Integrate through Common/GNU components; shared window/event/time/indexed presentation; application-owned heap/logging; replace address-in-long storage. | Windows x64 builds and runs all 29 maps and 83 recordings with the existing classifications; x86/x64 semantic traces agree. Early Linux LP64 build/portability checks, followed by a headless replay smoke check when runtime is available. Existing affected port consumers compile/link; exercise representative shared-service paths. Retire private product recipe, DIB/event loop and duplicate pacing ownership. |
| **2. Filesystem, settings, content and native saves** | Production shared VFS, profile/write paths, single settings owner, content discovery/mounts, unified level request, portable save/load. | Loose/archive reads preserve bytes and documented precedence; profile and portable installs write only intended files; CLI/config/CVAR agree after restart. Built-in and explicit user maps use one loading route. Save in one process, load in another, then compare continued commands/state, including active CON/animations; reject wrong content, truncated and unsupported saves cleanly. Eliminate L1 alias, CRT asset resolver and raw native save path. |
| **3. Shared controls and usable settings UI** | MACT actions/bindings, mouse aim/sensitivity, joystick/gamepad, native replay commands. A small set of final menu definitions edits the real settings model. | Rebinding persists; focus/menu/hotplug transitions leave no stuck actions; native recorded controls replay deterministically. Original DMO semantics and corpus remain unchanged. Remove bootstrap key/mouse polling from production ownership; retain original-menu behavior where still intentionally used. |
| **4. Device services and complete frontends** | Audio/video mode enumeration and reconfiguration; fullscreen and aspect-correct classic presentation; LameDuke settings menus, startup launcher and map/mod browser on common models. | Launcher and menus select the same effective content/options; discovery works when the executable is placed with original assets; cancellation and device recreation are recoverable. Audio restart preserves logical sound behavior and timing. No parallel launcher configuration or level-loader path. Higher physical output resolution here may still present the classic logical framebuffer. |
| **5a. Render-effects boundary** | Move every simulation-affecting render operation (wall/lava/camera animation, render-time RNG draws, actor-cell and sprite-flag writes, tile-use feed, render-time sound requests, clock freezes) behind one deterministic logical-frame event, separated from presentation. Inventory in [RENDER_EFFECTS.md](RENDER_EFFECTS.md). | Under the original reference schedule, extracted events reproduce the pre-extraction state at every simulation return; all 83 classifications and schedules unchanged; no new masks. |
| **5b. Resolution- and framerate-independent gameplay** | Logical visibility/tile-use decoupled from the output viewport and cache residency; native command schedule with a fixed effect event per update; logical audio completion independent of devices. | Same commands give identical canonical state/RNG with zero, one, repeated or skipped draws and at several resolutions/aspects; original DMO profile retains its recorded schedule. Document any unavoidable semantic decision with raw evidence. |
| **5c. Modern software renderer** | Dynamic target size/pitch/row lookup, true higher resolutions, widescreen with calibrated Hor+ FOV, HUD/UI scaling and correct aspect, reusing shared projection/aspect, HUD-anchoring and presentation code. | Classic 320x200 output matches the pre-change reference; water ripples (tile 49), the tile-572 reflection, mirrors/camera tiles and heightmaps keep their authored look at every resolution; no fixed-320 indexing outside an explicit classic profile. |
| **6. Interpolation and independent presentation** | **Done.** Both renderers interpolate 3D snapshots over the fixed 30 Hz simulation. Play uses independent frame pacing. Menus and 2D pages retain fixed cadence. | The moving-sector and actor probe verifies intermediate poses, and the module gate verifies gameplay and replay schedules. See [VALIDATION.md](VALIDATION.md). |
| **7. Adapted Polymost** | Modern hardware renderer in the NBlood/Rednukem/EDuke32 philosophy: shared `polymost.cpp` adapted in place through a narrow v5 input seam, fed only by presentation snapshots. Palette emulation, optional smooth shading, filtering/anisotropy, fog, high resolution/widescreen/FOV, interpolation and texture replacement. See [POLYMOST_PLAN.md](POLYMOST_PLAN.md) (checkpoints CP1–CP6; raynorpat/lameduke used as a technical reference). | Recognizable, faithful art, geometry and LameDuke effects (water rings, water reflection, mirror/camera screens, heightmaps, skies). Pixel equality with software is not required; the software renderer stays the exact reference. Canonical traces and schedules identical with software, Polymost or no presentation; renderer switching and GL recreation recover; other ports keep building. |
| **Editor track: LameMapster32** | Feasibility work after milestone 0; implementation after portable v5 world/I/O/content services are stable. Can run beside milestones 3–7. | Lossless no-edit v5 round trips, preservation of unknown fields and both neighbor pairs, valid edited topology, historical heightmap/effect support and playtest through the same content/level request. Do not silently convert to v7. Basic editing is not gated on Polymost. |

Milestones 1 and 2 may overlap after ownership/type contracts settle. Launcher
and browser views can be developed as soon as milestone 2's models and the
relevant mode/device services exist; they need not wait for every milestone 3
control. Milestone 5's effect audit should start early, but its renderer changes
remain gated on the deterministic boundary. This is a dependency order, not a
requirement to assign separate teams or maintain half-integrated backends.

### Standalone plan sequencing (2026-11-30)

This records the sequence before the shared-engine migration below.

1. **Finish the portable foundation first:** canonical state export and the
   full Windows x64 game, with x86/x64 semantic equivalence across the full
   recorded corpus. No renderer behavior changes are introduced before this.
   *Completed 2026-11-30* (see the canonical/x64 section of
   [VALIDATION.md](VALIDATION.md)). 5a (render-effects boundary) and 5b
   (presentation-independent gameplay: logical visibility, split frame,
   logical audio) and 5c (modern software renderer: native resolution,
   Hor+ widescreen/FOV, anchored UI) are also complete. Next are milestone
   6 (interpolation and independent framerates) and Polymost CP1 (see
   [POLYMOST_PLAN.md](POLYMOST_PLAN.md)).
2. **Then the rendering progression, in this order:** 5a separate
   simulation-affecting render operations from presentation; 5b
   resolution- and framerate-independent gameplay; 5c modern software
   renderer (native higher resolutions, widescreen, FOV); 6 interpolation
   and independent presentation framerates; 7 Polymost adapted to
   LameDuke's historical world semantics.
3. **Renderer work does not wait for frontends.** Settings menus, launcher,
   user-map browsing and modern input (milestones 2–4) proceed in parallel
   once their own foundations (settings/content models, VFS, MACT) are
   ready.

The software renderer is the exact visual reference. Polymost is a modern
hardware renderer comparable to the other NBlood-based ports, not an
emulation of the software rasterizer.

Throughout, preserve the original visual characteristics: water ripples and
the fake water reflection, mirrors and camera tiles, heightmaps, palette and
shade behavior. Changes to them are opt-in presentation choices backed by
reference captures. Reuse NBlood/EDuke32 rendering infrastructure (projection
and aspect math, HUD anchoring, softsurface/glsurface presentation,
Polymost's GL/texture/palette services) through narrow adapters over the v5
world. Do not create parallel renderer, platform or world systems.

## Shared-engine migration (approved 2026-11-30)

LameDuke becomes a regular NBlood game module, like Blood, Redneck Rampage
and PowerSlave. It runs on the shared engine with `ENGINE_19941230` and on
the shared frontend. The spike proved the approach: the module matches the
standalone oracle exactly on all 83 recordings (see
[VALIDATION.md](VALIDATION.md)).

The standalone reconstructed engine, renderer and platform layer become a
validation oracle and leave the production executable. Accuracy follows
the existing ports:

* gameplay, mechanics, CON, level semantics and demo determinism are
  preserved exactly;
* the visual identity and the distinctive effects are preserved;
* pixel-exact rendering is not required.

Migration checkpoints, each gated on 83/83 canonical equality with the
oracle:

1. **Promote the module.** *Done (2026-11-30).* `lameduke` builds
   `lameduke32.exe` from `source/lameduke/src` on the shared engine. The
   reconstructed standalone lives in `tools/lameduke/oracle` as the
   validation-only `lameduke-reference` target. The module matches it on
   83/83 recordings in x64 and x86 (NOASM), debug and release.
2. **Interactive game on the shared frontend.** *Done (2026-11-30):* the
   original attract/menus/level flow, MACT keyboard, mouse and controller
   input, the startwin launcher, OSD/CVARs and `lameduke32.cfg`, AudioLib
   sound and music, and native `.lds` saves, all on the shared frontend in
   both renderers. Headless replay still matches the reference on 83/83.
   Physical-gamepad play and natural level completion are not yet covered by
   the scripted tests. The original scope was:
   * the game loop and MACT input (bindings, mouse, controllers);
   * OSD/CVARs and cfg, startwin and the launcher;
   * AudioLib device playback;
   * saves following NBlood conventions;
   * LameDuke's original menus, drawn by game code.
3. **Presentation hooks.** *Done (2026-11-30).* Shared Classic and
   Polymost draw the 1994 effects through mode-gated hooks:
   * the tile-572 water reflection, as intended (R13);
   * the dynamic tile-49 lava upload;
   * tile-570/1408 camera targets;
   * heightmaps (voxel-model geometry in Polymost) and the 1994 parallax types;
   * per-view sprite appearance.

   The provenance audit compared module functions with their reconstruction
   counterparts and identified which paths recorded commands reach. Startup,
   live input, transitions and visible rasterization needed their own coverage.
   The accuracy layers now include exact ordered Classic presentation,
   Polymost appearance by draw identity, a calibrated Classic framebuffer
   regression gate and a tick-exact native live differential with DOS
   milestone observations. See [VALIDATION.md](VALIDATION.md).

   Live gameplay uses Rednukem-style fixed-tic pacing. Debug starts off and
   is opt-in. The shared frontend follows the other ports' conventions,
   including the PCExhumed launcher and initial video defaults.

4. **Interpolation and decoupled rendering.** *Done.* Shared frame pacing
   presents live 3D independently of the four-tic simulation. Interpolation
   covers player view, planes, wall coordinates and sprites. Mouse aiming
   updates the local view between commands. Menus and 2D pages use fixed
   pacing, including the menu over the attract demo.
5. **Port-style menus.** *Done.* The Duke3D/Rednukem framework uses
   LameDuke's page art and fonts with these features:
   * video, sound, mouse and controller options, both keyboard layouts and
     a persistent two-column binding editor;
   * a full-window pointer and a VFS browser that starts user maps through
     the regular New Game flow;
   * thumbnail-free native `.lds` slot lists with episode, level and time.
     The menu and console use the same zero-based slot numbers and filenames;
   * native demo recording from the fixed-update command stream.
6. **LameMapster32.** In progress on the editor track above.
7. **DEF and texture replacement.** *Done.* The game mounts packs and
     loads the shared DEF format, including Polymost replacement assets.
     See [DEF files and replacement packs](../../README.md#def-files-and-replacement-packs).
8. **Retire the standalone tree.** *Done (2026-12-01).* The user chose to
   keep the reconstruction in this repository as a test-only oracle. All
   93 files moved to [`tools/lameduke/oracle`](../../tools/lameduke/oracle)
   through `git mv`. The opt-in `lameduke-reference` test target supplies
   headless replay and exports, map checks, and explicit live test entry.
   The production module owns the shared v5 wire definitions. Product,
   default and distribution builds use the shared-engine module.
9. **Linux.** *Done (2026-12-01).* Native Linux builds of `lameduke32` and
   `lamemapster32` (GCC 15.2, SDL2, no-startwin path) under WSL2 Ubuntu.
   The shared SDL window icon is now linked on every SDL platform, as in the
   other ports. Validation against the Windows build of the same revision:
   83/83 LDC0001 canonical traces and schedules byte-identical, 8/8 Classic
   LDP presentation traces byte-identical, 2/2 v4 and 29/29 v5 map round
   trips plus the extras and guard fixtures with the Linux editor, a
   headless presentation export, and windowed Classic and Polymost smoke
   runs under WSLg. See the
   [repeatable Linux checks](../../tools/lameduke/README.md#linux-validation-from-windows).

### Historical engine compatibility (non-blocking, requested 2026-12-01)

These items extend the shared engine and editor beyond what the December 1994
prototype could do. They follow NBlood's existing architecture and run beside
the migration without gating it.

1. **Native Build v4 maps.** LameDuke ships `L9.MAP` and `M8.MAP` in the v4
   board format. The original executable rejects them: its loader accepts only
   v5 and level entry ends with "Board not found." (confirmed against the
   original `D3D.EXE` in the reconstruction's behavioural runs, and in
   [the oracle's level entry](../../tools/lameduke/oracle/game/premap.c#L1023-L1027)). Supporting them is an improvement over
   the prototype.
   * Extend the shared loader next to `engineLoadBoardV5V6`. No separate loader
     and no external conversion step. Map the v4 records into the shared
     structures with the same historical-field preservation the v5 path uses.
   * References: Ken Silverman's CONVMAP5/BACKMAP5 sources, raynorpat's convmap4,
     and the reconstruction's engine sources.
   * LameMapster32: lossless load and save of v4 and v5 boards, preserving
     historical fields. A save keeps the board's version unless the user asks to
     convert.
   * Playability: investigate whether L9 and M8 need game-side compatibility for
     tags, sector effectors, actor tiles or CON names that changed between the
     v4-era content and the December 1994 GAME.CON. Document the findings. Any
     adjustment stays a gated compatibility rule, not a change to v5 behaviour.
   * Validation: round-trip both v4 maps byte-identically; load them in the game
     and editor; the 83 recordings and v5 round trips stay unchanged.
2. **Historical heightmaps in LameMapster32.** No shipped map uses heightmaps.
   The 1994 engine draws them through grouvline/groudraw, and the shared engine
   now has that path under `ENGINE_19941230` (classic) plus the heightfield voxel
   path (Polymost).
   * Rendering lives in the shared Build engine, so LameDuke32 and LameMapster32
     both use it.
   * Editor support in the existing Mapster32 architecture: enable a heightmap
     surface, choose the heightmap ART tile independently of the surface texture,
     edit the related sector properties and preview the result in 3D. The editor
     lane added a first version of tile selection and preview.
   * Keep historical heightmaps (v4/v5/early v6) distinct from planar slopes (late
     v6/v7). In an earlier compatibility mode, `heinum` is never read or edited as
     a slope parameter.
   * References: Ken's historical engine sources, our matching reconstruction and
     raynorpat's implementation.
   * Validation: real heightmap test maps checked against the original DOS
     executable, the reference build and both shared renderers. Done 2026-12-01:
     `tools/lameduke/fixtures/heightmap`, `run_checkpoint.py --heightmap-check`.
   * Historical editor behaviour, from Ken's own archive
     (`lameduke_recon/external/x/kenbuild-20241213/kenbuild-related-archives-20241213`):
     - `buildold_12_30_94/BUILD.TXT`, the editor of LameDuke's date, documents
       it. In 3D mode **G** toggles "Groudraw (floor with height mapping)" on
       the floor (`floorstat ^= 2`). **Alt-V** is "Height selection", the
       tile picker like **V** but writing the groudraw height map tile into
       `floorheinum`. **E** un-expands floor and ceiling tiles. The 2D sector
       info shows `heinum` as "Bump-map number". Before 1994-08, **H** selected
       the height tile; Ken moved it to Alt-V when H became the hitscan bit.
     - `BUIL0422/BUILD.C` and `buil1995/BUILD.C` show the implementation (H/G
       handlers and the "Bump-map number" display).
     - The same snapshot ships `BUILD.EXE`, which can run in the DOS emulator as
       a behavioural reference, and Ken's v4 boards (KLAB, NUKELAND, SUBWAY
       and others). Those are a v4 corpus and may contain authored groudraw
       sectors.
     - Ken's later `BUILD2.TXT` (1995) records that slopes reused "the useless
       groudraw fields" `ceilingheinum`/`floorheinum` as signed slope values.
       That is the boundary between heightmap and slope semantics.
     - LameMapster32 mapping: in early compatibility mode, bind G and Alt-V as
       Ken did where Mapster32 keys don't conflict. Otherwise use the nearest
       Mapster32 convention and document it. Label `heinum` as the
       bump/height-map tile in the sector UI. Extend the existing F7 sector
       dialog rows the editor lane added, instead of a new panel.
   * v4 references in the same archive: `CONVMAP4.C` and `CONVMAP5.C` in
     `buil1995/` and `BUILDBAK/` (Ken's v3→v4 and v4→v5 converters), with
     `CONVMAP0-3.C` in `BUIL0422/`.

The earlier milestone plan for the standalone engine (5c follow-ups,
POLYMOST_PLAN's adapter seam) is superseded where it assumed a separate
engine. Polymost comes from the shared renderer directly, with the
LameDuke effect hooks above.

## Engineering philosophy (2026-11-30)

LameDuke is developed as a fourth officially supported game in NBlood,
alongside Blood, Redneck Rampage and PowerSlave. It is not an independent
port that happens to live in the repository. The guiding question for
every change is how an NBlood maintainer would implement it as an
upstream contribution.

Before implementing any functionality:

1. Investigate how the existing ports implement it.
2. Prefer extending or generalizing that implementation over a parallel
   one. Even where a component is coupled to the modern Build engine,
   first consider whether a small change to its interfaces, data access or
   initialization lets LameDuke use it directly.
3. Follow the repository's conventions, component boundaries, APIs and
   configuration mechanisms: CVARs, cfg files, OSD, MACT, DEF and VFS.
4. Add LameDuke-specific code only where game or engine semantics
   genuinely differ: the historical v5 engine, the classic reference
   renderer, CON and gameplay. Reuse compatible algorithms and
   infrastructure even there.

Avoid both duplication and overengineering. Do not create a new framework
just to make something shareable when a straightforward modification
suffices, and keep LameDuke-specific assumptions out of generic
components.

The aims are easy merges from upstream NBlood, picking up its future
fixes and features, consistency with its conventions, and a realistic
path to upstream integration. Validation of shared changes is
proportionate to their scope and risk: build the affected ports, and
smoke-test only where shared behavior changes.

Many modern features should come almost for free once LameDuke is
integrated at the right level. The launcher, video settings, fullscreen,
renderer and texture infrastructure, console, CVARs, input bindings and
controller support are mature in NBlood and Rednukem. The work is to add
LameDuke support to these systems, not to implement equivalents.

Integrating one shared component should unlock several of these
capabilities with minimal LameDuke-specific code. If a standard feature
needs substantial new code, first check whether we are integrating at the
right architectural level. For the frontend, the preferred level is for
LameDuke's Build-derived v5 engine to expose the classic engine surface
that `sdlayer`/`baselayer`, OSD, MACT, menus, startwin and `glsurface`
already consume. Changing those components comes second. Engineering
effort should go mainly to what makes LameDuke genuinely different.

Existing LameDuke code to retire gradually in favor of the shared
implementation, subject to the reuse audit:

| LameDuke code | Shared destination |
|---|---|
| `platform/shared_sdl.cpp` private video/window adapter | `sdlayer.cpp`/`baselayer.cpp` video modes, fullscreen and Alt+Enter, DPI, vsync and `glsurface` presentation |
| `platform/runtime.cpp` startup and console sink | Shared startup, logging and shutdown lifecycle |
| CLI-only options (`--resolution`, `--fov`, `--sound`, presentation switches) | CVARs with cfg persistence and OSD; the CLI stays as overrides |
| Packed legacy settings (SETUP.DAT/USERDEFS.TMP as live authorities) | Shared CVAR/SCRIPTLIB configuration |
| Bootstrap key/mouse polling | MACT actions and bindings |
| `paths_win32.c` CRT resolver | Shared VFS and group mounting |
| Native save container and I/O | Re-evaluate against the existing ports' savegame conventions and helpers; keep the portable v5 schema |
| Crash report and screenshot code in `platform/main.c` and the engine | Existing shared handlers where compatible |

## Existing debt and what stays

The private product build graph, monolithic Win32 window host, duplicate host
counter sampling and audio-owned shared lifetime are retired. Remove filename
aliases, raw pointer-based saves, legacy settings persistence and fixed-buffer
assumptions at their respective cutovers. Convert
successful service pilots into ordinary component/integration checks; keep their
receipts and use Python to orchestrate validation, not as a second product build.

Keep the historical world/CON/collision/raster semantics, explicit deterministic
original quirks and documented UB policies. Keep the AudioLib semantic adapter,
LameDuke action mapping, original DMO decoder, native v5/editor adaptation and
LameDuke menu/save definitions. Those encode actual differences; forcing them
into Duke/RR implementations would be more complicated and less maintainable.

No further user preference is blocking this proposal. Backend extraction,
serialization details and model APIs are implementation decisions to prove with
small real-library changes. Original-save import and multiplayer remain deferred;
neither justifies delaying the shared runtime or duplicating a temporary system.

## Source anchors

* Build/runtime: `GNUmakefile` (LameDuke dispatch, getdeps, engine/MACT/AudioLib/RR
  components), `Common.mak` (backend defaults), `tools/build_lameduke.py`,
  `tools/lameduke/oracle/platform/{main.c,paths_win32.c,shared_sdl.cpp,shared_audio.cpp}`,
  `source/build/src/{sdl2host.cpp,sdl2keymap.cpp,softsurface.cpp,timer_counter.cpp}`.
* Oracle state under `tools/lameduke/oracle`: `include/ld_platform.h`, `engine/build.h`,
  `game/{records.h,gamedef.c,game.c}`, `validation.c`.
* Input/presentation: `tools/lameduke/oracle/game/{player.c,game.c,sector.c}`,
  `source/mact/src/control.cpp`, `source/build/src/{timer.cpp,osd.cpp,softsurface.cpp,glsurface.cpp}`.
* Frontends: `source/rr/src/{config.cpp,startwin.game.cpp,game.cpp,menus.cpp}`,
  `source/duke3d/src/menus.cpp`, `source/mact/src/scriplib.cpp`.
* Saves: `source/blood/src/{loadsave.cpp,common_game.h,seq.cpp,eventq.cpp}`,
  `source/rr/src/{savegame.cpp,savegame.h}`,
  `source/exhumed/src/{menu.cpp,menu.h,player.h,save.cpp,exhumed.cpp}`.
* Existing validation and audio limits: [VALIDATION.md](VALIDATION.md),
  [UNDEFINED_BEHAVIOR.md](UNDEFINED_BEHAVIOR.md), [AUDIO.md](AUDIO.md).
