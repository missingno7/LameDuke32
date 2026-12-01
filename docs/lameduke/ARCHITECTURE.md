# LameDuke32 architecture

`lameduke` and `lamemapster32` use the shared Build engine, video, OSD and VFS.
The game uses the shared MACT controls and AudioLib devices. Compatibility
branches in Build use `ENGINE_19941230`. The native game and editor keep
their own startup content and configuration.

| Module | Responsibility |
|---|---|
| `lameduke.cpp`, `init.cpp`, `paths.cpp`, `config.cpp` | Process entry, startup, content and profile selection, cfg persistence |
| `game_loop.cpp`, `input.cpp`, `menus.cpp`, `osdcmds.cpp` | Live pacing, input, menus and console commands |
| `game.cpp`, `actors.cpp`, `player.cpp`, `sector.cpp`, `premap.cpp` | Gameplay, level entry, actors, collisions and sector effects |
| `gamedef.cpp`, `gameexec.cpp`, `actor_state.cpp`, `world_ref.cpp` | CON compiler/interpreter and typed identities for bytecode, actor cells and geometry fields |
| `view.cpp`, `render_effects.cpp` | Logical traversal, effects and screen presentation |
| `sounds.cpp`, `sounds_device.cpp`, `text.cpp` | Logical voices, AudioLib devices, song and quote identities |
| `engine_1994.cpp`, `v5_io.cpp`, `legacy_math.h` | Historical Build boundary, wire records and defined 32-bit arithmetic |
| `demo.cpp`, `canonical_trace.cpp`, `presentation_writer.h`, `savegame.cpp` | Replay, test streams and portable saves |

Headers expose each module's functions and state. `global.h` declares the
shared gameplay globals defined in `global.cpp`. Editor content and commands
use their own translation units alongside the game.

Live simulation runs at 30 Hz from a 120 Hz clock. Recorded demos preserve
their effective eight-byte commands, authored tics and effect order. The
logical view advances game-affecting effects, discovery and tile use. Display
and interpolation can run at other rates. See [render effects](RENDER_EFFECTS.md)
and [portable state](PORTABLE_STATE.md).

The opt-in `lameduke-reference` target builds the independent reconstruction
under [tools/lameduke/oracle](../../tools/lameduke/oracle). The product and
oracle share the v5 wire schema and presentation record writer.
