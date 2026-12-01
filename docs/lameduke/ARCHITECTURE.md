# LameDuke32 bootstrap

LameDuke32 is a separate native game target in the NBlood tree. Its authority is
the local `lameduke_recon` reconstruction of the December 30, 1994 executable.
That repository and its assets are read-only inputs to this project.

The [modernization architecture review](MODERNIZATION_ROADMAP.md) proposes the
next integration milestones and acceptance gates. It records Windows x64 first,
early Linux portability checks, and a portable native save format with original
DOS import deferred. The production x64 module lives in
[`source/lameduke/src`](../../source/lameduke/src) and uses the shared Build
engine and frontend. The bootstrap details below describe the reconstruction
retained for validation.

## Reconstructed test oracle

* `tools/lameduke/oracle/game` contains the reconstructed game, GLOBAL storage, CON
  compiler/interpreter, menus, movement and actor logic. Changes are native
  integration and explicit compatibility fixes, not gameplay improvements.
* `tools/lameduke/oracle/engine` contains the historical Build world, renderer,
  collision, v5 reader and tile cache. Modern Build's v7 records and collision
  functions are never substituted. Both v5 wall-neighbor pairs survive.
* The oracle's `include/pragmas.h` and `engine/primitives.c` replace the
  Watcom register intrinsics and `A.ASM` raster kernels with C equivalents.
* `tools/lameduke/oracle/platform` translates historical framebuffer, palette, input
  and audio semantics to shared SDL2/AudioLib services and application lifetime.
  Its test asset overlays use the Windows path resolver. No DOS
  emulator or original executable is linked into the native executable.
* `tools/lameduke/oracle/validation.c` exports lossless simulation-return extents.
  `tools/lameduke` reads the reconstruction's existing DOS captures, uses its
  semantic field descriptions, and reports the first differing step/field.

Rednukem's separate game/source/resource target is the integration model.
`make lameduke-reference` uses GNUmakefile/Common.mak and the normal component
rules through an opt-in test target.
The common graph separates `host` services and startup-message formatting from
the modern `engine`. The explicit LameDuke world dependency selects its own
historical engine; no modern world/renderer objects are linked. Existing ports
consume the extracted services too. `tools/build_lameduke.py` invokes that graph
and orchestrates regression harnesses. The v5 wire fields and presentation
writer live in `source/lameduke/src` and are included by the oracle.

Historical C compilation alone receives the original header/ABI macros.
Historical world records now have one fixed-width definition in `ld_world.h`,
shared by engine/game and the explicit v5 wire codec. Production board I/O uses
that codec; the duplicate declarations and raw-struct reader/writer are removed.
See [PORTABLE_STATE.md](PORTABLE_STATE.md) for the completed boundary and the
remaining CON/actor reference requirements before canonical export and x64.
The CON compiler now owns explicit emission metadata for scalar/reference/
address-expression words; all compiler stores and copies update it. This
semantic view leaves original values and the interpreter intact, with no
address-range inference or alternative VM. The complete canonical snapshot
exporter remains pending.
Actor definition entries, the actor being compiled and the interpreter
program counter now store nullable script IDs. State calls save a return
index. Branches consume the existing compiler provenance and reject a scalar
operand even if its bits match a script address. Raw validation still projects
the original addresses for comparison.
Compiler write positions and branch fixups use the same checked IDs.
Label scratch stores fixed-width scalars or script IDs and emits address
words only at the current bytecode boundary. It retains the historical cache
allocation size and order.
Actor scratch stores/copies/updates now maintain explicit identity too, with
known references checked during raw validation. Bytecode words and actor
cells are fixed-width historical values (references at the original script
base) whose identity is the provenance tag; dereferences use tags only.
Native save v1 replaces the raw save dump; there is no second VM.
Animation targets now use explicit world kind, record index and field identity,
with fixed-width goals/velocities. The production pointer list and pointer-taking
animation API are removed. The raw LDV observer alone projects identities back
to historical pointer words, including inactive slots; it never drives gameplay.
The documented `wall[-1]` tail view has an explicit identity and codec-backed
access rather than an arbitrary pointer fallback. This LameDuke world contract
does not import modern Build records or change shared host services.
Music selection uses fixed-width table IDs and chat uses an explicit source
ID for the mutable typing buffer. Playback borrows a filename only for the
call into the existing audio path. The raw observer projects the original
pointer words for both fields.
Native C++ bridges and shared components retain their own headers. Debug/release
and target-bitness profiles have separate object and executable directories;
the selected validated product is published as `lameduke32.exe`. A stable
configuration manifest invalidates objects when commands, compilers, component
membership or build rules change; normal dependency files track headers.
Build receipts include commands, source/header/object hashes and product hashes.
Their component membership now comes directly from the computed dependency
graph, including transitive dependencies; there is no second fixed inventory.
Both C and C++ commands are captured through the common compilation rules.
Role-component command exports now use the same parent as those recipes,
correcting the earlier generic defaults reported for `lameduke_game`. Tests
consume that historical C command directly; compilation itself was unchanged.

