# Feedback for the LameDuke reconstruction

This is the handoff document for `D:\Prog\lameduke_recon`. That repository has
not been edited by the source-port work. Findings here distinguish source
defects from original executable bugs and native-platform integration issues.
The imported source hashes are recorded in [SOURCE.json](SOURCE.json).

The five extended-demo cases have now been classified as original undefined
behavior, not newly discovered reconstruction logic errors. LameDuke32 uses
deterministic native guards/initialization instead of matching one executable's
incidental memory. See [UNDEFINED_BEHAVIOR.md](UNDEFINED_BEHAVIOR.md) for each
decision. This does not ask the matching reconstruction to initialize or guard
its original paths, and its raw captures remain read-only and authoritative
evidence of that executable.

## Version 4 ceiling doors

Ken's `buildold_12_30_94/GAME.C` documents sector lotag 6 as a normal door.
Its sector operator raises a closed door's ceiling and lowers an open one
to the floor. L9 sector 87 has the same sealed-ceiling geometry as L9's
tag-20 doors. The December game implements that operation as tag 20, and
the 29 shipped v5 maps contain no tag-6 sectors.

At game level setup, the port uses the version recorded by the shared loader
to interpret v4 sector lotag 6 as tag 20. It sets tag 20's open-state bit when
the authored ceiling and floor differ, following the original geometry test.
The editor and shared writer preserve the authored tag. See [the level
adapter](../../source/lameduke/src/engine_adapter.cpp) and [the December
sector operator](../../source/lameduke/src/sector.cpp).

M8 has no sector lotag 6. The 13 Ken v4 boards contain 43 such sectors in
seven maps. All 35 closed doors have a neighboring ceiling they can raise to.
Eight doors start open, including NUKELAND sector 187, whose neighboring
ceilings are level with its own. Seeding the open bit makes its first
operation close the ceiling. DOOM1 sector 76 has a single portal to door
75, which must be raised before 76 can reopen. Ken's original ceiling
lookup has the same dependency. Ken's demo game uses its own surrounding
trigger and tag rules.

## Findings requiring reconstruction review

### R17 — settled can debris toggles sprite cstat bit 7 (original behavior)

The E1L1 can-shot recording reaches a floor-resting side fragment that
stays in `STAT_MISC`. It has exhausted horizontal velocity and its contact
count has never reached the threshold for moving to `STAT_DEFAULT`. The
stationary branch in `moveactors` can toggle bit 7 while its Z and queried
floor Z stay equal. The original DOS observer and rebuilt reference agree
on the fragment's state. The 1994 renderer ignores that bit and anchors
the face sprite at its bottom. In shared Build it means
`CSTAT_SPRITE_YCENTER`, so forwarding it made the fragment shift vertically
as it toggled. The port clears the bit on the draw candidate and keeps it
in world state. The recording is in `tools/lameduke/fixtures/can-shot.DMO`.

### R16 — DOS live synctics depends on the frame rate (original behavior)

[`getinput`](../../tools/lameduke/oracle/game/player.c) samples `totalclock - lockclock` for the
local slot, capped at 255. The DOS play loop samples once per iteration,
so elapsed tics per live update depend on frame rate. Recorded commands
carry their tic counts. The native live loop uses four-tic updates at
120 Hz, following Rednukem. The live differential therefore checks native
state tick for tick and compares DOS observations at gameplay milestones.

### R15 — bonus percentage can read an uninitialized local (original behavior)

The original bonus routine shares a local `pct` across the secret, squashed
and killed rows. A row computes a new percentage only for a nonzero
denominator. A zero denominator reuses the last computed percentage or
reads an uninitialized stack value if none has been computed. The native
rule uses zero until the first computed percentage and preserves the
last computed percentage for later rows with zero denominators. Score
accumulation still follows the original per-update order.

### R14 — shipped startup and CON enable separate cheats (original data)

