# LameDuke32 bootstrap

LameDuke32 is a separate native game target in the NBlood tree. Its authority is
the local `lameduke_recon` reconstruction of the December 30, 1994 executable.
That repository and its assets are read-only inputs to this project.

## Boundary established for the prototype

* `source/lameduke/game` contains the reconstructed game, GLOBAL storage, CON
  compiler/interpreter, menus, movement and actor logic. Changes are native
  integration and explicit compatibility fixes, not gameplay improvements.
* `source/lameduke/engine` contains the historical Build world, renderer,
  collision, v5 reader and tile cache. Modern Build's v7 records and collision
  functions are never substituted. Both v5 wall-neighbor pairs survive.
* `source/lameduke/include/pragmas.h` and `engine/primitives.c` replace the
  Watcom register intrinsics and `A.ASM` raster kernels with C equivalents.
* `source/lameduke/platform` supplies native Windows presentation, keyboard,
  timing, asset/write-overlay access and audio. No DOS emulator or original
  executable is linked into the native executable.
* `source/lameduke/validation.c` exports lossless simulation-return extents.
  `tools/lameduke` reads the reconstruction's existing DOS captures, uses its
  semantic field descriptions, and reports the first differing step/field.

Rednukem's separate game/source/resource target is the integration model.
Directly linking the modern `engine` make component would also import its
world globals, renderer and incompatible ABI. The bootstrap therefore has an
isolated build recipe selected by `make lameduke32`; existing goals are left
on their original path. Shared hardware services can be linked individually;
the shared modern world and renderer are not linked into this target.

The first backend uses Win32 DIB presentation and WinMM audio behind small
interfaces. Raw mouse registration and cursor capture now use the shared
`source/build/src/winmouse.c` service, also consumed by the modern Windows
Raw Input frontend. The remaining NBlood platform and audiolib translation units
depend on modern engine globals and a much larger C++ initialization graph.
Bridging those services is desirable once their dependency boundary can be
separated without accidentally importing modern geometry or simulation.
This is explicit bootstrap integration debt, not a new replacement platform
framework. Polymost and editor support are outside this implementation.

## Nativisation sequence

The next integration follows Rednukem/NBlood's component and service boundaries.
Shared build, platform, input, timing, filesystem and audio services should
replace the bootstrap backend incrementally. Launcher, user-map browser and
other native UI features belong to that integration, rather than additional
standalone Win32 implementations. Their shared code currently depends on
modern engine/game globals, so each dependency boundary must be established
before linking it into the historical target.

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
| RR/NBlood build graph | `getdeps` includes the full modern `engine` component. LameDuke needs a service-level dependency boundary so its historical engine remains the sole owner of its world. |
| `baselayer.cpp`, `winlayer.cpp`, `rawinput.cpp`, `timer.cpp` | Their frontends use modern Build globals and initialization. In particular, modern `ClockTicks totalclock` is incompatible with the historical `long totalclock`. Raw mouse hardware/cursor operations have been extracted into `winmouse.c`, with separate game adapters; the other platform services still require boundaries. |
| `audiolib` | This is the clearest separable shared component. Its current FX/MUSIC signatures and sized data calls differ from the historical API, so the legacy entry points need an explicit adapter and non-conflicting symbols. The current WinMM definitions must leave the link when that backend is selected. |
| `mact`, RR/Duke input code | They depend on modern baselayer/game state. Reuse follows the platform boundary; game input formulas and recorded input records stay historical. |
| `startwin.game.cpp`, modern menu file browsers | These depend on each game's configuration, GRP/VFS scanning and menu types. Launcher and user-map UI follow those native service integrations. |

Shared-code integration builds real shared components and their host
dependencies in isolation, then connects them through historical API adapters
and reruns the gameplay baseline. The raw mouse service is the first such
component. AudioLib remains a practical next build/link experiment, with its
own signature and ownership adapter. Production adapters provide real host services;
test stubs must not become platform implementations. No shared modern world or
collision objects are needed for this step.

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

## Integer and pointer contract

The bootstrap intentionally targets **Windows x86**. Its ABI requires 32-bit
`long` and pointers, 16-bit `short`, unsigned plain `char`, and packed historical
map/player records. Compile-time assertions reject incompatible toolchains.
Wrapping signed arithmetic and aliasing flags are explicit in the build.
Portable multiply/shift/divide helpers model x86 register widths.

A 64-bit executable requires separating pointer-valued raster parameters,
script references and actor cells from arithmetic dwords, plus semantic state
serialization that retains the original layout. Widening every `long`, or
allowing truncated native pointers, is not an acceptable shortcut. It is not
claimed as implemented by this bootstrap.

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
