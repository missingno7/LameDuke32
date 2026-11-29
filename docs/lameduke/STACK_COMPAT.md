# Missed-ray stack compatibility evidence

## Decision

The original values are available for the first missed-ray differences, but
the accepted captures do not justify a per-demo table or a simple formula
from rendered pixels. On a DOS miss, the tracer reads three automatic values
that `hitscan` leaves untouched. Their contents come from the preceding
renderer call stack. An exact native compatibility layer is possible only if
it models those producer writes and the relevant DOS frame / return-address
lifetime. The current evidence does not establish a smaller, general
producer model for all render paths.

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
sprite number. Their values look like address-shaped renderer state, but the
available read samples do not identify their writers. The audit tree contains
no matching `origin.json` writer receipt for cert0/cursor94 or cert6/cursor33;
the stock writer proof cited below is only cert2/cursor63. Possible stack
overlap from `drawmaskwall`, other renderer primitives, and deeper callees
with stack arguments remains unclassified. Do not assign those values to a
guessed source expression.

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
load values are captured. A same-cursor last-writer trace is absent for these
two cases, so a portable per-render producer model is not yet verified. The
cursor-63 trace proves the producer classes and shows what such a model needs
to represent; it does not prove that every render path leaves the same
classes or values at these homes.

## Read-only source evidence

All evidence cited here was read from `D:\Prog\lameduke_recon`; that
repository was not modified. The main artifacts are `docs/BEHAVIOUR_OPEN.md`,
`docs/BEHAVIOUR_EXE.md`, `build/workers/exeval/f2/stack-sites.json`,
`build/workers/exeval/writers/original/origin.json`,
`build/workers/exeval/writers/rebuilt/origin.json`, and
`build/workers/exeval/follow1/pass1-BEHAVIOUR_EXE.md`.
