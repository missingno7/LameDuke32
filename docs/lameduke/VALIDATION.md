# LameDuke validation matrix

Run the [tool guide](../../tools/lameduke/README.md) commands from the
repository root. Use read-only original game assets and separate writable
profiles for each run. Keep a symbol-bearing debug binary for GDB probes.

| Gate | Expected coverage |
|---|---|
| Native link checks | `lameduke32` debug and release, `lamemapster32`, `lameduke-reference`, EDuke32, Rednukem, PCExhumed, NBlood |
| Canonical replay | 83 byte-identical LDC0001 traces and replay schedules in each of debug and release |
| World extensions | 83 canonical replays per profile with `LD_CHECK_WORLD_EXTENSIONS=1` |
| Classic presentation | Ordered LDP0003 streams and exact schedules for the eight shipped demos; the module runs all 83 and the separate can-shot fixture |
| Polymost presentation | 83 exact appearance comparisons and schedules plus can-shot. Compare ordered overlays and sprite/surface identity. |
| Classic framebuffers | Eight shipped debug recordings and all 83 release recordings, using the documented pixel-shift/area limits |
| Live differential | 69 phase observations across DOS, oracle and port, with exact native input and state plus DOS milestone comparisons |
| Live targeted checks | Input and pacing, pages at wide and 640×400 viewports, interpolation, save menus, frontend, sprite palette and both renderer smokes |
| Save and map checks | Native oracle save suite, production save continuation and AudioLib checks, v4/v5 editor round trips |

Canonical output captures gameplay after each `domovethings()` return.
The extension invariant checks defaults for all sprite slots, including
palette, blend, offsets, clip distance and high cstat bits. It also checks
active sector fog and stat extension bits and active wall palettes.
When enabled the port aborts on a violation.
`run_checkpoint.py` requires the run's completion marker as well as equality
of the trace and schedule.

Run the reference-only checks for packed records, semantic IDs, audio,
original DOS timer schedules and strict field differences when changing
those contracts. The original-capture evidence for known divergences lives in
[compatibility](COMPATIBILITY.md), [undefined behavior](UNDEFINED_BEHAVIOR.md)
and [reconstruction findings](RECON_FEEDBACK.md).
