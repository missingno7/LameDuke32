# Native foundation validation

This is a measured checkpoint for the historical game/renderer baseline.
Shared NBlood/Rednukem platform integration remains the next architectural step.

Debug executable SHA-256: `e8d561eecc92703c9a626cee8210cc1cb2c6f647a2e2a86cf0036ee2e5b4f725`.

Optimized executable SHA-256: `c8bf986b63c06f2c35966b179fbc9246aa7ed311205a6054fe8c77e0ad3934c4`.

Both are Windows x86 MinGW-w64 builds (`-O0` / `-O2`). The current root
executable is the tested debug build; both binaries are archived under
`obj/lameduke/lameduke32-foundation-*.exe`.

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

## Live timing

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

Full captures and current reports are under
`obj/lameduke/validation/shipped-foundation-debug` and
`obj/lameduke/validation/shipped-foundation-release`. `comparison-reviewed.json`
contains the current policy result; earlier raw reports remain beside it.
Matching hashed map receipts are under `maps-foundation-debug/map-sweep.json`
and `maps-foundation-release/map-sweep.json` in that validation directory.
Large/generated captures and game assets are not committed.

The bootstrap remains Windows x86. Additional reconstruction recordings and
full gameplay routes have not been certified. Launcher/settings, user-map UI,
higher resolutions, widescreen and interpolation follow the shared-service
integration stages in [ARCHITECTURE.md](ARCHITECTURE.md).
