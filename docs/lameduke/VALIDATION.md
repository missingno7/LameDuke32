# Native bootstrap validation

This is a measured bootstrap result, not completion of the first milestone.

Executable SHA-256: `82639da156dba67062403eacb39f4f10aab020b22d199702bcf990ad65dff868`.

Build: Windows x86, MinGW-w64 i686, the default unoptimized bootstrap flags.
The reference reconstruction and original assets remained read-only.

All 29 playable v5 maps load and render. All eight shipped demos complete
natively, including demo 5's 640×350 map-view transition. Every demo's
rendered-frame/input-cursor/clock/IRQ schedule matches its accepted DOS capture.

| Demo | Native / DOS steps | Full state | First difference |
|---|---:|---|---|
| 0 | 2064 / 2064 | divergent | cursor 94: `sprite[158].x` |
| 1 | 2959 / 2959 | divergent | cursor 369: `sprite[486].x` |
| 2 | 212 / 212 | divergent | cursor 59: `sprite[163].x` |
| 3 | 773 / 773 | equal | None |
| 4 | 2217 / 2217 | divergent | cursor 1791: `sprite[504].x` |
| 5 | 1648 / 1648 | divergent | cursor 68: `sprite[294].x` |
| 6 | 5266 / 5266 | divergent | cursor 33: `sprite[299].x` |
| 7 | 3549 / 3549 | divergent | cursor 69: `sprite[268].x` |

18,688 native simulation returns were exported and compared. Demo 3 is
equal across all 92 audited extents for its entire recording. The other seven
remain divergent; these are failures, not accepted/masked comparisons.

The initial differences involve missed-ray LASERSITE coordinates. Separate
later actor/geometry/RNG differences are still under investigation. Their
relationship to the original invalid-memory paths must be demonstrated, not
assumed. Native C stack residue remains an unresolved compatibility problem.

Validation tools passed identical/one-byte-negative controls, typed-array
field controls, malformed/truncated/missing-extent controls, and suite timeout
continuation controls. The EXEV reader was independently cross-checked against
the reconstruction reader for all 2,064 states of demo 0, byte for byte over
the complete 1,874,384-byte data object. Portable primitives passed direct x86
arithmetic and raster/VGA planar contract tests. WinMM VOC/MIDI had native
playback/callback/stop smoke checks.

Receipts and full native traces are under
`obj/lameduke/validation/shipped-bootstrap`; the map receipt is under
`obj/lameduke/maps-reviewed/map-sweep.json`. Large/generated traces and game
assets are not committed. Run commands are in the
[native guide](../../source/lameduke/README.md) and
[validation guide](../../tools/lameduke/README.md).

Known original/reconstruction issues and evidence are tracked in
[RECON_FEEDBACK.md](RECON_FEEDBACK.md), [COMPATIBILITY.md](COMPATIBILITY.md),
and [STACK_COMPAT.md](STACK_COMPAT.md). No 64-bit build or claim of complete
demo equivalence is made by this bootstrap.