The shipped `USERDEFS.TMP` stores `debug=1` in the short at bytes 5–6,
and `GO.BAT` launches `d3d /d`. These settings affect such things as the
entry screen and starting ammo. Separately, `GAME.CON:973` sets
`strength 999` in the player actor, which grants the shipped game's
god mode. The port starts with debug disabled and keeps the CON behavior.
No reconstruction change is requested.

### R13 — tile-572 reflection ignores the horizon and carries runs across columns (original behavior; corrected)

The original compositor scans only from screen row 99 downward, on the
assumption that the horizon is at mid-screen. Looking down moves the
water above row 99, where its index-255 marker pixels stay unprocessed
and show as raw magenta. The scan also never resets its run between
columns, so a column can keep sampling the previous column's pixels.

Both are artifacts of the implementation, not of the effect's evident
intent, which is a fading tinted reflection of the scene above the water
edge. LameDuke32 scans every column fully, with a fresh run for each.
Level views are unchanged. `--original-water` reproduces the original
exactly. This is a source finding confirmed in native captures; no DOS
witness exists. No reconstruction change is requested.

### R12 — classic texture columns read past non-power-of-two tile ends (original behavior)

Classic vertical texture sampling rounds a non-power-of-two tile height up
to the next power of two. A column can therefore read bytes beyond the
tile's own extent, which are the bytes of whatever ART data follows it in
the cache. A 5c debug range check found an example: tile 736 read byte
1,549 from its origin, beyond its 1,536-byte extent.

The 5c classic profile keeps this original sampling whenever the sample
stays inside the checked ART cache allocation, so 320x200 output is
unchanged. High-resolution sampling and detached test tiles are bounded
instead, and wrap at the authored height.

This affects presentation only. It is recorded as an original-renderer
quirk from source inspection plus the native range check; there is no
DOS witness. No reconstruction change is requested.

### R11 — action/move cells are dereferenced without checking their origin

**Verified original behavior.** In the original executable, CON reference
words and the action/move actor cells (`hittype[i][4]`, `hittype[i][1]`) hold
linear addresses within `script[]`. That array sits at `0x0026B6C8` under the
calibrated D3D.EXE DOS/4GW layout: runtime symbol `script` = 2537160, object 2
base `0x254000`. All 84 DOS captures in the corpus agree. Their `scriptptr`,
actor roots and every action/move cell value are this base plus four times a
word index. For example, the final emission cursor `0x0026E75C` is base plus
4×3109. LameDuke32 now stores reference words at exactly these values, so
numeric uses and comparisons reproduce the original numbers.

**Unconfirmed source finding.** In the reconstructed `src/game/gamedef.c`
(`execute`, `move_actor`) and `src/game/game.c` (`animatesprites`), the code
dereferences any nonzero action or move cell as a pointer to five or two
script words. It does not establish that the cell came from a CON reference.
A cell can hold other values on reused rows, for custom CON that places a
number in an action or move position, or after arithmetic on the cell. In
those cases the original reads arbitrary memory. No corpus recording reaches
this case, and no DOS witness exists.

LameDuke32 resolves these reads only through provenance tags. Any other value
behaves as null, with a single diagnostic. This is a robustness finding for
malformed or unusual content; it does not ask the matching reconstruction to
add guards.

### R10 — nearest-wall scratch can be uninitialized for an empty sector

In reconstructed `src/game/premap.c`, `spawn` initializes `clostest` only
inside the nearest-wall loop for a lotag-20 sector effector. If the sector
has no wall entries, the loop never assigns it, but the next statement stores
it into `hittype[i][1]`. The second empty loop also leaves it untouched
before the write to `hittype[i][2]`. This was confirmed by inspection after
an optimized build reported the local may be uninitialized.

This path requires malformed sector geometry. DOS provenance and reachability
with original maps have not been established. It is separate from the CON
cursor change.

### R9 — unchecked CON actor tile and instruction address

