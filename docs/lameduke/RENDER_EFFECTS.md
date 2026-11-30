# Render effects audit and renderer plan (milestones 5–7)

Read-only source audit, 2026-11-30, at contract commit
97547912e1bc66aede1bc94dbd54d5afd4845da8. No implementation or new replay run
is claimed. Source locations below refer to this HEAD. LD, Duke, RR, Blood and
Build abbreviate source/lameduke, source/duke3d, source/rr, source/blood and
source/build respectively. Function names accompany line anchors.
In the LameDuke inventory, bare engine.c/primitives.c mean LD/engine/;
bare game.c/sector.c/player.c/premap.c/menues.c/sounds.c mean LD/game/.

**Decision:** retain the v5 software renderer and its indexed look; first move
historical render effects behind a deterministic logical-frame boundary. Then
generalize its viewport, and finally adapt Polymost to v5 render data. Sharing
SDL/softsurface or uploading a 320x200 image does not increase world resolution.
This follows docs/lameduke/MODERNIZATION_ROADMAP.md:258-279,337-339. Independent
presentation/interpolation is milestone 6, between those renderer milestones.

## 1. Precedents in the other ports

| Concern | Local evidence | Reuse and limit |
|---|---|---|
| Hor+ and adjustable FOV | Build/src/engine.cpp:13762 videoSetCorrectedAspect computes viewing range from aspect (x*3 / y*4), with separate pixel-aspect correction; :13842 renderSetAspect updates projection scales. Duke/src/game.cpp:807,890 G_DrawRooms combines corrected aspect with tan(fov/2); RR/src/game.cpp:1122 does the same. Blood/src/view.cpp:3567-3575 applies gFov after corrected aspect. | Reuse projection policy/math, separately from command angle/horizon, collision and aim vectors. These functions consume modern global engine state, so expose the calculation rather than linking dummy modern world globals. Calibrate LameDuke's own base projection instead of copying Duke's player-size-dependent viewing range. |
| HUD and weapon scale | Duke/src/sbar.cpp:37-71 sbarx/sbarxr/sbary center a scaled 320x200 coordinate space and bottom-anchor Y; src/sbar.h:30 sbarsc uses statusbarscale. RR/src/sbar.cpp:37-101 adds its own artwork/layout rules. Duke/src/player.cpp:1864 and RR/src/player.cpp:1735 weapsc independently scale weapons. Blood/src/view.cpp:2097 viewResizeView computes xscalecorrect from min(width,height*4/3), yscale from height/200; :1234 TileHGauge clips with left/right/center anchoring. | Reuse virtual coordinates, anchoring, clipping and separate HUD/weapon scales. Keep LameDuke art, baselines and weapon placement. RR's half-size status art, Duke tile IDs and Blood QAV layout are game-specific. No change to weapon timing or aim is needed. |
| Simulation effects versus arbitrary draws | Duke/src/game.cpp:7289 snapshots interpolation before the move; :7316 consumes gameplay krand; :7352-7355 G_AnimateWalls/A_MoveCyclers run every other simulation update. RR/src/game.cpp:8978,9048-9057 follows this pattern. Duke/src/sector.cpp:488 G_AnimateWalls consumes krand in that simulation schedule. Blood/src/blood.cpp:1132-1172 ProcessFrame backs up view, advances sequences/panning/actors/audio, then advances gFrameClock. | Use the ownership pattern, not the later games' tick rates or effect cadence. LameDuke's historical wall effects happen per logical rendered frame, not every other modern tick. |
| Temporary draw sprites and RNG | Duke/src/game.cpp:3727 uses tsprite plus source sprite; :3977 uses wrand for visual flips; :4484 shell flags are written on t, without incrementing gameplay T1. RR/src/game.cpp:4959 G_DoSpriteAnimations, :5300,6232 equivalent. Build/include/random.h:27,43 separates krand/randomseed and wrand/wrandomseed. Blood/src/view.cpp:2677 viewProcessSprites modifies pTSprite; :2904 uses QRandom. Blood/src/common_game.h:791-818 distinguishes gameplay Random/Chance (wrand) from QRandom (qrand); src/misc.cpp:101 owns randSeed. | Introduce LameDuke draw-sprite copies and an explicit visual RNG domain, but do not simply replace its historical rand calls: those currently share serialized libc RNG state. Their count/order must first be preserved at the logical boundary. |
| Interpolation snapshots | Duke/src/global.h:228 G_UpdateInterpolations copies oldipos at the move boundary; src/actors.cpp:47,74 registers targets, backs up current values, and temporarily interpolates them, with a nesting lock; src/global.h:233 restores bakipos. G_DrawRooms brackets this at game.cpp:821,1219. RR/src/actors.cpp:37,64 and src/global.h:313,318 match. Blood/src/view.cpp:1005-1104 supports int/short/wrapping byte panning; :3553,4169 brackets calculation/restoration; src/view.h:264 viewBackupSpriteLoc and view.cpp:2714 interpolate temporary sprite locations. | Reuse angle wrapping, panning wrap, discontinuity and nesting ideas. Prefer immutable previous/current v5 snapshots plus stable field IDs (existing LD/include/ld_world_ref.h), rather than exposing temporarily modified authoritative arrays to callbacks. Never interpolate sprite reuse, load/teleport, sector changes or cameras across invalidated identities. |
| Camera and mirror work | Duke/src/sector.cpp:377 G_SetupCamTile uses renderSetTarget/RestoreTarget, animates temporary sprites, rotates/invalidate the camera tile; :411 G_AnimateCamSprite updates presentation work. Duke/src/game.cpp:640-719 mirror draw uses renderPrepareMirror and renderCompleteMirror. Blood/src/mirrors.cpp:596 DoWallMirrors temporarily patches portal links, draws a reflected/linked camera, then restores links at :665; :579 TranslateMirrorColors is classic-only. | Render-target lifetime, texture invalidation and scoped restoration are reusable. Neither later-game mirror semantics nor Blood's synthetic mirror sector/link writes are a direct v5 substitute. No subview may advance LD gameplay effects an additional time merely because a GPU redraws it. |
| Classic versus Polymost | Build/src/engine.cpp:9605-9627 shares initial camera setup then dispatches Polymost; classic continues into scan/raster drawing. Build/src/polymost.cpp:6895 returns immediately for REND_CLASSIC; :6632 polymost_scansector, :5386 polymost_drawalls and :7135 do modern-world traversal. | The existing ports retain both renderers. Reuse platform/GL/texture services and algorithms, with v5 accessors/render packets; do not import modern collision, CON or a second authoritative v7 world. |

