# Native compatibility decisions

The first native target uses 32-bit x86 MinGW. LameDuke's `long`, stored code
pointers, packed records and pointer-to-`long` conversions depend on the
original 32-bit model. Arithmetic is compiled with wraparound enabled, and
portable raster primitives reproduce the original 32-bit multiply/shift
operations. A 64-bit executable needs a separate pointer representation.

## Known state that comes from uninitialized storage

The original Watcom executable has reads whose values depend on caller-stack
history or on a prior renderer frame. A native compiler does not have the same
frame layout or register allocation. The README for the reconstruction audit
documents these sites in `D:\Prog\lameduke_recon\docs\BEHAVIOUR_OPEN.md`
and the whole-program effects in `D:\Prog\lameduke_recon\docs\BEHAVIOUR_EXE.md`.
The statements below preserve those findings and do not assign invented
defaults to the values.

| Site | Original cause and observable effect | Port policy |
|---|---|---|
| `player.c` `processinput`, crane movement | When `ps[p].on_crane >= 0`, the original bypasses assignments to the `clipmove` X/Y arguments. X reads caller-stack bytes at `S-152`; Y is the incoming ECX value. Both affect collision and player position. The shipped N2 crane route observed X=1,695,772 and Y=82 in its paired harness. | Keep this path visible in the full-state trace. Do not clear either argument or infer a universal value from one recording. Add an exact per-call compatibility input only after a paired original capture establishes that call's values. |
| `player.c` tracer (`LASERSITE`) | A valid-sector hitscan miss writes `hitsect=-1` but leaves XYZ untouched. The tracer then adds aim/bob offsets and uses those locals for a LASERSITE sprite. An input-sector `-1` return also leaves `hitsect` untouched. The coordinates and sector reach sprite lists and can become invalid indices. | Preserve the renderer and simulation call order. Do not initialize the miss outputs to zero or add a miss guard. Log the raw input-sector and resulting EGS coordinates/sector at the call boundary; keep every state byte in comparison. |
| `player.c` inlined pistol shot | A miss leaves `hitwall` unwritten; the first inlined pistol branch stores its low word into the spawned projectile's `yvel`. The original and reconstruction builds read different frame offsets. The original/rebuilt whole-game audit found a 128/0 difference at L3 cursor 71 and subsequent free-sprite changes. | This is a concrete known divergence, not an exclusion. Capture the original low word for each affected simulation call before choosing an adapter. Never force 128 for every miss. |
| `game.c` bonus screen (`dobonus`) | `pct` is assigned only when `max_secret_rooms`, `max_squashable`, or `max_actors_killed` is nonzero, then read for the corresponding score. With a zero maximum, the previous stack word supplies a short percentage. The reconstruction source records that 26 of 321 audited runs awarded a different score as a long. | Do not initialize `pct` to zero or widen its history to a 32-bit value. Keep this outside demo-state equality claims until the affected screen is exercised and its original low-word input is captured. |
| Build sector-list updates after invalid coordinates | Out-of-board player positions can yield sector -1 and later invalid sectors. Original unchecked list operations corrupt inactive wall-tail or adjacent state. The O1 trace reaches laser sectors -6996/-7016 and shows writes into wall tails, `hittype[-1][4]`, and `sprite[-1].x`; L2 has the same class of writes. | Leave these writes and their surrounding storage in the differential. Instrument the first invalid index and actual target address for diagnosis. Do not clamp indices or suppress the affected ranges. |
| `gamedef.c` `ifp pfacingframes` camera angle | `domovethings()` sets `ud.camerasprite=-1`, and the player CON actor evaluates `sprite[ud.camerasprite].ang`. In the original image `sprite` begins immediately after the 40,960-byte `extra` array; `sprite[-1].ang` is therefore `extra[MAXEXTRAS-2].tag[0]`. At demo 0 cursor 2029 that word is 0 and player angle is 918, so the original condition selects the facing frame. The native BSS predecessor contains 12,336, making the same masked angle fall in zone 7 and fail. This changes the player's action from PSTAND to PSTANDSHOOT. | `ld_legacy_sprite_angle(-1)` reads that exact adjacent extra tag; valid sprite indices still read their angle directly. The helper asserts the 20-byte layout relation at compile time. It does not default the aliased value to zero or alter other invalid indices. |
| `player.c` impact `shoot`, wide call to char `checkhitceiling` | The original PLAYER header says `long`, the callee returns `char`, and the caller tests full EAX. A false hitag-zero path computes `sect*37`, then `xor al,al` leaves upper bytes. At demo 6 cursor 4704, sect 411 returns `EAX=0x3b00` although `AL=0`; the original skips `setsprite`, while native char return 0 takes it. Unsupported ceiling-picture returns preserve the sector-offset high word and loaded picture word in the same way. | `ld_legacy_checkhitceiling()` calls the real narrow callee, then reproduces the exact full-width false result from the branch inputs. Hitag-zero uses `(sect*37)&0xffffff00`; unsupported pictures use `(((sect*37)&0xffff0000)|(uint16_t)ceilingpicnum)&0xffffff00`; success is nonzero. It is called only at the original impact test and does not change reconstruction logic. `tools/build_lameduke.py --test-compat` checks sectors 0, 6, 7, 411, unsupported pictures on both sides of 256, success, and camera-angle aliases. |
| Renderer stack residue | Some rendering operations mutate game state or consume random values, and they run between simulation returns in the attract loop. | Keep the original displayrooms/weapon/status/FTA/palette sequence and frame cadence during validation. Headless mode omits only presentation, not renderer calls. |