In the reconstructed `src/game/gamedef.c`, the `CON_ACTOR` case uses its parsed
tile operand directly as the index into the fixed actor table. The interpreter
also dereferences the target of a false branch, else or state call directly.
The port now checks the actor table index and validates jump targets against
the compiler's reference provenance and script bounds. A focused native test
rejects a jump whose scalar operand contains the exact bits of a script
address.

These are robustness findings in the reconstructed source for malformed input.
The original shipped demos retain their existing comparison results. DOS
provenance for malformed input has not been tested.

### R8 — unchecked music table indices and filename writes

The reconstructed `src/game/actors.c` selects an environment filename with
`env_music_fn[sprite[i].lotag]`. The status-11 music path accepts tags through
999, while the filename table has ten rows. An invalid row can select unrelated
memory. LameDuke32 now rejects invalid song selections at the table boundary.
The effect advances normally and keeps its current song.

The reconstruction's `CON_MUSIC` handler in `src/game/gamedef.c` also uses
the episode operand as a table index and copies filename tokens plus a
terminator without checking the 13-byte row width. These are source-level
findings. DOS provenance is pending, and the original shipped corpus has
shown no new divergence. The runtime reference migration covers selection.
Compiler input handling remains a separate change.

### R7 — nested include terminator/cache adjacency (DOS provenance pending)

A compiler fixture with `include outer.con`, where `outer.con` includes
`inner.con`, produces a duplicate `AGAIN_S` definition warning. The native
compiler and the preceding committed compiler (`44ac883a8`, compiled unchanged
in a separate test image) agree on every emitted word and actor root, including
this warning. It is not introduced by native CON reference metadata.

The reconstructed `src/game/gamedef.c` include branch allocates
`bootleg_cache_alloc(j)` then writes `textptr[j] = 0`. The cache advances by
exactly `j` bytes, so a nested allocation can reuse its parent's terminator.
The inferred cause is the parent parser continuing into retained child text
after the child block is popped. Verify the original allocation/termination
instructions and a DOS nested-include replay before classifying it as an
original bug or a reconstruction mistake; the native baseline alone is not
proof of original DOS behavior.

Reproduction source, both compiler executables/objects, baseline compiler
source, image observations, commands, output and hashes are retained in
`obj/lameduke/con-metadata/check-xo6f5pyi/`. The writable `user-debug` and
`user-release` directories contain `normal.con`, `outer.con`, `inner.con` and
the observed images. `runs.json` retains both warnings. The test acknowledges
the compiler's warning prompt with a wrapped space key; it does not suppress
the warning or modify the compiler. Production include/cache behavior is
unchanged. Do not fix it by clearing retained script words or altering metadata.

### R6 — water reflection reads before the framebuffer (original bug; fix deferred)

User-reported on Hard Landing's first level while looking down at reflective
water, with native effects/music enabled. In the SDL2 release candidate the
fault at image offset `0x27047` resolves to `draw_water_distortion`, `game.c`
line 1341, the `*src` load. This is independent of the audio output driver.

The reconstructed `src/game/game.c` has the same loop. Direct inspection of
the original `assets/D3D.EXE` object 1 confirms that offset `0x3fa4` loads
`[ebx]` **before** offset `0x3fbe` checks whether the marker run exceeds 63.
The output is unconditionally palette index 96 for those long runs, but the
source pointer keeps decreasing by 320. A marker span beginning at row 99
reaches a negative source row on its 100th pixel. Run state also deliberately
continues between columns; resetting it per column would alter the old effect.
The original routine at `1:03f50` is marked STRICT in reconstruction metadata.
This is an original invalid read, not a newly identified reconstruction error.

A guard-page test using the actual extracted native function reproduces
`0xc0000005` at O0. Evidence is retained under
`obj/lameduke/water-crash/`: `original-reflection.bin`,
`original-reflection.asm`, `before-source.{c,json}`, `before-fix-O0.exe`,
`before-fix.log` and `water_reflection.c`. The harness keeps a bounded reference
for the existing colors and cross-column run behavior for a later fix.

