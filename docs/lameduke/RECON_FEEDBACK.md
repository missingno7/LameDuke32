# Feedback for the LameDuke reconstruction

This is the handoff document for `D:\Prog\lameduke_recon`. That repository has
not been edited by the source-port work. Findings here distinguish source
defects from original executable bugs and native-platform integration issues.
The imported source hashes are recorded in [SOURCE.json](SOURCE.json).

## Findings requiring reconstruction review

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

## Original-game bugs exposed by the native port

These are **not** requests to fix the reconstruction by changing game behavior.

### O1 — missed laser ray consumes previous renderer stack contents

The native full-state comparator reproduces first differences in LASERSITE
sprite coordinates. On the initial native build, shipped demo 0 first differs
at cursor 94 (`sprite[158].x`), demo 1 at cursor 369 (`sprite[486].x`), and demo 2
at cursor 59 (`sprite[163].x`). These are port receipts, not proof of a new
reconstruction logic defect. Full fields remain compared; no sprite ranges are
excluded. Reproducible native/DOS commands are in `tools/lameduke/README.md`.

The reconstruction's existing writer audit identifies concrete producers for
an original demo-2 miss: a drawsprite stack write, a drawsprite call's return
address, and a saved register in MVLINEASM1. Compiler frame layout and code
placement affect the resulting coordinates. A native implementation needs an
explicit compatibility model, not modern uninitialized C. See
[COMPATIBILITY.md](COMPATIBILITY.md) and the producer evidence in
[STACK_COMPAT.md](STACK_COMPAT.md) when available.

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

## Port-only issues, not reconstruction defects

The native port had to restore Watcom's global packed-record setting with
explicit packing, replace mutable string literals with writable arrays, and
translate register-ABI/self-modifying raster primitives into C. The raster
shade/count/shift mistakes found during bootstrap belong to this port. They
should not be attributed to the reconstruction.