These are precedents, **not evidence that every existing draw is state-pure**.
Duke still writes player visibility at game.cpp:4440, actor.dispicnum at :4536
and runs EVENT_ANIMATESPRITES at :4544. RR writes actor.dispicnum at :6283.
Blood calls DoSectorLighting during drawing (view.cpp:3563); it removes its
previous shade contribution then recomputes it from totalclock
(sectorfx.cpp:116-174), rather than accumulating a new shade every draw.
Blood mirrors temporarily mutate world links, and camera work remains
visibility-driven. Copying those whole functions would not establish the
stronger LameDuke acceptance contract.

The demo mechanism keeps simulation steps separate from display frequency:
Duke/src/demo.cpp:727 and RR/src/demo.cpp:881 compare recorded gameplay RNG
seed bytes; those checks alone do not certify full state or mod render events.
Blood's ProcessFrame consumes FIFO input independently of viewDrawScreen.
Its visual qrand is separate from gameplay wrand, even though both names differ
from Duke's domains. Preserve LameDuke's own RNG algorithms, not the names.

Useful history, verified with git show/log:

* 2d1023891, Rednukem: backport r_usenewaspect related improvements from mainline.
* 67d3b531e, software upscaling in SDL/softsurface/glsurface: explicitly distinct
  from increasing the raster viewport.
* 52a168e29, Blood: Watcom rand for future demo compatibility.
* 58facba63, Blood: interpolated sector textures, including byte panning wrap.
* 3d2b37f61, LameDuke: live pacing; current ld_game.c:163-221 still pairs a
  stateful display with each 30 Hz live frame. It does not enable free-running draws.

### What Polymost actually supplies

| Feature | Evidence | Adaptation for the intended prototype look |
|---|---|---|
| Mirrors | Build/src/engine.cpp:14152 renderPrepareMirror reflects camera XY/angle across the wall. Polymost.cpp:7458 polymost_prepareMirror writes the wall region to stencil (:7516), restricts drawing to it, and :7532 disables stencil on completion; :7151 handles mirrored bunch/projection direction. | Good scoped pass machinery, but LD tile 570 is a midpoint-facing 96x96 camera image, not this planar reflection. Preserve the LD viewpoint and texture orientation. A physically correct modern mirror would visibly change the authored effect. |
| Parallax skies | Polymost.cpp:5207-5275 uses getpsky offsets/bits, angular spans and panning; :5530-5940 handles parallax floors and optional skyboxes, with a corresponding ceiling path from :5960. | Supply LD's pskyoff/pskybits and its parallaxtype 0/1/2 behavior (LD engine.c:666-770,801-905). Do not replace these with a skybox or enable replacement sky art by default. |
| Palette/shade/visibility | Polymost.cpp:1968 uploadpalswap uploads shade rows; :2123 gloadtile_art handles ART/indexed textures; :757 polymost_setShade and :1255 fogcalc/:1328 calc_and_apply_fog select shading/fog. polymost1Frag.glsl:7-12,77-86 reads an index, shade/palette lookup and base palette; shade interpolation is optional. Index 255 becomes transparent in its normal indexed path. | Reuse indexed texture/palette uploads, dynamic invalidation and palette composition. Start with nearest sampling, discrete authored lookup rows and measured LD distance-shade behavior, without replacement textures/models or extra lighting. Modern fog/fullbright rules and shade interpolation are not automatically the 1994 result. Tile 572's opaque marker 255 needs an explicit effect mask/pass, not normal transparent-texel handling. |
| Geometry | Polymost.cpp:5404 reads one modern nextsector; :5148-5188 and :4944 interpret heinum as modern planar slope. It casts modern sector/tsprite records throughout. | LD/include/ld_world.h:14-44 has 37/35/38-byte v5 records, two neighbor pairs, byte sprite cstat and heightmap tile semantics. Adapt traversal, flag interpretation, surface generation and sprite packets explicitly. Keep both neighbor pairs even though the inspected LD runtime traversal primarily uses pair 1. Modern YAX/TROR is not evidence of v5 compatibility. |

## 2. LameDuke mutation inventory

Scope: displayrooms, drawrooms/drawmasks, their wall/camera/mirror/tile callbacks,
and the HUD/audio calls in ld_game_render_frame/live_frame. Input handlers,
menus, level entry and simulation are separate command/state owners, not extra
presentation calls. Every world/actor/RNG write found in that drawing call
graph is below; related cache/feed and HUD writes are included so they cannot
escape the boundary. Pure temporary spritepicnum/spritepal frame selection is
not itself an actor update.

Coverage terms: **likely** means actors/assets/routes make it plausible, not a
branch counter. The current 83-recording acceptance result is 8 shipped demos
plus 75 unique additional captures; the DOS audio-disabled corpus is not an
audio oracle (docs/lameduke/VALIDATION.md:69-76,495-498).