The user requested deferring the renderer change. Production code remains
unchanged. A future fix can omit the unused sample and pointer decrement once
`run > 63`, preserving index 96, valid reflection samples and column continuity.
Do not add a framebuffer padding workaround or change gameplay to hide it.

### R1 — oversized constant shift in `moveexplosions` (original behavior verified)

Reconstruction location: `src/game/actors.c`, the ARMPIECE/HEADPIECE branch in
`moveexplosions`, originally near line 1261:

```c
angle = (short)t[0] << 64;
```

This is undefined C: the promoted operand has 32 bits. The original linked
DOS runtime resolves its observed behavior: `moveexplosions` starts at runtime
address `0x2104e0`, and the corresponding operation at `0x210cde` is the
three-byte instruction `shl ecx,0x40` (`c1 e1 40`). Its 32-bit operand uses the
386 five-bit shift count, so `0x40 & 31 == 0`; the following code consumes
`cx`, which is unchanged. Therefore the port's direct `(short)t[0]` assignment
matches the original behavior. This is a historical byte-matching detail and
C portability issue, not a confirmed reconstruction logic defect. Do not
replace it with `<< 6`.

### R2 — existing missed-pistol stack-home counterexample (already documented)

Reconstruction location: `src/game/player.c`, the SHOTSPARK1 branch in `shoot`
inlined into `processinput`, assignment of `hitwall` to projectile `yvel`.
`docs/BEHAVIOUR_OPEN.md` already proves a same-entry counterexample: the
original reads the low word at entry ESP minus 72, while the candidate reads
entry ESP minus 128. In that control, the resulting values are 128 versus 0.
This is not a new port finding. It remains relevant to any claim of unqualified
whole-game equality; preserve the counterexample when revising PLAYER.

An additional full-state native replay of `certL3-DRONE1-2` reproduces a
related witness at cursor 71: tile 1210 (`OTHERSHOTSPARK`), owner 168, status 4,
sector −1 differs only in `yvel`, with native −2816 versus original 128. Its
input, frame schedule and assets match the accepted capture. This supports the
existing stack-home concern but does not identify a new reconstruction logic
defect or justify a fixed value. The receipt and DOS capture are
`obj/lameduke/additional-recordings/additional-recordings.json` and
`D:\Prog\lameduke_recon\build\workers\exeval\f2\replay\certL3-DRONE1-2\o`.
The effect is bounded: row 175 remains active at cursor 71 and is unlinked at
cursor 72 in both captures. Source inspection shows `moveweapons` checks this
spark's `yvel >= 0` after impact `shoot` to decide whether to call
`spritesound(30, i)` before `execute` removes it. This establishes a potential
sound-call difference, not an observed audio-device difference. The field does
not establish a gameplay or actor/list divergence in this recording. Its
preceding stack writer is now proven for this call: at the cursor-71
`processinput` hitwall load (`[esp+0xe0]`, address `0x41d8e4`), the last write
was `push 0x80` in `moveexplosions+0x153`, the `SHELL` path's
`ssp(i,0)`/`MOVE_ALONG` `movesprite` call. This is `walldist=128`; the argument
bytes remain after the call and no write overlaps that slot before the load.
The watch receipt is
[`origin.json`](../../obj/lameduke/stack-compat/l3-work/l3-hitwall-home-read/origin.json).
This producer is specific evidence for L3 cursor 71, not a general stack
residue rule. Do not hardcode 128 for missed shots or add a broad cosmetic
comparison exception. The port now applies a deterministic no-hit policy to
both `shoot` hitscan paths: reject invalid starting sectors before calling
hitscan and initialize the result sector to −1. The impact path returns when no
result sector is produced, before consuming unwritten XYZ. The SHOTSPARK1 path
still plays authored firing sound 31; its `hitwall` local starts at −1 as the
no-wall sentinel, and a wall hit overwrites it. On a valid-start miss it keeps
the already-defined muzzle XYZ and still creates the prototype's sector −1
OTHERSHOTSPARK, preserving its CON tick, health effect, and lifetime. It skips
the sector −1 ceiling lookup: the old read depended on adjacent-memory layout,
so the spark Z may differ by this intentional visual choice. The −1 `yvel`
suppresses the later sound-30 gate that the original residue value 128 enabled
in the L3 witness. Later local Duke3D/RR `Proj_DoHitscan` returns on a negative
hit sector; the port keeps the LameDuke-specific CON behavior while removing
only undefined output uses. The accepted DOS state and raw differential stay
unchanged and remain reported.

