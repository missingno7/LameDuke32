# Historical missed-ray stack evidence

This document retains historical producer evidence and superseded exact-stack
research. The native port uses deterministic rules for original undefined
behavior, including the crane, missed pistol and invalid-start tracer cases.
See [UNDEFINED_BEHAVIOR.md](UNDEFINED_BEHAVIOR.md) for the current decisions.
Raw differential results remain strict. Descriptions below of what an exact
stack emulator would require are historical findings, not the implementation
roadmap or a requirement before shared native services.

## Decision

The original values are available for the first missed-ray differences, but
the accepted captures do not justify a per-demo table or a simple formula
from rendered pixels. On a DOS miss, the tracer reads three automatic values
that `hitscan` leaves untouched. They are residues from earlier writes to
reused DOS stack memory. Proven writers include renderer raster code,
geometry-function temporaries, saved movement arguments, and a legacy return
address. An exact native compatibility layer is possible only if it models
those producer writes and the relevant DOS frame / return-address lifetime.
The current evidence does not establish a smaller, general producer model for
all call paths.

## Captured reads

`docs/BEHAVIOUR_OPEN.md` gives the source-relative homes at `processinput`
entry stack pointer `S`: `hitz` at `S-276`, `hity` at `S-272`, and `hitx` at
`S-268`. `hitscan` does not assign these outputs on a miss. The original
instruction reads and values are captured in
`D:\Prog\lameduke_recon\build\workers\exeval\f2\stack-sites.json`:

| Recording / cursor | Original `hitz` | Original `hity` | Original `hitx` | Candidate reads at its own homes |
|---|---:|---:|---:|---|
| `cert2`, 59 | 164 (`0xa4`) | 2,245,408 (`0x224320`) | 26 (`0x1a`) | 2,245,605; 26; 175 |
| `cert1`, 369 | 314 | 2,245,408 | 402 | 2,245,605; 402; 957 |
| `cert0`, 94 | 655,360 (`0xa0000`) | 0 | 1,523,712 (`0x174000`) | 655,360; 0; 1,523,712 |
| `cert6`, 33 | 2,266,390 (`0x229516`) | 4,315,264 (`0x41d880`) | 3,781,702 (`0x39b446`) | 2,266,587; 4,315,216; 3,781,662 |

The rows are sampled values at the three tracer load instructions. The
uninitialized bytes are not valid language-level C results; these are
observations of the original DOS process. At cert2 cursor 59 the native full
state comparison first differs in `sprite[163].x` (original 21, candidate
170), consistent with the original x input 26 followed by the pistol aim
offset. Do not treat the `cert2` and `cert1` cursor numbers as globally aligned
timestamps across different replay harnesses.

The other two rows are direct counterexamples to treating `hitx` as always a
sprite number. Their values look like stack state, but come from different
executed function frames. Bounded same-cursor last-writer receipts now exist
for both samples in scratch under `obj/lameduke/stack-compat/oracle0` and
`oracle6`; see the next section. Their variation rules out a model that only
hooks `drawsprite` and `MVLINEASM1`.

## Proven producer writes

The separate stock-DOSBox writer trace for shipped `MYDEMO_2` cursor 63 is in
`D:\Prog\lameduke_recon\build\workers\exeval\writers\original\origin.json`.
It follows the three bytes/words into the previous render and records:

| Tracer input | Previous writer | Observed word |
|---|---|---:|
| `hitx` | `drawsprite+0x0c`, saved register | `0x0000001a` |
| `hity` | `drawsprite+0x897`, call return address | `0x00224320` |
| `hitz` | `MVLINEASM1+0`, raster routine write | `0x000000a4` |

The corresponding original/rebuild report says both rays miss and EGS gets
`(-1, 21, 2245344, 1178)` versus `(-1, 170, -38, 2246619)` at that witness.
These writer values explain the observed residue, but the cursor-63 writer
trace is not a same-cursor proof for cert2 cursor 59 or cert1 cursor 369. The
per-cursor rows above establish the consumed values there; they do not
identify those captures' individual last writers.