| Writer, exact anchor | Side effect and dependency | Corpus assessment / boundary treatment |
|---|---|---|
| LD/game/game.c:1223-1228 animatesprites | Actor action's negative rotation count sets world sprite.cstat bit 16; positive clears it. | Likely widespread CON actors, but negative-count branch needs a fixture. Keep historical write at logical event; compute actual-view flags on a draw copy. These bits are read by geometry queries, so do not dismiss them as cosmetic. |
| game.c:1234-1258 | Action rotation types 3/5/7 set/clear world cstat bit 4 by view angle. Types 2/8/default do not add such a write. | Likely actor recordings exercise type 5; require all rotation types/angles. Preserve event ordering, including repeated subview visits. |
| game.c:1271-1279 | Visible tile 1165 (SHELL): increments hittype[i][0], masks it with 3, then sets/clears cstat bits 4/8 based on the new counter; displayed frame uses the old counter. | Likely firing demos; SHELL is spawned dynamically (premap.c:274-285), so absence in map sprites is irrelevant. This is an authoritative actor-cell/provenance write, not just a visual frame counter. |
| game.c:1280-1294 | Tile 1280 (SHARK) flips world bit 4; changes only a local copy of hittype[0] for mirrored frame selection. | N3/N5 contain sharks; route visibility still unproven. Do not incorrectly report a write to shark hittype here. |
| game.c:1302-1314 | Tiles 263/264, conditional on hittype[0], set/clear world bit 4. | Present in M1/M2. Fixture must cover active/inactive and rising animation. |
| game.c:1315-1327 | Turrets 930/931 set/clear world bit 4; frame uses tile and hittype[4]. | L4/N4 contain turrets; likely L4 recordings, no branch proof. |
| LD/game/sector.c:193-212 animatecamsprite | Advances/reset viewscreen hittype[0] once per call; after 11 increments resets to 0 and may assign sprite.owner from player.newowner. Nearby owned screen renders a camera tile. | L1 has four CAM1 sprites; standalone camera-tile entry is executed in original cert0 coverage. Ownership, threshold, distance and multiple screen cases need explicit tests. |
| game.c:1373-1380 displayrooms | Clamps selected camera sprite.yvel into 0..199 in the authoritative sprite, using it as horizon. | Camera capture likely, clamp extremes not established. Keep historical horizon in gameplay units; resolution must not change the 199 limit. |
| sector.c:229-251 animatewalls | Changes wall.picnum for groups 819-822,823-826,860-863,864-867 per display. The 860 group tests 859, an unreachable wrap condition in that case; preserve this behavior. | Map inventory has these groups in L1/L2/L3/L4/M6/M7/O3. All registered walls advance, not just visible walls. |
| sector.c:259-267 | Screens 764-767 consume rand, save animwall.tag and switch to 761; 761-763 restore the saved tag. | Present across L1-L6/M2/M6/M7/N5; likely exercised even offscreen. Exact RNG calls depend on current picture. |
| sector.c:269-279 | Active forcefield changes wall xpanning/ypanning, animwall.tag, overpicnum; rand may toggle world cstat bit 128. | Forcefield assets in L1/M5/M7/N1/N3/N4/N5. Test active/inactive, all three frames and tag wrap. |
| sector.c:221-224 -> LD/game/menues.c:526-624 movelava | Previous gotpic[49] plus resident tile gates libc rand calls (drop X/Y), drop arrays/count/radii, lavanumframes, and 128x128 tile bytes. Both screens/forcefields and lava use the same ld_libc_rand_state (ld_platform.h:52; ld_random.c:6). | Strong candidate: many lava maps; original standalone movelava entry hit includes cert1/4/5, certL6 and certM2. Preserve RNG allocation/order before separating visual caches; a private RNG swap would change raw state. |
| sector.c:253-257 -> LD/game/premap.c:767-783 render_mirror; :743-756 render_camera_tile | Previous gotpic[570] causes only the first matching registered mirror to render. Mirror and camera subviews call animatesprites again, so all sprite/actor writes above can happen multiple times before the main view. Tile storage and viewport change too. | Original standalone render_mirror entry is hit in certflight-O1. Test multiple mirrors, actor in both views, and view restore. Do not deduplicate historical sprite advances without recording a semantic change. |
| LD/engine/engine.c:227 drawrooms; :4508-4532 animateoffs | Writes exported totalclocklock=totalclock at each main/subview draw. ART frame selection then reads this frozen clock. animateoffs has no own world write or RNG call. | Every 3D view; keep the reference logical clock in regression state. Additional presentation must use a presentation clock/snapshot without rewriting the authoritative clock field. |
| engine.c:301-307,3376 | Automapping adds show2dwall/show2dsprite discovery bits from render visibility. | Exported by validation.c:155. Normal gameplay coverage likely; automapping condition coverage is unproven. Define discovery using deterministic logical visibility, not wider display visibility. |
| LD/engine/primitives.c:273-276 setgotpic; sector.c:286-287 | Drawing ORs gotpic tile-use bits; animatewalls clears tile 49 and, via mask 0xeb, tiles 570 AND 572. The feed persists between views/frames; it is not simply current-screen pixels. | All raster paths, visibility-gated effects uncertain. Split logical effect feed from renderer cache use. Include it in new regression state; current LDV extents omit gotpic. |
| LD/game/player.c:260-272 animateknuckles; :425-428 displayweapon | Render-time sounds: knuckle stage 5 calls sound 7; pistol stages 10/13 call 34/33 every qualifying draw. sounds.c:215-225 increments logical sound_voices on successful allocation. | Likely animation stages in firing/reload routes; DOS corpus has sound disabled, so no enabled-voice proof. Emit logical sound requests at effect boundaries, preserving historically repeated requests in the reference profile. |
| player.c:304,398 displayweapon | Resets render visibility from ud.visibility, increments it at BULLET stage 5. | Likely weapon routes; affects the next world draw because weapon is drawn after rooms. Keep visual feedback/order explicit; no gameplay RNG here. |
| game.c:677-690 operatefta; :665-670 next_text_shade; menues.c:474-482 draw_pause_sign | Decrements exported quote/player FTA timers; increments hudpulse (camera captions call it at game.c:2060); pause drawing increases ud.gamepaused to 8192. | Quotes likely; captions/pause/menu routes need fixtures. Extra draws cannot age messages, pulse, or change saved pause state. |
| LD/game/sounds.c:245-277 pan3dsound/TestCallBack; LD/engine/engine.c:2257-2283 nextpage; LD/platform/shared_sdl.cpp:97-99 | Panning itself only updates device pan. But presentation pumps events, which polls queued sound completions; shared_audio.cpp:459-469 drains them and callback decrements sound_voices.num. nextpage also increments numframes (presentation statistic). | Audio-enabled coverage absent from DOS corpus. Voice 32 presence changes moveeffectors passenger Z (game.c:2668-2679). Logical completion must be scheduled independently of extra presents/device restarts. Keep numframes a display statistic. |

No direct krand call, actor constructor, sprite-list change, geometric animation
registration or gameplay sound call was found inside engine drawrooms/drawmasks
or water postprocessing themselves. Engine krand at engine.c:6276 is a separate
gameplay API; doanimations (sector.c:103) runs from domovethings, not from the
draw call. Renderer caches (waloff/loading/eviction, framebuffer, gotsector,
sorting/clipping/search scratch, camera tiles) still mutate, but are not a second
world authority. Their host cache residency must cease deciding logical RNG progression.
If historical residency gates an effect, model and trace that logical eligibility
explicitly; do not let GPU upload/eviction or additional presents change it.