### R3 — `findplayer` writes a long through a short pointer (noncausal in demo 6)

Reconstruction location: `src/game/actors.c`, `moveweapons`. The function
declares `distance` as `short` and passes `(long *)&distance` to `findplayer`,
which stores four bytes. This writes beyond the declared object and may
overwrite an adjacent local under a compiler layout different from Watcom's.
The original comment describes a reserved four-byte Watcom stack home, so this
is a source portability/ABI assumption, not evidence that the reconstruction's
game logic is wrong.

The native port now gives `findplayer` a real `long` output cell and explicitly
uses its signed low 16 bits for the comparisons and `execute` arguments that
historically consumed `distance` as a short. A full demo-6 replay after this
change retained the same 5,266 paired steps, first difference at cursor 33
(`sprite[299].x`), first sector-list difference at cursor 4,705, and identical
per-extent difference counts to the prior run. The bounded write is therefore
not the cause of the tested demo-6 divergence. The impact-path cause is R4;
do not infer a broader behavior change from this source-width fix.

### R4 — PLAYER tests the full EAX from a `char` return (confirmed original ABI bug)

Reconstruction locations: `src/game/player.h` declares
`checkhitceiling(short)` as `long`, while `src/game/sector.h` and the function
definition in `src/game/sector.c` declare it as `char`. The original caller in
`shoot` at `0x206747` calls the callee at `0x203180`, then executes `test eax,
eax` at `0x20674c`; a nonzero upper part therefore treats a false AL result as
true and skips `setsprite`.

The original strict callee was run against the saved demo-6 EXEV world after
cursor 4703. For sect 411, `hitag=0`, `ceilingpicnum=6`, and `ceilingz=31744`.
The early branch computes `EAX=sect*37=0x3b67`, jumps to the false-return
block, and executes `xor al,al` without clearing the upper bytes. The observed
return is `EAX=0x3b00`, `AL=0`; the original full-width test skips `setsprite`.
The native narrow return produced `EAX=0`, so it performed the extra sprite
move. This caused the later demo-6 sprite-list, sector, hit, player and random
state divergence.

The native port now uses `ld_legacy_checkhitceiling` only at this impact
callsite. It calls the real function for its side effects, then models the
original false-return producer for both early branches: `(sect*37)&0xffffff00`
when `hitag==0`, or `(((sect*37)&0xffff0000)|(uint16_t)ceilingpicnum)&
0xffffff00` for an unsupported picture. A successful call remains nonzero.
The formulas follow the original callee's `movsx`/stride calculation or
`mov ax` preserving the sector-offset high word, followed by the common
`xor al,al` return block; they do not hardcode the demo-6 value.

After this change, demo 6 completed all 5,266 paired steps. The cursor-4,705
sector-list divergence and the later sector, `hittype`, player and random
differences disappeared; only sprite extent differences remained, with the
first known LASERSITE coordinate difference still at cursor 33. The
reconstruction's logic remains unchanged: this is a confirmed original
cross-translation-unit ABI bug, not a reconstruction defect.

The local reproduction script and receipt are
`obj/lameduke/stack-compat/impact6/oracle_checkhitceiling.py` and
`checkhitceiling.json`. They use the reference's accepted STRICT
`build/workers/semaudit/game_sector.obj`, saved EXEV state and calibrated RAM;
they do not modify the reference tree or require a new DOS capture.