The Win32 DIB/event/input backend is removed. `sdl2host.cpp` owns the SDL2 window,
video-subsystem reference, mode changes, focus/capture lifecycle, event polling
and software presentation. `sdl2keymap.cpp` owns the existing SDL2 scan-code map.
The modern `sdlayer.cpp` consumes these same operations while retaining its
modern-world, GL, ImGui and input-policy responsibilities. LameDuke does not
link that frontend or fabricate its world globals. The separate shared native
Windows frontend and `winmouse.c` remain supported for existing ports; they
are not alternative LameDuke production backends.

`platform/shared_sdl.cpp` maps the game's DAC palette, stable framebuffer,
keystatus and relative deltas onto those services. Focus loss/minimization,
close and capture failures reset historical held-key/button/menu latches.
The shared capture API lets existing ports explicitly resume capture after
cancelling a close request. Event pumping delivers audio callbacks and game
clock pulses on the owner thread; SDL never owns historical simulation time.
The logical 320x200 and historical map-view modes remain unchanged. Resizing
the physical window scales that framebuffer, without adding renderer features.

Shared `softsurface.cpp` no longer imports modern world/pragmas headers. It
keeps a stable indexed source buffer, independently resizes its output lookup,
and supports down/upscaling and true 15/16/24/32-bit destination pitch. This also
fixes the old zero-origin sampling, downscale underflow and packed-24bpp bugs.
The SDL presenter refreshes the actual window surface and RGB masks each draw.
Effects now use AudioLib's SDL PCM selection; Windows MIDI and the historical
four-voice semantic adapter remain. No private host or audio fallback survives.

Remaining bootstrap debt is explicit: `paths_win32.c` and CRT asset macros,
legacy settings/save persistence, Windows audio-owner bookkeeping and CLI
crash handling, and pointer-bearing historical records. `ld_host.h` is a native
C boundary without DOS macros or hardware declarations; those declarations
remain only in the historical compatibility header. Polymost and editor work
remain outside this cutover. See the roadmap's retirement register.

## Nativisation sequence

The five extended-recording differences in the root README are original
undefined behavior: unwritten crane movement arguments, missed-pistol wall outputs,
and invalid-start tracer outputs. Their native rules are documented in
[UNDEFINED_BEHAVIOR.md](UNDEFINED_BEHAVIOR.md). Deterministic original bugs and
quirks remain; incidental stack/register contents and invalid addresses do not
become gameplay contracts. Raw DOS comparisons retain every difference, and
native debug/optimized traces are checked separately for deterministic state.
The gameplay milestone requires explained differences and no known genuine
porting error in the validated corpus, rather than byte equality with one
executable's undefined memory contents.

The next integration follows Rednukem/NBlood's component and service boundaries.
Shared build, platform, input, timing, filesystem and audio services should
replace the bootstrap backend incrementally. Launcher, user-map browser and
other native UI features belong to that integration, rather than additional
standalone Win32 implementations. Their shared code currently depends on
modern engine/game globals, so each dependency boundary must be established
before linking it into the historical target. The next component boundary tested was
shared `vfs.cpp`: its search paths, read/seek and listing APIs can be isolated
from the modern tile cache and renderer. Keep user writes on an explicit
writable overlay and preserve original asset bytes. An isolated real-library
check comes before switching production asset access or introducing launcher
and user-map UI.

