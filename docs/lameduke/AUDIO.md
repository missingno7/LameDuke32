# Native audio and historical sound semantics

The game now uses the shared NBlood AudioLib for VOC mixing/decoding and MIDI
sequencing. This is the modernized Apogee library used by Rednukem, NBlood,
PCExhumed and EDuke32, with native output drivers. LameDuke does not need a
second independently maintained sample mixer or MIDI sequencer.

## Causes found in the bootstrap backend

The former `platform/audio.c` decoded VOC blocks 1/2/3/9, but skipped repeat
begin/end blocks 6/7. Eight files in the game's sound table contain an
infinite `0xffff` repeat: DOOR2, DRIPPING, ELEV2, JETPAKI, ONBOARD, REACTOR,
SUBWAY and WATERFAL. COPTER also has one, but is not a name in that table.
Their authored repeated span therefore played only once. For example, a
reactor starts its sound once when the player enters range; it does not ask
for a replacement after that span incorrectly ends. The original and shared
AudioLib VOC parsers both implement these repeat blocks.

The bootstrap also opened a waveOut stream for every individual voice start.
When all four voices were busy, it always reset slot zero, disregarded
priority, and omitted the displaced sound's callback unless it had already
finished naturally. `xyzsound` increments a sound's count on a successful play
and refuses a fourth copy. Lost callbacks could leave that count stuck and
suppress later sounds. Original ASS calls its callback on voice steals and
explicit stops, and selects the first lowest-priority active voice when the
incoming priority is sufficient. The replacement keeps these rules.

These are confirmed source/data defects in the port, not new reconstruction
logic defects. Device-open latency and the user's complete audible output
were not recorded, so no measured latency or waveform-equivalence claim is
made. The old MIDI path also requeued an entire song from a main-thread poll;
the replacement uses the shared MIDI sequencer and its native driver service.

## Native boundary

`ld_audio.h` is a sized C interface. Historical callers use `ld_audio_legacy.h`
to prefix their FX/MUSIC symbols; shared AudioLib exports retain their names.
Loaded VOC lengths are retained in the existing sound-file record. MIDI loads
retain the actual file length and fit the historical 40,000-byte buffer; the
adapter checks MIDI header/track extents before calling the shared parser.
The sequencer retains track pointers into those bytes. Native `playmusic`
therefore stops the old MIDI worker before loading into the reused game
buffer, and keeps the new bytes stable until the next stop or shutdown.
Historical cache allocation, emitter selection, sound numbers and scripts stay
in the game.

The shared runtime owns one persistent SDL PCM mixer and Windows MME MIDI.
The SDL2 capability profile selects AudioLib's existing PCM driver; the game
adapter no longer forces DirectSound. There is no alternate private mixer or
automatic private fallback. Effects keep the same historical voice adapter.
Output mixes at 44.1 kHz stereo, while each VOC retains its embedded sample
rate, pitch and repeat data. Four effect voices match the game's original
`FX_Init(..., 4, ...)` call; the library's pre-init default is not the game's
selected voice count. Sound 32 retains priority 255 and other game effects
priority zero. The compatibility adapter retains monotonically allocated
legacy handles and oldest-first minimum-priority replacement; modern slot
reuse and quietest-voice tie breaking must not leak into the old game API.

Mixer-thread completions only update native pending counters. The game thread
delivers `TestCallBack`; explicit main-thread stops and steals deliver it
synchronously, as the original ASS did. The original guarded decrement in
`stopsound` remains, including its two-decrement behavior when multiple copies
share one sound ID. No sound counter is rewritten from another thread.

Allocator, division tables, logging, mutexes and task support are real shared
host services. Division support is separated unchanged into `divsupport.cpp`
so linking it does not also import modern x86 buffer primitives that collide
with the historical engine's symbols. Windows and Apple source lists retain
those services in modern builds. FX/MUSIC devices may shut down and reinitialize
while the host allocator stays alive. The application owns that lifetime through
`ld_runtime_init`/`ld_runtime_shutdown`, including silent sessions; audio no longer
creates or destroys it. `ld_audio_reset` clears callback bookkeeping after both
devices stop. Device initialization rejects a missing application runtime.
The native window handle belongs to the shared SDL2 host, exposed through
`ld_window_handle` for the existing Windows MIDI integration.

Neither the output driver nor MIDI owns the game clock. Live play and default
attract playback use the established 120 Hz clock. Audible explicit `--demo`
playback also delivers one game tic per native pulse; silent controlled DOS
validation still calls the original timer handler. The original handler's
music-dependent six-update behavior is not a native device timer.

## Presentation choices and gameplay limits

The game supplies a 0–127 relative angle around a full Build-angle revolution.
The old ASS table masks it to 31, repeating its pan pattern four times per
revolution. Shared AudioLib consumes all 128 positions and has 128 attenuation
buckets instead of the old 16. The native port keeps this finer full-circle
mapping and the game's original angle/distance formulas. Resampling, smoothing
and the Windows MIDI synthesizer are native audio presentation choices, not
bit-exact Sound Blaster/OPL output. Original VOC assets and sequencing remain
the source material. A new launcher or sound-device UI is not introduced here.

Audio state is not entirely separate from gameplay. In effector 14,
`game.c` can set local `d=1` when sound 32 is absent, and later use `d` to lower
a passenger's Z by 1024. The distinction matters when its locator distance
would otherwise make `d` zero. Preserve that path and original voice counts,
priorities, handles and callback accounting; do not hide a position difference
as cosmetic. DOS differential captures used so far have audio disabled, so
their equality results do not certify sound-enabled DOS state equivalence.

The larger native link also exposed an original negative-sector adjacency
in four already-divergent extended routes. The collision queries now represent
`sector[-1]` as the original last-sprite byte view, rather than unrelated native
camera-buffer storage. See O5 in [RECON_FEEDBACK.md](RECON_FEEDBACK.md). This
keeps that memory relationship explicit and does not broaden comparison policy.

## Verification

`tools/build_lameduke.py --test-audio-assets DIR` uses the production bridge,
real SDL PCM/MME devices and a hidden test window. It asserts the selected PCM
driver is AudioLib's SDL driver and checks an authored
loop beyond three source-sample durations, queued natural completion on the
game thread, explicit stop/steal/stop-all accounting, four-voice priority
limits, stale/invalid handles, and MIDI position through play, pause, resume,
stop and device reinitialization. It does not record the desktop audio mix.
It also verifies that audio cannot implicitly initialize the runtime, that the
heap survives device shutdown/recreation, and that final runtime teardown is
idempotent. Common SDL builds now compile the extracted FX CVAR handler too;
its previously missing declaration of FX core initialization state is fixed.

Production runs can be tested with a hidden normal window and `--sound`.
`--headless` deliberately disables effects and music even when `--sound` is
present; a headless timing check is not an audible audio check. Earlier
original-startup timing receipts with `--headless --sound` only proved clock
behavior with that command-line flag. Their audio-coverage claim is corrected
in `VALIDATION.md`.