The cert2/cursor59 triple exactly matches the proven cert2/cursor63 words,
and cert1/cursor369 has the same return PC with plausible sprite-index and
screen-column values. That is consistent with the same producer class
(`thesprite`, the drawSprite call return, and the column `x`), but remains an
inference for those two samples until their own last-writer traces are
available.

The report at
`D:\Prog\lameduke_recon\build\workers\exeval\follow1\pass1-BEHAVIOUR_EXE.md`
also attributes the original/rebuild difference to `displayrooms` reserving
20 versus 24 bytes and the resulting renderer frame displacement. The
return-address value additionally depends on the original linked code
address. Rebuild writer evidence shows different stack homes and a relocated
return address.

### L2 cursor-163 invalid-start `hitsect` witness

A bounded original-only capture now identifies the immediate producer of the
first unexplained L2 slime-gate LASERSITE at cursor 163. The player starts the
tracer with sector `-1`; the captured original `hitscan` arguments are
`(x,y,z,sectnum,xv,yv,zv) = (41628, 6324, -28096, -1, 11549, 11620, 8192)`.
`hitscan` returns through its input-sector `-1` early exit without writing
`hitsect`. The tracer then reads the low word at stack address `0x41d8a4` as
`0xe28c` (`-7540`) and passes it to EGS. The saved output pointer at the
captured `hitscan` entry confirms that this address is `&hitsect`.

The accepted observer write-watch records the last overlapping write to that
home at 10,284.782 ms: a dword store of `0x0026e28c` from `push ecx` at
`deletespritesect+1` (`0x227ca4`). At that function entry, ECX is
`0x0026e28c` and the sprite argument is 264. An immediately preceding
`deletespritestat` prologue first saved the same ECX value to this home; the
later `deletespritesect` prologue overwrote it and is the last writer. The DOS
globals at the `deletespritesect` entry show `insptr=0x26e284`,
`scriptptr=0x26e75c`, and `parsing_actor=0`. The original script base is
`0x26b6c8`; the word before `insptr` is opcode 22 (`CON_KILLIT`), and the
word at `insptr` is opcode 4 (`CON_ENDA`). Thus the saved ECX value is the
active script pointer plus eight bytes. It is not a write by `hitscan` or a
defined sector result.

The timing and source path agree: `domovethings` runs `moveexplosions` before
`processinput`; `moveexplosions` runs the status-5 LASERSITE through
`execute`; `GAME.CON` defines the LASERSITE actor as `killit`; and the killit
path reaches `deletesprite(264)` and its sector/status list removals before
the cursor's tracer call. That tracer reuses sprite 264. The immediate
residue therefore comes from the preceding LASERSITE killit script position.

The evidence is a single same-cursor writer chain, not a general rule for
invalid-start shots. Reproducing it natively would require mapping the current
native script pointer to a canonical original script address and preserving
writer precedence for the relevant DOS stack home. The DOS and native script
arrays have different absolute placements, and this capture does not establish
that the same offset and register-save sequence holds for other deletions or
later callers. The native cursor-163 trace does contain the same `KILLIT,
ENDA` words at the corresponding script-array offset, but its end-of-step
`insptr` reflects later actor execution; a deletion-time native capture is
still needed to validate that mapping. Keep invalid-start paths strict; do not
inject `-7540` or generalize a per-cursor hook. The resulting out-of-range EGS
sector also affects sprite/list storage: the L2 diagnosis records tail-wall
writes and a `prevspritesect[0]` difference that persists after the level
returns to the board. These effects are not classified as inert.