The original v5 world, collision, CON and gameplay remain authoritative. DOS
machine details are represented explicitly where they affect those semantics;
proven cosmetic accidents can use documented native behavior. Raw strict
comparison remains available alongside the narrowly defined cosmetic policy.

Renderer settings, real higher-resolution rendering and widescreen follow a
stable shared-platform/gameplay baseline. Higher frame rates and interpolation
follow separation of simulation-affecting render operations from presentation.
Wall/camera animation, quote counters and renderer RNG use must be accounted
for before adding extra frames. Polymost still needs an adaptation to the
historical geometry and heightmaps. None of these stages substitutes modern
Build's world or gameplay for LameDuke's.

### Shared-code boundaries checked

| Existing component | Integration constraint |
|---|---|
| RR/NBlood build graph | The shared graph now supports an explicit world dependency and separate host/startup-output components. LameDuke selects only its historical world; modern targets retain their normal engine dependency. |
| `baselayer.cpp`, `winlayer.cpp`, `rawinput.cpp`, `timer.cpp`, `sdlayer.cpp` | Modern frontend policies stay separate. `timer_counter.cpp`, `sdl2host.cpp`, `sdl2keymap.cpp` and `softsurface.cpp` provide shared counter/window/event/capture/presentation services without modern-world/OSD objects. Modern `ClockTicks totalclock` remains distinct from historical simulation clocks. Shared `winmouse.c` remains the native Windows frontend's service. |
| `audiolib` | The production adapter links shared VOC/MIDI and real host services. Legacy symbols are prefixed, loaded-data lengths explicit, and callbacks delivered on the game thread. Four-voice ordering/identity stays historical. Optional SF2 can be omitted without changing card indices; native driver selection is separate from game clocks. |
| `mact`, RR/Duke input code | They depend on modern baselayer/game state. Reuse follows the platform boundary; game input formulas and recorded input records stay historical. |
| `startwin.game.cpp`, modern menu file browsers | These depend on each game's configuration, GRP/VFS scanning and menu types. Launcher and user-map UI follow those native service integrations. |

Shared-code integration builds real shared components and their host
dependencies in isolation, then connects them through historical API adapters
and reruns the gameplay baseline. The raw mouse service is the first such
component. AudioLib now has its production signature and ownership adapter too. Production adapters provide real host services;
test stubs must not become platform implementations. No shared modern world or
collision objects are needed for this step.

### Shared host time and historical pulse delivery

`timer_counter.h` exposes the existing performance-counter implementations as
a small C ABI, independent of modern Build's world, clock object and OSD.
The modern timer retains its logical clock/fraction/callback implementation and
`sys_timer` CVAR, applying its selection through the shared counter service.
Both modern frontends propagate timer initialization failure. Modern timer
shutdown now clears callbacks and releases its counter subsystem ownership;
reinitialization reacquires it without registering another CVAR.

LameDuke initializes/releases that same service at application scope. Its
production code contains no QPC sampling implementation. Historical pulse
delivery lives in `game/ld_clock.c`, using the shared counter/frequency, and the
prototype libc RNG lives in `game/ld_random.c`. Both are game semantics rather
than OS backend responsibilities. The controlled DOS pulse schedule remains
unchanged. The private Win32 window/events/presentation and file resolver remain
pending retirement; this counter cutover does not claim they are integrated.

The shared counter retains SDL2/QPC/RDTSC selection and the existing 100 ms TSC
sampling/overhead adjustment. Its calibration reference uses a standard host
monotonic clock to avoid importing ENet or Build clock state. SDL initialization
failure returns an error; it does not activate a private replacement backend.
Initialization is idempotent and owns one SDL timer-subsystem reference.

### Shared mouse boundary

`winmouse.h` exposes a C interface with caller-owned state and no Build world,
clock, OSD or menu globals. The service owns foreground Raw Input registration,
balanced cursor hiding/restoration, capture requests, focus/suspension and
recentering. Modern `rawinput.cpp` keeps its keyboard, callbacks and game input
state; LameDuke's Win32 adapter supplies the historical signed-short motion and
left/right held-button mask. Both consumers use the same hardware service.