### Coverage evidence and its limits

A read-only scan of D:/Prog/lameduke_recon/assets/*.MAP used the production v5
wire order (LD/engine/v5_board.c:37-76; LD/include/ld_world.h:14-44): version,
20-byte header, counts and 37/35/38-byte records. There are 29 v5 maps; L9/M8
are v4. Relevant static findings:

| Feature | Maps / counts |
|---|---|
| Floor tile 572 | N7:1, O1:2, WAR1:2 |
| Wall tile 570 | O1:3, WAR1:3 |
| CAM1 tile 1408 | L1:4 |
| Floorstat bit 2 heightmap | **0 sectors in all 29 v5 maps** |
| Tile 49 floor effect | L5/L6, M1/M2/M4, N1-N6/N8 |
| Special non-CON sprites | 1280 in N3:7/N5:2; 930/931 in L4:8/N4:2; 263/264 in M1:17/M2:7 |

For the few coverage-entry observations above, read original runtime.json and
layout.json under build/workers/exeval/f2/cal/original and index the original
replay/<capture>/o/executed.bin by function address minus object-1 base
(0x1e7000). This confirms entry execution, not branch coverage; inlined copies
make absence of an entry hit inconclusive. Reference assets/tree were not
modified. Existing docs and receipts certify schedules/state classifications,
not per-effect visual or sound coverage. R6's live witness is separate evidence.

## 3. Fixed-resolution assumptions and prototype effects

| Area | Concrete anchors / required change |
|---|---|
| Framebuffer/pitch | LD/engine/build.h:16-19 fixes XDIM/YDIM=320/200 and maxima 640/480. engine.c:2193-2214 pins linear mode, frameplace and vline stride=320. shared_sdl.cpp:20,52-56 has a fixed 640*480 buffer and permits only historical modes. Use typed host addresses and dynamic width/height/pitch/target storage; this also requires the roadmap's pointer-width foundation. |
| Row lookup / primitives | LD does **not** have a production ylookup[] row-address abstraction: it uses mul320 at engine.c:1621,2141,3362,4038,4265,4335 etc.; rotatesprite uses y1*320 and pitch=320 (:6846-6847). primitives.c:217 embeds 320; :285 already accepts vline stride. Build/src/engine.cpp:2139-2189 shows the modern ylookup/bytesperline precedent. Introduce target.rowOffset[y]=y*pitch and migrate every linear path, including masks/translucency/heightmap/HUD, rather than adding a token ylookup while leaving constants. The ylookup comment at LD engine.c:6185 is in planar text code, not a working dynamic-pitch implementation. |
| View projection/capacities | engine.c:233-234 recenters horizon around YDIM/2; :2087-2089 uses 160/320 projection constants; :6494 makeradarang, :6516 setview use 320 scale, YDIM and fixed row offset. Arrays at :32,48-77,104 and short smost counts need checked runtime capacities/overflow handling, not just larger defines. Floor sprites also embed XDIM in projection/clipping (:3609,3692,3717). |
| Gameplay math sharing constants | engine.c:2815-2816 getangle uses the original radarang/XDIM table. Do not resize that table or change numerical results as a side effect of render FOV changes. Separate original gameplay angle math from dynamic projection tables. Player horizon and shooting math (player.c:172-175) remain historical units. |
| HUD/view bounds/capture | menues.c:486 vscrn uses margins against 319/199; game.c:1370 permanent overlay uses those bounds; displaystatus :1785-1855 and player.c:285-499 use authored coordinates. engine.c:2596-2688 PCX capture assumes 320/200/64000; :6738-6770 rotatesprite clips to 320x200. Keep a deliberate 320x200 UI coordinate space but map it into the actual target; generalize screenshots and clipping. Planar 640x350/480 map/editor code is a distinct legacy target, not proof of high-resolution 3D support. |
| Subviews | premap.c:730-755 COPY_CAMERA_WINDOW reads pitch 320, copies 96 bytes per row in eight-row blocks, redraws/recopies to orient the tile; setview uses 95 endpoints. Use a scoped render target with explicit pitch/orientation. Retain 96x96 source art resolution initially, even when the main world is high resolution. Restore view, clip arrays, palette and effect-feed ownership across every subview. |

For Hor+, define the FOV setting at the calibrated base display aspect A0:
H(A)=2*atan(tan(H0/2)*A/A0). This preserves vertical coverage while adding
horizontal world coverage. A is the pixel-aspect-correct display aspect, not
320/200 by itself. Leave command yaw, gameplay horizon, hitscan and getangle
unchanged; center/bottom-anchor the virtual HUD separately.

**Tile 49 rings (not a screen-space sine filter).** menues.c:502-624 builds
integer radial offset lists and adds up to four new drops per invocation, capped
at 16, with alternating signed amplitudes from lavadropsizlookup. It ages and
removes radius >10 drops, wraps on a 128x128 torus, copies wrapped neighbors,
strips palette bank bits, adds seven neighbors plus a phase-dependent ramp
with unsigned-byte wrapping, shifts that sum by three, and adds palette bank 64. Preserve integer arithmetic, palette range, UV/world
period and logical phase. Main-screen resolution must not multiply the drop
count, radius, amplitude or RNG calls: these are texture-texel quantities.
Polymost can upload the same indexed dynamic tile once per changed logical
generation; no new fluid simulation or lighting is needed. The unused extern
update_ripple_tile in global.c:163 is not an implemented additional ripple pass.

**Tile 572 reflection.** game.c:1333-1357 scans columns x=0..319, rows 99..199.
Runs of framebuffer index 255 start sampling one row above the run, then move
the source upward one row per destination row. The low five source bits become
a blue/green palette ramp via +96-(run>>1), with out-of-range or run>63 filled
with 96. This reflects the already-drawn view only within marker pixels after
drawmasks; it is not a reflected 3D camera or a heightmap. Run and source state
carry across columns. Preserve in-place scan/sample order where it is observable.

**R6:** docs/lameduke/RECON_FEEDBACK.md:86-113 proves the original loads *src
before the run>63 test. Long marker spans can read above the framebuffer; run
beginning at row 99 faults by its 100th sample. The reported native line 1341
is from an earlier revision; the current load is game.c:1346. A future isolated
fix should test run>63 before reading/advancing the now-unused source, emit 96,
and retain valid samples and cross-column continuity. Do not reset run per
column, pad the framebuffer, or change gameplay. The previous deferral remains
in effect: this audit does not implement the fix. Reuse the bounded oracle and
guard-page harness under D:/Prog/LameDuke32/obj/lameduke/water-crash/ when that
change is authorized for implementation.

For higher resolution, define effect coordinates in original logical units:
row 99, one-row reflection steps, 63-row fade distance and any authored ripple
period/amplitude must scale by vertical pixel density; horizontal periods scale
by horizontal pixel density. Use normalized logical run distance rather than
counting every high-resolution pixel as a new historical row. Keep the
reflection's authored midpoint/start behavior; moving it to a physically correct
water plane/horizon is a separate visual change. Widescreen reveals extra
columns rather than stretching the central image. Choose and capture an explicit
continuation rule for cross-column runs in the extra columns; exact replication
at 320x200 is mandatory, while higher-resolution sampling is a documented
presentation adaptation. There is no existing sine ripple amplitude/period in
this reflection routine to arbitrarily amplify.

For Polymost, render an indexed scene plus a tile-572 coverage mask, then perform
the bounded sampling/ramp pass before palette conversion and HUD drawing.
Account for opaque marker 255, sky/mask/translucent ordering and cross-column
dependencies; a normal parallel reflection shader is not automatically equivalent
to the original in-place scan. A prefix/compute or bounded CPU compositor over
the actual high-resolution target is acceptable if equivalence is demonstrated.
This is distinct from a hidden legacy world render to consume RNG.

**Heightmaps:** floorstat bit 2 dispatches grouvline (engine.c:538-544), which
walks a wrapping 64x64 grid, samples height from floorheinum's tile, computes
z=floorz-(sample<<8), and draws shaded vertical slabs from floorpicnum
(:4299-4440). Its pitch, projection and clipping must become dynamic without
changing world heights/grid period or the gameplay world. This is not the modern
heinum slope formula. Polymost needs explicit step/slab geometry or a matching
heightfield ray/surface pass, including occlusion and masking; a smooth bilinear
mesh would alter the silhouette. Add a synthetic v5 fixture because map loading
all 29 original maps provides no coverage for this flag.

## 4. Ordered implementation and acceptance gates

| Order | Implementation | Required acceptance evidence |
|---|---|---|
| 1. Freeze references | Keep exact original DMO frame/cursor/clock/IRQ schedules (tools/lameduke/replay_schedule.py:1-8). Instrument effect boundaries, RNG domains/call counts, selected sprite order, tile-use feed, sound requests/completions and before/after world/actor fields. Capture indexed pixels AND palette. | All 83 classifications/schedules stay as documented, and native baseline comparisons remain exact after permitted pointer normalization. Add branch fixtures from the inventory, including negative actions, offscreen walls, camera clamp, repeated mirror/main sprite visits and no-resident-tile transitions. Do not widen cosmetic masks. |
| 2. Extract logical effects before changing viewport | Split effect progression, immutable render inputs and presentation caches. Provide one deterministic logical-frame event with the old sequence: prior tile feed -> wall/lava and mirror subview effects -> camera counter/ownership/subview effects -> camera clamp -> main visibility/sprite effects -> weapon/quote/pause/audio intent, as applicable to that profile. Keep per-visit order and actor metadata writes. | Under the old reference schedule, extract-and-replay event traces must equal the pre-extraction state at every simulation return. No framebuffer rasterization is necessary to apply events. Catch-up updates and frames with no simulation update must retain the original profile's event placement. |
| 3. Resolve visibility dependence explicitly | Separate deterministic logical visibility/tile-use from actual output viewport/cache residency. Extract a bounded geometry/clip/tile visitation query at the historical 320x200 projection (including 96x96 subviews and overlay tile-use), preserving the old candidate order and previous-frame feed. It must not run a second rasterizer or maintain a second world. Actual display visibility can then vary freely. | Compare the extracted query's selected sprites and effect-relevant gotpic/discovery events against observed classic traversal on every corpus frame and adversarial occlusion fixture. If exact visitation requires additional clipping detail, implement/test that detail before declaring the boundary complete. A generic frustum test or ticking all actors is insufficient. Document any unavoidable semantic change with raw counterexamples; it cannot silently replace reference-profile behavior. |
| 4. Set native schedule and logical audio contract | Original DMO playback retains recorded effect events/schedule. Native commands use a fixed logical effect event before each existing four-tic live update, matching ld_game.c:174 then :201; pause/menu events use an explicit logical UI clock. Only this event advances state; extra draws do not. Schedule logical voice allocation/stealing/completion independently of host callback polling; device pan/mix remains presentation. | Same commands and event profile give identical full canonical state/RNG under zero, one, repeated and skipped displays. Voice-32 train fixture with muted/unavailable/restarted devices must preserve passenger motion. Save/load continues active camera, shell, lava RNG, wall, quote and sound state. Do not claim different historical effect schedules produce identical states. |
| 5. Isolated bounded-water correction | When taken up for implementation, fix only the R6 dead sample and cover bounds/order before scaling the effect. | O0/O2 guard pages, run lengths 0/1/63/64/100+, row-99 start, full bottom marker region, cross-column continuation, nonmarker resets and reduced viewport: no invalid reads; exact old output for defined samples and 96 for dead-sample tail. Preserve the original bug evidence. |
| 6. Milestone 5: actual software resolution | Introduce dynamic target dimensions/pitch/row lookup and buffers; migrate every raster primitive, sprite, heightmap, copy, HUD and capture path. Preserve the explicit classic profile. Introduce calibrated Hor+ projection and virtual HUD coordinates. | Render at 320x200 classic, 640x400 logical, 640x480 square-pixel 4:3, 1280x720/1920x1080 and ultrawide, with odd widths and padded pitch. Guard regions stay intact; no 320 indexing remains outside named classic/UI units. Fine geometry gains actual raster detail. Correct pixel aspect is verified against reference captures rather than assuming the later Build 1.25 correction matches LD. |
| 7. Milestone 6 prerequisite | Snapshot v5 render state at logical boundaries; interpolate only presentation copies, with stable identities and reset on load/teleport/reuse. Keep interpolation alpha out of collision/CON/RNG and sound semantics. | State hashes identical at 15/30/60/144/240 FPS, jittered pacing, catch-up stalls, minimized/paused and draw-disabled runs; compare every simulation step, not just final state. Test moving sectors, elevators, camera changes, wraps and sprite deletion/reuse. Pure presentation changes no authoritative or effect-feed bytes. |
| 8. Milestone 7: adapted Polymost | First v5 opaque/masked walls, sprite orientation and sky packets; then palette/shade/translucency; then camera/fake mirror targets, tile-49 updates, tile-572 compositor and heightmaps. Reuse shared GL/texture/platform code with existing consumers kept buildable. Support software and hardware as explicit backends. | Reference camera geometry, both neighbor pairs' data preservation, byte flags, portal clipping, masked/translucent ordering and heightmap silhouettes all pass dedicated scenes. Renderer switch and GL resource/device recreation leave canonical state and logical effect events unchanged. No repeated v5->v7 conversion, modern collision substitution or private platform fallback. |
| 9. Visual sign-off | Freeze capture cameras/tics, content hashes, logical profile, palette, viewport, aspect, HUD scale, backend/settings and indexed-image hashes. Keep raw 320x200 captures and aspect-correct display previews. | Classic 320x200 defined pixels must match the pre-change native reference, with only individually documented changes such as bounded R6. Compare high-resolution/Polymost composition against those references: same central framing and vertical FOV, Hor+ added sides, sprite rotations/flips, sky seams, camera orientation, ring speed/UV size, reflection palette/fade and mask edges. No universal GPU pixel-equality claim; record bounded raster differences separately from geometry/palette defects. |

Minimum visual set: L1 camera/forcefield and cyclic walls; L2 screens;
L5 or M2 lava; N3 shark; L4 turret; O1 mirror plus water; N7 water; the reported
Hard Landing R6 viewpoint; synthetic heightmap, all sprite rotation modes,
parallax types, shade/palette/translucency ramps, overlapping masks and long
marker runs. Capture main and subview states, reduced/full viewport, look-up/down,
4:3 and widescreen. The historical look includes its coarse camera tiles,
palette arithmetic and fake reflections; smoothing or physically different
effects require their own opt-in presentation choice and reference evidence.

Research validation: source/log inspection plus read-only v5 asset inventory and
bounded original coverage-entry checks. No sources, assets, captures or reference
tree were changed; implementation and acceptance runs remain future work.

## 5. Implemented: milestone 5a effect boundary

Every authoritative write made while drawing a view now goes through
`game/render_effects.c` (`include/ld_render_effects.h`). Each write happens
at its historical point and in the historical order, including the mirror
and camera subviews. The classic raster is read-only with respect to game
state:

* It draws from per-view copies (picture, palette and cstat) of the values
  that the same frame's effects wrote.
* It reports tile use, automap discovery and the ordered visible-sprite
  candidates as explicit visibility records, which the effect module
  applies.

The classic traversal is still the visibility source; replacing it with a
logical query is 5b. Normal frames draw each view once and keep no event
log.

### Event catalogue

| Event | Inputs and state changes |
| --- | --- |
| Wall | Visits each registered non-mirror wall in list order. Advances the four cycling picture groups, remembers and restores screen pictures through animwall.tag, and advances active forcefield panning, frame, tag and cstat. Keeps the 860 group's original 859 wrap test. |
| Lava | Advances the tile-49 pixels, active drops, radii and frame counter. Eligibility comes from the prior tile-use feed and ART residency at the call site. |
| Clear tile feed | Clears tile 49 and applies the historical 0xeb mask to the byte holding tiles 570 and 572. |
| Camera screen | Advances the selected viewscreen's tagged actor cell zero, resets it at 11, and adopts the viewer's camera owner when present. A refresh still requires an owned screen and Manhattan distance below 2048. |
| Camera horizon | Clamps the selected main camera sprite's yvel to 0..199 and returns the horizon for drawing. |
| Clock | Freezes totalclocklock at each main, mirror and camera drawrooms entry. ART animation within the view uses the copied clock. |
| Visibility and tile used | Merges the classic rooms and masks records into gotpic and the automap discovery bits. Single overlay calls report their tile uses at the original mark. Candidate sprites are separate from the automap's discovery bits. |
| Visible sprites | Takes the unsorted candidate indices and view angle in traversal order. Applies CON rotation flags, shell counter and flags, and the shark, 263/264 and turret flags. Shell art uses the old counter. Its actor-cell increments keep their original provenance operations. |
| Sprite palettes | Publishes the historical spritepal prefix after collection, candidate animation and mask sorting/compaction. Canonical traces observe this array. The renderer uses the draw palette copy. |
| User quote and player quote | Each active timer decrements at its own display site, in chat-then-help order. |
| HUD pulse and pause | HUD captions and menu text use the advanced pulse phase. The pause sign advances its own phase by 348 and caps it at 8192. |
| Weapon visibility | Resets the engine visibility byte from ud.visibility and raises it at BULLET stage 5. The next room pass snapshots that byte. |
| Sound request, allocation and completion | Knuckles and pistol reload stages call the existing positional sound path at their original sites. Successful allocations and device completions update the logical voice table through the effect module. Replay applies the recorded logical outcomes. |

Wall and lava events take every random draw through the same counted entry
and the shared DOS-compatible libc stream. The event replay repeats those
draws in order and checks the count as well as the resulting RNG state.

### Order and draw data

1. Displayrooms handles the 2D map case first. The 3D path can mark a tile
   for the view-border overlay before it starts the wall list.
2. Animatewalls latches mirror eligibility and conditionally advances lava.
   It walks the wall list in registration order. The first eligible mirror
   runs its complete subview inside that loop. The feed clears after the loop.
3. Animatecamsprite applies its counter and ownership effect before any
   nearby camera subview. Displayrooms then applies the main camera horizon
   clamp if the selected view is a camera.
4. Each 3D view freezes the ART clock and captures the wall draw fields as
   they stand on entry. Drawrooms publishes tile use, wall discovery and
   the ordered sprite candidates. Candidate processing produces picture,
   palette and cstat copies. Drawmasks keeps those copies together while
   sorting and compacting and publishes its own tile use and sprite
   discovery. A sprite can advance once per visit across several views.
   Camera and mirror targets retain their original 96x96 copy and rotation.
5. The water compositor uses the tile use captured after the wall feed
   reset, including the camera subview. The camera caption or weapon and
   HUD calls then run as scheduled. In live play the pause draw and input
   commands retain their historical positions around simulation. Positional
   panning and presentation retain their live and attract order.

The draw-path write audit also found the canonical sprite palette array and
the engine visibility byte. Map and cache initialization still populate
their own state at level entry. Renderer traversal scratch, clipping,
sorting, framebuffer and camera tile pixels remain presentation data.
Input and menu commands retain their existing owners. Present-time event
polling can deliver logical audio completions through the effect module.


### What still couples presentation to state (input to 5b)

Classic scan order, clip visitation and mask drawing still determine:

* the ordered actor visits, the tile-use feed and automap discovery, which
  can differ inside the 96x96 subviews;
* lava and first-mirror eligibility, which also depends on the previous
  frame's tile use and on current ART cache residency;
* the tile-572 reflection, which uses the camera and main-view tile-use
  records.

Logical audio allocation and completion still follow the device path,
including event polling at presentation time.

The render-coverage probe measures today's coupling. It changes only the
presentation on 18 recordings (all 8 shipped plus 10 additional) and
compares canonical state:

| Presentation change | Recordings that diverged | Earliest divergence |
|---|---:|---|
| One extra view draw per frame | 15/18 | Cursor 0, via wall animation and the shared RNG |
| Every other view draw skipped | 18/18 | Includes actor counters and the frozen clock |
| Smaller view window | 7/18 | Sprite cstat and lava RNG |
| Full classic window | 0/18 | — |

The report is `obj/lameduke/lane-notes/render-coverage.md`. These numbers
are the 5b baseline. They describe the historical coupling and are not a
regression.

### Coverage and fixtures

`tools/lameduke/render_coverage.py` instruments copies of the render-path
sources with 754 branch and write counters. 196 of them are never reached
by the 83 recordings, and 117 remain after the fixtures. Unreached paths
include automapping, heightmap `grouvline`, stereo and some clipping
branches.

`tools/lameduke/render_fixtures.py` adds 13 deterministic fixture groups:
rotations, sprites, cameras, walls, mirrors, a synthetic heightmap sector,
long tile-572 marker runs, UI, audio and the tile-use feeds. Each group
records canonical state and a classic framebuffer hash. All 13 match
between the pre-5a and post-5a builds.

## 6. Implemented: milestone 5b presentation-independent gameplay

### Logical visibility

Render effects now get their visibility from a logical pass instead of
from whatever the presentation draws. The pass:

* runs the classic rooms and masks traversal at the historical 320x200
  projection, using one shared traversal implementation with a no-pixel
  mode rather than a second rasterizer;
* takes its view window from the screen-size rectangle that `vscrn`
  computes from gameplay state, never from the actual output window;
* handles the mirror and camera views at their historical 96x96
  windows and positions;
* stops each leaf before sampling textures or writing pixels, while still
  running the clipping that tile-use and automap decisions need.

On the reference window its records equal the classic draw's records on
every corpus frame.

### Logical ART residency

The lava (tile 49), mirror (570) and reflection-marker (572) effects used
to require the tile to be resident in the physical ART cache. An
instrumented run of the whole corpus measured this:

| Tile | Loads before the first frame | Eligible checks | Checks resident | Evictions after load |
|---|---:|---:|---:|---:|
| 49, lava | 81 | 4,356 | 4,356 | 0 |
| 570, mirror | 6 | 151 | 151 | 0 |
| 572, reflective markers | 12 | 101 | 101 | 0 |

The gate is now a logical latch. Level precache or an authoritative
tile-use event sets it, and only an ART cache initialization clears it.
Raster loads and ring evictions no longer affect gameplay. Lava and the
first mirror still consult the previous frame's tile-use feed, and the
572 decision still applies the historical `0xeb` clear.

### Split frame

`displayrooms` is now two steps:

1. `ld_view_logical_frame` applies every effect once, fed by logical
   visibility. HUD, weapon, caption, chat and pause effects are included,
   and the frame captures ordered draw commands for them. Lava advances
   its drop list and wave field logically.
2. `ld_view_present` draws captured snapshots at the actual window. It
   can run any number of times and never writes authoritative state.

Live play runs one logical frame per four-tic update. Demo, attract and
map-return paths keep their historical logical placement.

Three CLI test modes change only the presentation: `--present-extra N`,
`--present-skip K` and `--present-window x1,y1,x2,y2`.

### Logical audio

Sound voices follow the original MultiVoc rules. There are four voices.
Sound 32 has priority 255 and every other sound has priority 0. When all
four are busy, the first active voice with the lowest priority is stolen,
so ties steal the oldest.

Completion runs on the simulation clock: before actors and effectors
move, voices age by that update's tics. Each sample's duration is the
ceiling of its VOC data length divided by its encoded rate, converted to
120 Hz tics and accumulated in 32.32 fixed point. Authored infinite
repeats loop until stopped. SUBWAY, sound 32, is one of them.

The audio device only mirrors the logical voices, so device completion,
muting, absence and restarts no longer reach gameplay.

The DOS reference captures ran without a sound device, so no voice was
ever allocated. Headless DOS replay therefore uses an explicit silent
reference profile that keeps the recorded `ud.SoundToggle` byte.
[AUDIO.md](AUDIO.md) has the evidence and details.

### Remaining presentation history (not gameplay)

The framebuffer, the raster ART cache and the camera textures are
presentation history. A skipped draw can leave an older camera texture
or different background pixels for a later compositor. This never
reaches the canonical state.

## 7. Implemented: milestone 5c modern software renderer

The classic software renderer now draws natively at any resolution and
aspect ratio. One runtime render target, with its size, pitch, row lookup
and runtime-sized clip buffers, replaces the fixed 320x200 framebuffer in
every raster path. The classic 320x200 profile remains the default and is
pixel-identical to earlier builds. Gameplay is untouched: the logical
frame keeps the historical projection and window, and only
`ld_view_present` and the raster changed.

The shared SDL presenter gained `sdl2PresentSoftwareAspect`, which
letterboxes to the correct display aspect. `sdl2PresentSoftware` is
unchanged, and the other ports still build. Three CLI options were added:

* `--resolution WxH`, the render target size;
* `--fov DEG`, the horizontal field of view at 4:3;
* `--screenshot-at CURSOR PATH`, a screenshot at a demo cursor.

### Projection and FOV

`H0 = 90°`. The v5 wall transform rotates `(xp,yp)` into view space and clips at `xp = ±yp`. At 320×200 the projection is `x = 160 + 160*xp/yp`, giving `tan(H0/2) = 1`. The classic display aspect `A0` is 4:3 with 5:6 pixel width to height.

The presentation uses the separation in Build's `videoSetCorrectedAspect` and `renderSetAspect` in `source/build/src/engine.cpp`, and the half-angle tangent multiplier in `G_DrawRooms` in `source/duke3d/src/game.cpp`. The equivalent viewing range is `tan(Hsetting/2) * A/A0`, with `A = width/height` for square-pixel output. The effective horizontal angle is twice the arctangent of that range. The projection's vertical scale follows the target height and the FOV zoom. At the same FOV setting, a wider target adds horizontal coverage at the same vertical scale. A reduced view applies the original proportional projection zoom to its virtual margins.

The gameplay horizon, yaw, sprite-discovery pass and `getangle` table use the classic projection. The parallax angle table for the presentation uses the actual focal length. `--fov` is expressed at 4:3 and accepts 30–150°. `--screenshot-at` takes a demo command cursor and saves the first presented frame at or after it.

### Virtual UI anchors

UI coordinates remain authored on a 320×200 canvas. Mapping fits its 4:3 display rectangle uniformly in display space, then converts each axis to target pixels. Anchors follow the display-space convention of `sbarx`, `sbarxr` and `sbary` in `source/duke3d/src/sbar.cpp`.

| Element | Anchor |
| --- | --- |
| Weapon, hands and muzzle effects | Centered at the bottom of the view, with the authored viewport clip and shrink behavior |
| Status bar, meters, health and ammunition | Centered at the bottom of the target |
| Score and inventory | Left of the target |
| Chat and help captions | Bottom-left of the target |
| Camera frame corners | Left and right of the view, with the lower corners bottom-anchored |
| Demo camera icon | Bottom-right of the target |
| Menus, pause and other UI | Centered in the authored canvas |

### Effects and classic compatibility

- Tile 49 remains a 128×128 texture simulation. Output density governs raster sampling. The drops, animation phases and texture updates keep their historical cadence.
- Tile 572 starts at `round(99 * target_height / 200)`. After `n` consecutive marker samples, use `1 + floor(n * 200 / target_height)` as the logical run distance. Each native destination row samples one native source row upward, so the step and fade remain in logical units. The ramp remains `(source & 31) + 96 - (distance >> 1)`, bounded to the historical palette range. Runs beyond 63 logical rows and out-of-range source rows return 96 before accessing the source. This removes the R6 dead load.
- Columns sample the corresponding scene ray at native density, with no horizontal warp. Scan left to right and top to bottom inside each column. If a marker run continues at the column boundary, carry the source column and vertical distance from the preceding column. Apply that rule throughout the output, including the added side columns. A non-marker resets the run. This retains the original in-place sample order at classic resolution.
- The authored 96×96 camera and mirror tiles retain their copy and rotation sequence. High-resolution renders sample the tile through the same raster as other ART.
- The heightmap keeps its 64×64 grid, tile heights and world-space stepping. Screen projection uses the native focal scale. A near-axis ray at 2560×1080 produced a fixed-point grid increment above 32-bit range. The adapted path computes the step and first crossing in 64 bits and saturates the values stored by the walker. A zero component has no reachable crossing. Slabs are clipped in native rows.
- Classic vertical texture sampling rounds non-power-of-two tile heights up. The guard reproduced a historical read of byte 1549 from the tile 736 origin, beyond its 1536-byte extent. Classic keeps those bytes where the sample lies inside the checked ART allocation. Detached proof tiles and high-resolution tiles use bounded sampling, and high-resolution column sampling wraps by the authored height. Making the classic path wrap at the tile boundary would be a visual change for the supervisor to decide separately.

### Fixed-dimension audit

Production audit command

    git grep -n -E '\b(320|200|XDIM|YDIM|MAXXDIM|MAXYDIM|mul320|64000)\b' -- source/lameduke ':!source/lameduke/tests'

| Remaining occurrence | Justification |
| --- | --- |
| `include/ld_host.h` classic width and height | The named target profile, historical logical projection and virtual UI dimensions |
| `platform/main.c` help strings containing `320x200` | CLI description of the classic default and virtual window input |
| `game/player.c` value `320` | Historical change to player Z velocity |
| `game/savegame.c` value `200` | Historical saved-horizon validation |
| `tests/render_fixtures.c` classic extents, row indices and horizon case | Original indexed-image oracle, reflection inputs and historical camera values |
| `tests/sdl_input.cpp` classic extents | Explicit classic source in presenter and palette tests |
| `tests/player_rays.c` and `tests/audio_integration.cpp` value `200` | World Y coordinates and a sleep duration |

The old `XDIM`, `YDIM`, `MAXXDIM`, `MAXYDIM`, `mul320` and production `64000` literals are absent. `frameplace` remains as a base-address alias for the external classic fixture harness. Production drawing uses the target. The VGA map's 640×350 and 640×480 addresses belong to its planar compatibility modes.


### Reference captures

`obj/lameduke/renderer-captures/index.html` holds the reference captures
at 320x200, 1280x720 and 2560x1080. The scenes are:

* L1 camera screen and forcefield;
* L2 screens;
* M2 lava;
* O1 mirror and water;
* N7 water;
* N3 shark;
* L4 turret;
* a synthetic heightmap;
* HUD and menu.

`tools/lameduke/capture_scenes.py` and `capture_scenes.json` hold the
reusable scene catalogue and the contact-sheet tool for later renderer
work.