## Original-game bugs exposed by the native port

These are **not** requests to fix the reconstruction by changing game behavior.

### O1 — missed laser ray consumes reused DOS stack contents

The native full-state comparator reproduces first differences in LASERSITE
sprite coordinates. On the initial native build, shipped demo 0 first differs
at cursor 94 (`sprite[158].x`), demo 1 at cursor 369 (`sprite[486].x`), and demo 2
at cursor 59 (`sprite[163].x`). These are port receipts, not proof of a new
reconstruction logic defect. Full fields remain compared; no sprite ranges are
excluded. Reproducible native/DOS commands are in `tools/lameduke/README.md`.

The reconstruction's existing writer audit identifies concrete producers for
an original demo-2 miss: a drawsprite stack write, a drawsprite call's return
address, and a saved register in MVLINEASM1. Additional same-cursor probes
identify `lintersect` temporaries and `clipmove` saved pointers/return addresses.
Compiler frame layout and code
placement affect the resulting coordinates. A native implementation needs an
explicit compatibility model, not modern uninitialized C. See
[COMPATIBILITY.md](COMPATIBILITY.md) and the producer evidence in
[STACK_COMPAT.md](STACK_COMPAT.md).

The native source now uses muzzle coordinates for ordinary valid-sector
misses, retains the same EGS allocation/list/lifetime and RNG behavior, and
skips only the invalid-sector floor read for that hidden marker. This is an
intentional cosmetic native policy, not a change requested in the historical
reconstruction. Strict reports remain intact; the optional cosmetic classifier
covers only the reviewed marker fields and retained free-slot values with
observed provenance. It does not relax gameplay fields or invalid-start paths.

The strict L2 slime-gate witness at cursor 163 narrows one invalid-start
producer without resolving it globally. The original player enters the tracer
with `cursectnum=-1`; `hitscan` leaves `hitsect` untouched, and the tracer reads
`-7540` from its old stack home. A same-cursor observer watch traces that word
to `push ecx` in `deletespritesect` while `moveexplosions` deletes the previous
LASERSITE through its CON `killit` command. At that point ECX is
`insptr+8` in the original script array. This makes the immediate residue
source concrete, but a native model would still need canonical original-script
address mapping and stack-writer precedence. The strict comparison remains in
place: EGS receives an out-of-range sector, and the associated list writes
include a `prevspritesect[0]` difference that persists after the level returns
to the board. See the cursor-specific receipt and limits in
[STACK_COMPAT.md](STACK_COMPAT.md).

### O2 — sector-list index −1 aliases the saved keyboard vector

In the accepted DOS layout, `headspritesect` is at runtime `0x410e3c`, directly
after the six-byte saved `oldkeyhandler` at `0x410e36`. Consequently,
`headspritesect[-1]` aliases that vector's 16-bit selector. The accepted cert2
state at cursor 0 has saved vector bytes `09 0d 00 00 80 00`, so the initial
alias value is 128. A missed-ray LASERSITE can use sector −1 and access this
word through sprite insertion/deletion. Native global placement makes the
same out-of-bounds C expression touch different storage, producing different
sprite-list links or cycles. Preserve this as original environment-dependent
behavior in the reconstruction; the native adapter must represent it
explicitly rather than clamp the sector or silently skip the write.

### O3 — player `pfacingframes` reads the prior array at camera index −1

The native run first showed a later divergence at demo 0 cursor 2029: player
sprite 41 stayed on action PSTAND in the port while the original selected
PSTANDSHOOT. The bytecode path is `GAME.CON`'s APLAYER `ifp pshooting`, then
`ifp pfacingframes`, followed by `ifaction PSTAND action PSTANDSHOOT`. At this
point `ud.camerasprite` is −1. The `ifp` implementation reads
`sprite[ud.camerasprite].ang` for the facing test.