These records are witnesses from finite recordings and targeted controls, not
a complete model for arbitrary stack history or malformed worlds. In
particular, crane X/Y values observed on one route and the pistol word observed
at one cursor must not become broad constants.

## Native comparison policy

### Music and the physical timer

The DOS TaskMan scheduler takes ownership of INT 8 when MIDI playback first
schedules a task. Its service-count accumulator chains the previously installed
game handler once per 65,536 PIT clocks, about 18.2 times per second. The game's
unchanged music-enabled handler counts six clock/input ticks per callback.
`MUSIC_Init` alone does not install TaskMan, and terminating or pausing a song
does not uninstall it. This is supported by the reference's
`src/audiolib/midi.c`, `task_man.c` and `docs/COMMENTS.md`; it is source-derived
evidence, not a new physical DOS timing measurement.

The native bridge keeps 120 callbacks per second before the first successful
song, then selects `1193182/65536` callbacks per second until audio shutdown.
WinMM handles MIDI independently; the platform pump models the old-handler
cadence without reproducing individual MIDI service-IRQ spacing. Visible demo
pacing uses that same clock profile. The accepted headless DOS comparisons use
audio disabled and controlled timer pulses, so their frame schedules are
unaffected. Native timer-count and real MIDI lifecycle checks cover this
transition; audio-enabled whole-game DOS equality is not claimed.

### Simulation-return comparison

The deterministic demo runner takes an eight-byte effective input record in
the original order (`syncvel`, `syncsvel`, `syncangvel`, `synctics`, then the
masked little-endian `syncbits`). It applies one `domovethings()` update and
exports the state immediately after that return, while retaining the original
render schedule between updates. The first changed field and cursor remain
visible in the validation output.

Original startup reads `USERDEFS.TMP`, then `checkcommandline()` resets
`ud.quotes` and `warp_on` before applying switches. `/d` itself only sets
`ud.debug`; it does not also enable quotes. The native CLI has no `/q` switch,
so `ld_game_init()` clears quotes and warp while preserving the persisted debug
field. Debug has later gameplay effects through `newgame`, automapping, weapon
and inventory cheats, damage rules, and the bonus-screen branch.

Compatibility exceptions must be call-site-specific, backed by an original
capture, and report the original source cause and observed consequence. Any
future emulation of a stale stack value must be explicit at the exact read or
call boundary and include its raw source value in the trace. Broad exclusions,
global zero initialization, a compiler-wide stack fill, and guards that change
negative-index behavior would conceal the divergence instead of explaining it.

The camera-angle alias above is a confirmed, call-site-specific layout
compatibility fix backed by the original and native cursor-2029 states. Other
known witnesses remain open. Keep recording the first differing field without
masking it, then use the reconstruction's per-entry stack and memory evidence
to decide whether a difference has a stable, narrowly reproducible original
input. Any difference without such evidence remains an open incompatibility.
