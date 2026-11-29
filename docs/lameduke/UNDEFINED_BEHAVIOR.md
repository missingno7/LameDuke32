# Deterministic handling of original undefined behavior

LameDuke32 preserves defined original gameplay, deterministic bugs and quirks.
It does not reproduce incidental stack contents, register allocation or invalid
addresses from one linked 1994 executable. Such values can change between
builds with identical gameplay source. Later Duke3D behavior informs the native
replacement where applicable; its modern world, physics and CON are not imported.

## Reviewed extended-demo cases

| Recording / original first unexplained cursor | Classification and original cause | Native rule |
|---|---|---|
| `certcourse-N2`, 91 | Original undefined behavior. The crane branch jumps past initialization of the X/Y collision movement vectors. Original X comes from caller-stack storage and Y from incoming ECX. These are incidental inputs, not an authored crane velocity. | Use zero player translation while carried, keeping the prototype's existing sector update, collision and sprite placement order. The crane still supplies the carried position. |
| `certL3-DRONE1-2`, 71 | Original undefined behavior exposed by compiler layout. A missed pistol hitscan leaves `hitwall` unwritten; `shoot` stores its low word into `OTHERSHOTSPARK.yvel`. The original and reconstructed Watcom builds use different stack homes. Its sign can spuriously enable impact sound 30. The separate muzzle-origin spark also has a deterministic CON self-damage effect. | Use wall sentinel -1. For a valid-start miss, keep the muzzle-origin spark, CON self-damage, random calls and lifetime; skip the invalid-sector ceiling lookup. Invalid starts create no spark, but retain firing sound 31. |
| `certL2-slime-gate`, 163 | Original undefined behavior. A ray starts at sector -1; `hitscan` returns without assigning any outputs. The tracer uses a stale script-pointer word as its sector and other old stack words as coordinates, then EGS writes outside sector lists. | Do not spawn a cosmetic laser marker when its starting sector is invalid. |
| `certnavL2`, 391 | The same original invalid-start tracer path. The accepted original capture produces sector -7540 and changes adjacent wall/list storage. Native linker placement cannot give this access a stable meaning. | Apply the same invalid-start guard, independent of recording or cursor. |
| `certflight-O1`, 460 | The same original invalid-start tracer path. The original capture produces sector -6996; another historical build produces a different invalid index. Its subsequent out-of-bounds writes are not prototype gameplay rules. | Apply the same invalid-start guard. Preserve the out-of-board player path and other defined game logic. |

These are intentional deviations from the captured DOS process. None requires
changing the matching reconstruction. No demo/cursor table, sampled residue
initializer, DOS shadow stack or expanded cosmetic exclusion implements them.
The general numeric-layout experiment was removed once these guards made it
unnecessary. Existing narrowly established compatibility for deterministic
camera, ceiling-return and sliding-door quirks remains separate.

Ordinary hidden LASERSITE misses with a valid starting sector retain their
existing deterministic muzzle-coordinate policy and allocation/lifetime rules.
Valid ray hits retain the original result. See [COMPATIBILITY.md](COMPATIBILITY.md).

A valid-start missed pistol is deliberately different from an invalid-start
cosmetic tracer. The prototype's `GAME.CON` WEAPON1 actor deals 5 damage near
the spark and selects its action with random calls. Dropping the entire spark,
as later Duke3D does for a miss, removed that deterministic prototype quirk.
An intermediate experiment exposed the health/RNG change and was rejected.
The narrower rule retains the spark's defined origin and gameplay effects,
changes its unwritten wall value to -1, and avoids the invalid ceiling read.
Its height can therefore differ from the old adjacent-memory clamp. This is
an intentional native presentation difference; CON damage is retained.
The detached sector -1 effect has no water environment: CON `ifinwater` and
`ifonwater` both return false for an invalid sector before accessing sector
storage. This also prevents a later smoke/deletion branch from depending on
native data placed before the sector array.

## Later source references

The read-only Duke3D 1.5 Atomic Edition released-source reference is
`D:\Prog\lameduke_recon\external\duke3d-1.3d\dukenukem3d\source\PLAYER.C`.
Its hitscan weapon path checks `hitsect < 0` at line 552 before producing an
impact. The prototype's deterministic miss-spark CON effect is preserved
instead of copying that later guard wholesale. Its crane path uses persistent
player velocity fields rather than unwritten automatic X/Y values (lines 2622, 3193–3212); the corresponding
`ACTORS.C` synchronizes the carried player's sector at line 1688. LameDuke's
physics and carried position calculations are retained rather than copied
from that later game.

The current NBlood-tree Duke3D implementation provides a clearer movement-lock
reference: `source/duke3d/src/player.cpp`, `P_CheckLockedMovement`, returns
`IL_NOMOVE|IL_NOANGLE` on a crane, and the movement path zeros horizontal
velocity for `IL_NOMOVE`. `Proj_DoHitscan` and its Duke3D/RR callers reject a
negative hit sector. These are modern source-port references, distinct from
the released-source reference above. They inform the narrow guards; they do
not define prototype collision, damage, timing or CON behavior.

## Evidence and validation boundary

The final corpus has no remaining unexplained genuine port/reconstruction
error: all 83 native debug/optimized recordings agree after typed-pointer
normalization, all 29 maps load, and the five DOS differences have the causes
and rules above. Raw reports and diagnostic proof are linked from
[VALIDATION.md](VALIDATION.md).

The read-only reconstruction's `docs/BEHAVIOUR_OPEN.md` audits all these
unwritten processinput homes, the incoming crane register, and hitscan's
conditional-output contract. Its `f2/replay` original/rebuilt comparisons and
`f2/writers/*/annotated.json` retain the invalid-index effects. Native debug
and optimized checkpoints also produce different values at the same source
reads. [STACK_COMPAT.md](STACK_COMPAT.md) retains the historical producer
research; it is evidence of undefined behavior, not a requirement for exact
stack emulation. [RECON_FEEDBACK.md](RECON_FEEDBACK.md) distinguishes these
original causes from port defects.

Raw DOS differential reports remain unchanged in meaning: they report every
field and continue to identify these deviations. Native validation separately
checks complete traces, original input/frame schedules and equality between
debug and optimized builds. A recognized deviation does not mask later raw
differences or certify arbitrary malformed maps, multiplayer or unexercised
game paths. Measured results are in [VALIDATION.md](VALIDATION.md).