The original runtime symbol table places `extra` at `0x390f10` and `sprite` at
`0x39af10`. With 4,096 ten-byte extras and a 38-byte sprite whose `ang` field
is at offset 18, `sprite[-1].ang` reads `sprite_base-20`, exactly
`extra_base+40,940`, or `extra[4094].tag[0]`. The captured DOS state has
`numextras=0`, that tag word 0, and player angle 918. The original masked
facing expression is 22 (zone 0), so it passes. A debugger on the native
baseline measured the unrelated predecessor word as 12,336; the same
expression is 2,022 (zone 7), so it fails.

The port now emulates this one original alias at the `pfacingframes` read via
`ld_legacy_sprite_angle(-1)`, returning the current
`extra[MAXEXTRAS-2].tag[0]` word. The layout is checked with compile-time
`offsetof` assertions. Demo 0 then completed all 2,064 paired steps with no
`hittype` differences; its first remaining difference is the known LASERSITE
coordinate at cursor 94. This confirms an original out-of-bounds layout
behavior, not a new reconstruction-logic defect; leave the reconstruction's
script and interpreter behavior unchanged. The correction does not make the
other demo differences disappear.

### O4 — missing sliding-door wall aliases the sector tail

All five `certL4-JELLYFISH-1` through `-5` captures create an active animation
at cursor 21 with `animatecnt=116` and `animateptr[60]=0x3ca2ed`. The accepted
original wall base is `0x3ca310`; the pointer is exactly `wall[-1].x`, one
35-byte wall record before it. The original sector extent ends at that wall
base, so the target is sector 1023, byte offset 2. L4 has 578 active sectors.
From cursor 22 the animation changes this inactive sector-tail storage.

The source sliding-door routine (sector lotag 9) initializes its two door
indices to -1 and still forms wall addresses when a scan leaves an entry
unfilled. This is an original unchecked-index/layout behavior. The native
wall base was `0x875e60` in the measured trace; its corresponding pointer
`0x875e3d` addressed unrelated native storage, leaving the original sector-tail
effect absent. This is not a reconstruction logic defect or a reason to
change its matching door routine.

The native adapter now represents that one-record adjacency explicitly in
`ld_legacy_wall(-1)`, used for the door routine's field reads and animation
addresses. Animation cells are copied with `memcpy`, retaining 32-bit values
without unaligned `long *` dereferences. All five recordings then compare
fully strict equal in debug and optimized builds, with no differing extents
and matching schedules. The normalizer and cosmetic policy are unchanged.
Receipts are under `obj/lameduke/validation/l4-wall-alias-{debug,release}`.

### O5 — sector index −1 aliases the last sprite's bytes

The original runtime bindings place `sprite` at `0x39af10` and `sector` at
`0x3c0f10`: exactly 4096 packed 38-byte sprite records apart. Consequently,
`sector[-1]` is the 37-byte view beginning one byte into sprite 4095. Full
object-2 snapshots confirm this view at cursor 0 and before the failure points
in `certflight-O1`, `certL2-slime-gate`, `certL3-DRONE1-2`, and `certnavL2`.
Its only nonzero bytes in those snapshots are 4 at offsets 28 and 30: the
high bytes of that free sprite's sector/status sentinels (1024). Its wall
pointer and count are both zero.

A larger native image exposed the previously accidental backing of the same
negative C subscript. The intermediate native debug image placed the sector
array at `0x867000`, after the `waloff` tail, `searchsector` and alignment.
`getzrange` at L2 cursor 164 and `getcliplines` at L3 cursor 73 read wall bounds
65535/65535 there and faulted while scanning unrelated wall storage. The other
two invalid-start routes reached the same class of failure. This was a native
layout defect after the already-known first divergences, not an AudioLib
mixer fault or a reconstruction logic correction.