The receipt is
`obj/lameduke/stack-compat/l2-hitsect-writer/L2-cursor163-hitsect-writer.json`.
The watch log, register snapshots, script/global dumps, and disassembly are
under the same scratch directory. The capture used the accepted stock DOSBox-X
observer (`e5b9a81acb208bab48cb01a7dac9691cd06674fac877abce54e4693ece6dbff9`),
the exact L2 DMO (`64d3cc85d33e61c3df65861a3726eed4754a3b67c0564dea3548b1d53b025141`),
and SETUP (`75cd70838029e126480da808f3cc27214065962b1b58198d9257dd36f8f74fc1`).
The reconstruction reference tree was not modified.

### Decoded producer semantics and frame map

The original executable resolves the saved values more precisely than the
writer labels alone:

* `drawsprite` begins at `0x223a84`. Its prologue is `push esi; push edi;
  push ebp; sub esp,0xc8`, then it saves EAX, EDX, EBX, ECX. The final
  instruction is `push ecx` at `drawsprite+0x0c`; it writes the incoming ECX
  argument. The original `drawmasks` caller loads ECX from its `thesprite`
  array and pushes `spritepal` separately, matching the C call
  `drawsprite(spritex[index], spritey[index], spritepicnum[index],
  thesprite[index], spritepal[index])`. Thus the observed `hitx=26` is the
  rendered sprite number; it is not `globalshiftval`.
* At `drawsprite+0x897` (`0x22431b`), the renderer calls `MVLINEASM1`. The
  return address is `0x224320`, exactly `drawsprite_start + 0x89c`. It is the
  `hity` residue. This is a canonical address in the original linked DOS
  image, not a value derived from current native code placement.
* `MVLINEASM1` begins at `0x252c24` with `push ebp`. The call's stack layout
  places that saved EBP at `S-276`, the `hitz` home. EBP is the current
  screen-column loop variable `x` at this draw call, observed as 164. It is
  not the `MVLINEASM1` ECX count. The count is prepared separately as
  `((dm-um)<<8)+24`; the raster entry stores CL and shifts ECX to compute its
  vertical iteration count.

At the witness, `processinput` enters with `S=0x41d92c`. The captured call
chain and stack arithmetic are:

| Frame / operation | ESP or delta from `S` | Relevant effect |
|---|---:|---|
| `displayrooms` entry | `0x41d960` = `S+0x34` | Six register pushes plus 20-byte local frame (44 bytes), then call |
| `drawmasks` entry | `0x41d930` = `S+4` | Six register pushes plus 12-byte local frame; then 4-byte palette arg and call |
| `drawsprite` entry | `0x41d904` = `S-0x28` | Three register pushes + 200-byte local frame + four saved input registers = 228 bytes |
| after `drawsprite` prologue | `0x41d820` = `S-0x10c` | `push ecx` writes `thesprite` to `S-268` (`hitx`) |
| call `MVLINEASM1` | return word at `0x41d81c` = `S-272` | Writes legacy return PC `0x224320` (`hity`) |
| `MVLINEASM1` entry | first `push ebp` at `0x41d818` = `S-276` | Writes drawSprite column `x` (`hitz`) |

This gives a small, specific model for that original render path: update the
logical `hitx` residue on each matching `drawsprite` entry from its sprite
number; update `hity` and `hitz` on the matching opaque vertical-line call
from the original profile's return address and current column `x`. These are
independent writes. The trace order shows hity/hitz written before a later
drawsprite entry writes hitx. Preserving that order reproduces which previous
stack values survive to the next `processinput` call.

In the reconstructed C source, the matching values are available at
`engine.c:3097` (`thesprite[spritesortcnt]`) and the opaque vertical-line
call at `engine.c:3462`, inside the `for (x=lx; x<=rx; x++)` sprite-column
loop. The native `mvlineasm1` wrapper in `primitives.c` currently models
raster output and its returned texture position, but it does not preserve the
old stack save. A compatibility hook at those source points can compute the
three values without enumerating every DOS function frame.

### Additional same-cursor writer receipts

