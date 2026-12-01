# Portable game state

`v5_io.h` and `v5_io.cpp` define and encode the packed 37-byte sector,
35-byte wall, 38-byte sprite and 10-byte extra records. The shared
`ld_v5_wire.h` specifies field order for the product and oracle. The
engine adapter translates to shared Build structs at the world boundary.
Both neighbor pairs pass through the codec.

| State | Representation |
|---|---|
| CON words | Fixed 32-bit historical operand bits plus scalar, script reference or address-expression tags. |
| CON cursors and actor roots | Nullable word indices stored as index + 1. Identity comes from compiler data, including branch fixups. |
| Actor state cells | Historical 32-bit bits and metadata that follows assignments and copies. Dereferences inspect the tag. |
| Animations | World object, index and field. A specific wall-tail identity models the historical negative-wall alias. |
| Music and chat | Stable song-table row IDs and explicit quote source IDs. |

The `LDC0001` exporter describes state through these identities and emits
the effective command at every simulation return. The DOS comparator can
normalize audited pointer slots. That logic is limited to comparison.

## Saves

`savegame.cpp` writes fixed-width native saves with world and list backing,
player rows, CON words and actor cells, active animations, clocks, input,
both RNG streams, pending view effects and logical audio. The live
frontend also supports save previews, quicksaves and autosaves.

Loading stages the whole image, validates content identity, sizes, lists
and references, then replaces live state and restarts pacing from the
restored clocks. The current native format includes active voices and
their durations. The loader rejects native v1 and original DOS `.SAV`
files. Keeping the resolved sprite draw palette out of world storage helps
maintain the v5 field invariant across save/load and replay.

Cross-process save continuation, malformed saves, detached projectile
slots and audio-device restart checks are in the [validation matrix](VALIDATION.md).
