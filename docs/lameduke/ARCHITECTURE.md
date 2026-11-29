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