The existing writer observer was reused for the first missed-ray samples in
`cert0` and `cert6`. These captures write only to task scratch under
`obj/lameduke/stack-compat`; the reconstruction reference tree remains
read-only.

For `cert0`, cursor 94, the observer recorded these last writes before the
ray loads:

| Tracer slot | Original writer | Word | Proven write meaning |
|---|---|---:|---|
| `hitz` (`S-276`) | `lintersect+0x1cc`, `0x2290cd` | `0x000a0000` | Compiler temporary `[esp]`; `topt` cross-product numerator in this path |
| `hity` (`S-272`) | `lintersect+0x118`, `0x229019` | `0` | Compiler temporary `[esp+4]`, holding `x4-x3` at the store |
| `hitx` (`S-268`) | `lintersect+0x197`, `0x229098` | `0x00174000` | Compiler temporary `[esp+8]`, holding `(y3-y4)*(x2-x1)` at the store |

These are consecutive temporary homes in the `lintersect` frame, overlapping
the caller's unused output argument homes. They are not the outputs written
through `intx`, `inty`, or `intz`; this execution leaves those outputs
untouched. This receipt establishes the actual machine values and expressions,
not portable C object values. A portable emulation must write explicit residue
at the corresponding logical DOS stack offsets when it executes the same
`lintersect` path.

For `cert6`, cursor 33, the final writes come from `clipmove`:

| Tracer slot | Original writer | Word | Proven write meaning |
|---|---|---:|---|
| `hitx` (`S-268`) | `clipmove+7`, `0x229263` | `0x0039b446` | Prologue `push edx`, the `y` pointer argument |
| `hity` (`S-272`) | `clipmove+8`, `0x229264` | `0x0041d880` | Prologue `push ecx`, the `sectnum` pointer argument |
| `hitz` (`S-276`) | `clipmove+0x2b5`, `0x229511` | `0x00229516` | Return address after `call inside` in the final sector search |

The source call is `clipmove(&sprite[spritenum].x, &sprite[spritenum].y,
&daz, &dasectnum, ...)` in `movesprite`; the original register convention puts
the `y` pointer in EDX and the `sectnum` pointer in ECX. The `inside` call is
the final fallback loop `inside(*x,*y,j)`. Its return address is an original
linked address and therefore must come from the selected legacy address
profile. The two pointer values, especially the stack-local `&dasectnum`,
depend on actual arguments and logical frame placement.

The demo0 cursor94 writes occurred at 5112.442–5112.444 ms, before the same
capture's `processinput` interval began at 5119.414 ms. This rules out those
writes coming from that cursor's `shoot`/`hitscan` call. The writer receipt
does not record a call chain, so it does not determine whether the prior
`lintersect` invocation came from `cansee`, `neartag`, an earlier `hitscan`,
or another caller. Keep that caller attribution unknown.

Together these receipts show that the precise producer is execution-dependent:
ordinary local temporaries in a geometry helper, saved register arguments in
movement code, and a legacy return address can all reach the same
`processinput` stack homes. Renderer-only shadow writes are incomplete. The
appropriate abstraction is explicit logical DOS stack or equivalent typed
shadow memory updated by relevant function prologues, locals, and calls. It
must mark a slot unknown when a native path has no proven/modelled write;
native C automatic storage is never a fallback.

### Missed-pistol hitwall writer: certL3-DRONE1-2 cursor 71

A same-cursor watch now identifies the exact last writer to the original
`hitwall` home for the L3 pistol miss. The accepted DMO and SETUP were replayed
with the stock observer into isolated scratch. At `processinput` EIP `0x20a460`
and ESP `0x41d804`, the original loads `[esp+0xe0]` from `0x41d8e4`, the
processinput entry-ESP-minus-72 home, at 4873.935067 ms. It reads `0x80`.

