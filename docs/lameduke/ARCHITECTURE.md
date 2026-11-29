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
on their original path. There are no changes to shared game/engine sources.

The first backend uses Win32 DIB presentation and WinMM audio behind small
interfaces. The current shared NBlood platform and audiolib translation units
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
| `baselayer.cpp`, `winlayer.cpp`, `rawinput.cpp`, `timer.cpp` | These use modern Build globals and initialization. In particular, modern `ClockTicks totalclock` is incompatible with the historical `long totalclock`. A typed adapter must separate platform clock/input/video state from the 1994 globals. |
| `audiolib` | This is the clearest separable shared component. Its current FX/MUSIC signatures and sized data calls differ from the historical API, so the legacy entry points need an explicit adapter and non-conflicting symbols. The current WinMM definitions must leave the link when that backend is selected. |
| `mact`, RR/Duke input code | They depend on modern baselayer/game state. Reuse follows the platform boundary; game input formulas and recorded input records stay historical. |
| `startwin.game.cpp`, modern menu file browsers | These depend on each game's configuration, GRP/VFS scanning and menu types. Launcher and user-map UI follow those native service integrations. |

The first shared-code integration should build a real shared component and its
host dependencies in isolation, then connect it through the historical API
adapter and rerun the gameplay baseline. AudioLib is a practical candidate for
that build/link experiment. Production adapters must provide real host services;
test stubs must not become platform implementations. No shared modern world or
collision objects are needed for this step.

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