`ld_legacy_sector(-1)` now maps the view to the actual native last sprite plus
one byte. It does not return a zero-filled substitute or modify the sector
index. Geometry query reads use this view, and their sector-list walks use the
existing `headspritesect[-1]` saved-keyboard-vector adapter. Valid sector
addresses are unchanged. The compatibility test verifies identity, sentinel
fields and dynamic changes across the entire 37-byte backing view. All four
focused recordings then complete with exact frame schedules; their previous
unexplained first fields remain strict. Evidence includes
`obj/lameduke/shared-audio/dos-sector-prefix.json` and
`obj/lameduke/validation/native-audio-sector-focused-debug/additional-recordings.json`.
No reconstruction source change is requested for this original adjacency.

The Windows x64 port found one more consumer of the same view. At
`certnavL2` cursor 739, `movefta` calls `cansee` for sprite 72 against a
player with `cursectnum` −1, and `cansee` reads that sector's wall range and
portal bounds directly. On x86 the raw `sector[-1]` happened to read
`waloff` tail bytes, which gave wall pointer and count 65535 and therefore
no iterations. On x64 it read key state, which gave 40010/3356 and walls
from index −25526. Sprite 72's status diverged as a result. `cansee` now
reads its current sector through `ld_legacy_sector`, the same original
sprite-tail alias, whose wall pointer and count are zero. Both architectures
then return 1, which is the result x86 already produced. Evidence is in
`obj/lameduke/lane-notes/windows-x64.txt`.

### O6 — an ownerless hand bomb reads `hittype[-1][0]`

`moveactors` takes a HEAVYHBOMB's player from `hittype[owner][0]`. For an
ownerless bomb (`owner == -1`), that indexes the word 20 bytes before
`hittype`.

**Verified layout; unconfirmed reachability.** In the original symbol layout,
`ps[17]` immediately precedes `hittype` (symbol page 3). The aliased word is
therefore bytes `0x9c`–`0x9f` of `ps[16]`, which are `gotweapon[0..3]`. The
corpus has not been shown to reach a path where the alias is nonzero. The
reconstruction source carries this access unchanged.

Native builds before this checkpoint only matched by accident. The linker
placed zero padding before `hittype`, which happened to give the same result
as the usual all-zero `ps[16]` tail. Moving the array's definition made
shipped demo 3 crash at cursor 646.

LameDuke32 now reads the `ps[16]` alias explicitly, little-endian. Any other
negative owner, or a resulting player outside 0–16, selects no player: the
`hbomb_on` write and the detonation test are skipped. In the original those
cases would read beyond `ps`.

## Port-only issues, not reconstruction defects

The native port had to restore Watcom's global packed-record setting with
explicit packing, replace mutable string literals with writable arrays, and
translate register-ABI/self-modifying raster primitives into C. The raster
shade/count/shift mistakes found during bootstrap belong to this port. They
should not be attributed to the reconstruction.

The bootstrap audio bridge also initially invoked the music-enabled game
handler at 120 callbacks/second, even though DOS TaskMan chains it at the BIOS
rate after the first song starts. The native bridge now models that cadence
explicitly; the six-tick game handler remains unchanged. This was a native
platform integration defect. The reference's TaskMan source already preserves
the correct chaining behavior; see [COMPATIBILITY.md](COMPATIBILITY.md).

The initial native interactive loop also called simulation and the stateful
renderer as fast as the host could run, including zero-tic updates. Horizontal
movement scaled with elapsed tics, while jumping, weapons and per-call sector
logic ran too quickly. Live play now follows the later Duke/RR 30 Hz cadence
with an audio-independent 120 Hz clock. This is native timing policy; the
reconstruction's historical loop and recorded-demo ordering remain intact.


The former native audio bootstrap also omitted authored VOC repeat blocks
and could drop voice-steal callbacks. Those are port-only defects: the
original ASS already implements the loops and callbacks. The native adapter
now uses shared AudioLib with the original voice ordering and handle rules;
[AUDIO.md](AUDIO.md) records the cause and the native presentation policy.
No reconstruction audio source change is requested for these defects.