The final write to that four-byte slot before the load occurred at 4873.422733
ms: EIP `0x210633`, `push 0x80`, writing `0x00000080` to `0x41d8e4`. The next
call at `0x210642` enters `movesprite` at `0x2278c9`. This instruction is in
`moveexplosions+0x153`, in the `SHELL` (`picnum == 1165`) branch. The source
path is `moveexplosions` -> `ssp(i, 0)` -> `MOVE_ALONG` -> `movesprite`; the
constant 128 is `movesprite`'s `walldist` argument. No watched writes overlap
the stack slot between that push and the `processinput` load, so the popped
argument remains the residue consumed by the missed-hitwall path. The complete
load/write receipt, including DMO/SETUP hashes and timestamps, is
[`origin.json`](../../obj/lameduke/stack-compat/l3-work/l3-hitwall-home-read/origin.json).

This proves one concrete producer chain and replaces “producer unknown” for
this L3 sample. It does not prove that every missed pistol reads a shell
movement argument, or that a hook on `MOVE_ALONG` alone is safe: the same
physical slot is reused by other stack frames and receives many unrelated
writes. A general adapter still needs a logical-slot lifetime and overwrite
rule; do not assign 128 directly to `yvel` or use it as a universal residue.

### Producer-chain coverage boundary

The source has several caller families for these writer functions. `lintersect`
is called by `cansee`, `hitscan`, and `neartag`; `cansee` is also called from
actor/game logic. `clipmove` is reached through `movesprite` and direct player,
game, crane, and premap movement calls. `mvlineasm1` has call sites in wall
scanning, mask-wall scanning, sprite drawing, and sprite overwrites. These are
source-level candidate paths, not observed caller chains for the captured
last-writer events. The current receipts identify final writer PCs and values,
but do not prove the full call chain or cover every write that can alias the
three homes. No complete producer-chain coverage proof exists yet; do not
claim these samples validate a general three-slot shadow model.

This is a concrete candidate for a narrow shadow model, not a verified
general solution yet. It must be restricted to the matching renderer nesting
and call path, preserve write ordering, use the original linked address
profile, and account for other calls that can alias these homes. In
particular, translucent lines and other raster call sites can create their
own saved stack words; the cursor-63 receipt only proves the final writers in
that one render. Until a producer has been modeled and validated, carry an
explicit unknown residue for that slot. Do not read a native C automatic as a
fallback and do not substitute the cert2/cursor63 values.

## Compatibility implications

A compatibility layer could carry a small shadow stack for these three
original homes, but it must update that state from the relevant renderer
operations: saved-register writes, legacy return-address values, and the
`MVLINEASM1` write. It must also preserve the call / return lifetime and
four-byte renderer frame displacement. The residue cannot be reconstructed
from `processinput` inputs alone. Seeding three constants, selecting values by
demo cursor, zeroing the outputs, or suppressing the resulting sprite
difference would replace original behavior rather than model its producer.

For the currently investigated cursor 59 and cursor 369 cases, the exact
load values are captured, while their individual last writers remain
unverified. Same-cursor receipts for cursors 94 and 33 prove that multiple
non-renderer producer classes also write these homes. A portable per-render
producer model is therefore insufficient; a broader logical stack model has
not yet been implemented or validated.

## Read-only source evidence

The observer inputs and original executable evidence were read from
`D:\Prog\lameduke_recon`; that repository was not modified. New observer
receipts and the small adapter are in `obj/lameduke/stack-compat/` in this
repository. The main reference artifacts are `docs/BEHAVIOUR_OPEN.md`,
`docs/BEHAVIOUR_EXE.md`, `build/workers/exeval/f2/stack-sites.json`,
`build/workers/exeval/writers/original/origin.json`,
`build/workers/exeval/writers/rebuilt/origin.json`, and
`build/workers/exeval/follow1/pass1-BEHAVIOUR_EXE.md`. The bounded new writer
receipts are `obj/lameduke/stack-compat/oracle0/oracle0/origin.json` and
`obj/lameduke/stack-compat/oracle6/oracle6/origin.json`.