LameDuke requests capture for its game and original relative-motion menus.
Focus loss, minimization, window moving/sizing, the system menu and shutdown
release it. Nested window suspensions cannot prematurely reacquire capture.
Losing capture clears motion, buttons and the game's delayed menu-click latches,
preventing a held button from becoming a selection after focus returns.
Focused menus retain their original cursor sprite, sensitivity and release-click
timing. Original turn/forward formulas remain unchanged; mouse fire bindings,
wheel actions and absolute-device movement are not added by this integration.

The opt-in historical build hashes and compiles this one shared C source without
force-including historical ABI macros into it. The modern Windows build includes
the same source; other render backends leave it out. Tests use controlled host
calls to exercise cursor lifecycle without moving the user's desktop pointer.

### Shared AudioLib

`tools/lameduke/probe_audiolib.py` builds the real shared AudioLib and its host
dependencies without modern world, renderer or game objects. The host services
are the existing allocator, logging, mutex, division/fixed-point support and
task runtime. The task implementation is now in `async_support.cpp`, separate
from `baselayer.cpp`; Windows error formatting is in `winerror.cpp`, separate
from window/focus initialization. Division tables are in `divsupport.cpp`,
separate from the modern buffer primitives. The original APIs and default modern source
lists are retained, including Windows and Apple project files.

AudioLib's OSD cvar registration lives in `fx_cvars.cpp`, so a static runtime
link does not require an OSD implementation. The pilot omits optional SF2 and
compressed codecs; normal ports retain their default capabilities. The
`AUDIOLIB_NO_SF2` build option preserves the SF2 card slot as unsupported
instead of renumbering other devices. SF2/VFS support can follow the native
filesystem boundary.

The default probe only builds, links and launches without opening devices.
Its explicit `--exercise --assets DIR` check uses a hidden host window and
sized original VOC/MIDI buffers to test real DirectSound/MME playback,
callbacks, pause/continue, stop and shutdown. The allocator and division tables
must be initialized before AudioLib, and destroyed after it. Logs, hashes and
runtime results are under `obj/lameduke/shared-audio/pilot`. The real-device
check passed with `SCUBA.VOC`, `SHOOTING.VOC` and `E2M1.MID`, including voice
stop and natural-completion callbacks, MIDI pause/continue/stop, and shutdown.

The moved host/runtime translation units and the default SF2-enabled FX/cvar/
driver units compile independently for Windows x86 and x64. The compile
receipt is `obj/lameduke/shared-audio/modern-compile-check/receipt.json`.
Windows XML project files and both affected Apple source phases include the
new units. These checks do not certify a full modern-port runtime.

The production game now links those same services through `shared_audio.cpp`.
It retains sized buffers, prefixed historical entry points, original voice
ordering/identity and game-thread callbacks. The allocator lives across audio
device restarts and is destroyed only at final process teardown. Application
startup owns allocator/division-table initialization in `platform/runtime.cpp`,
before game or device startup, including silent/headless sessions. Audio APIs
reject a missing runtime instead of creating a private owner. Shutdown stops
devices before the window and heap; the native window handle is a platform API.
Audio mixing
and MIDI sequencing do not drive the game clock. The pilot remains an isolated
service check. See [AUDIO.md](AUDIO.md) for the corrected bootstrap defects,
original semantics, native presentation policy and validation limits.

### Shared filesystem pilot

`tools/lameduke/probe_vfs.py` now builds and exercises the real shared VFS in
isolation at O0/O2. It links `vfs.cpp`, `klzw.cpp`, `kplib.cpp`, `lz4.c` and
existing compatibility, allocator, mutex, logging and division-table services.
It does not link the modern engine world, renderer target or tile cache.
`compat.h` enables `WITHKPLIB`, so the real archive helper is part of this
boundary rather than an omitted or substituted implementation.

The checks cover original CON/map/VOC byte equality, read/seek/EOF, missing
files, search precedence, case/slash handling, listings, GRP reads/uninit and
a stored ZIP member. SSI and compressed ZIP coverage are not claimed. The
probe owns its allocator before VFS use and releases it after VFS teardown.
Each run retains its own artifacts and hashes; asset/output overlap is rejected.

Production file access has not switched yet. The proposed production integration includes a sized C
file-handle bridge for the historical descriptor calls and the few stdio
asset readers, preserving explicit data/user path precedence and the write
overlay. Some historical handles are `short`, so native adapter handles must
fit that contract rather than encoding pointers or high-bit backend tags.
Shared host lifetime has moved out of audio-only ownership, and the shared build
dependency boundary is established. Settings and content contracts and portable
state export remain ahead of further production VFS/input/video integration.
The original cache, map records and gameplay stay separate.

## Integer and pointer contract

The bootstrap intentionally targets **Windows x86**. Its ABI requires 32-bit
`long` and pointers, 16-bit `short`, unsigned plain `char`, and packed historical
map/player records. Compile-time assertions reject incompatible toolchains.
Wrapping signed arithmetic and aliasing flags are explicit in the build.
Portable multiply/shift/divide helpers model x86 register widths.

A 64-bit executable requires separating pointer-valued raster parameters,
script references and actor cells from arithmetic dwords, plus semantic state
serialization that preserves historical field values independently of runtime
addresses and record packing. Widening every `long`, or
allowing truncated native pointers, is not an acceptable shortcut. It is not
claimed as implemented by this bootstrap.

## Startup and original menu flow

Default startup enters the original attract path, beginning with
`MYDEMO_1.DMO` and cycling through 1–7, 0. `ld_attract.c` incrementally drives
the existing `opendemoread`, `newgame`, `enterlevel`, simulation and presentation
handlers. Escape and the original menus select New Game, episode and skill;
returning from live play to the main menu starts a fresh attract sequence.
Explicit `--load-map` and `--demo` remain diagnostic overrides.

The adapter keeps stored input count N separate from the original outer limit
N−1. The inner catch-up can consume record N when zero-tic inputs require it.
It presents at most once before waiting for the next real clock interval;
polling continues to pump events. This prevents repeated stateful renders in a
fast native polling loop. Demo completion and the menu's Demo choice advance
the original sequence after that wait. The original blocking `playback()` is
not nested inside the native session loop, so quit handling and frame budgets
remain effective. Controlled validation retains its separate clock path below.

## Playback order

The original attract loop drains inputs while `totalclock > lockclock` and
renders while `totalclock <= lockclock`. The controlled DOS observer issues
timer IRQs at `nextpage` return until the game clock passes the simulation
clock. Native validation calls the original timer-handler logic at that same
boundary. Zero-tic inputs can share a rendered frame. Headless playback still
runs the software renderer, HUD and their mutations/random-number calls.

The outer loop tests the original `N-1` limit for an `N`-entry recording. Its
inner catch-up loop can consume the last stored input too when the preceding
input has zero tics. Both the input drain and final rendered frame preserve
that detail. The mask clearing `0x00180000` matches original playback. State is
sampled immediately after `domovethings`, before the next rendered frame.

Interactive play uses the later ports' 120 Hz clock and four-tic updates (30
simulation/render pairs per second). The live adapter fixes `synctics` to four
and keeps audio independent of the game clock. Event pumping continues between
due updates; zero-tic polling does no simulation or stateful rendering work.
Controlled demos retain their recorded variable tics and render ordering.

## Storage and unsupported boundaries

Assets are loaded unconverted from `--data`. Legacy asset opens that request
`O_RDWR` are opened read-only. Settings, saves and recordings go into
`--userdir`; the native file layer rejects writes beneath the asset directory.
The original anti-tamper self-delete startup path is excluded from native
builds. Native multiplayer transport is explicitly unsupported for now.

`COMPATIBILITY.md` and the validation receipts distinguish working behavior
from unresolved divergences. Successful loading/playback alone does not prove
simulation equality.

The gameplay map view uses the original 640×350 VGA sixteen-color drawing
path. The native backend models its planar pixels and presents them through
the same Windows display boundary; this does not implement LameMapster32.
