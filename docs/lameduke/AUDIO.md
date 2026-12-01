# Logical audio and host playback

`sounds.cpp` owns the four logical voices. Sound 32 has priority 255;
other requests use priority zero. The oldest lowest-priority voice can
be replaced when the request has at least its priority. The per-ID count
rejects a fourth request. It follows the original guarded decrements on
completion, replacement and explicit stop, including the extra decrement
performed by `stopsound`. Panning follows the latest handle and emitter.

The logical clock advances voices by the simulation's `synctics` at
120 Hz. VOC data blocks and finite repeats contribute to a 32.32 tic sum,
rounded up once for the full sample. Authored indefinite loops persist
until stopped or the level changes. The single SUBWAY loop lasts 189 tics.
Effector 14 tests logical sound 32 and can lower a passenger by 1,024 when
it starts the voice at zero locator distance.

`sounds_device.cpp` mirrors the active voices through shared AudioLib.
The S key controls allocation and stops current voices when disabled.
Device volume, unavailable output, restart and load leave the logical
countdowns independent. Restart and load can replay sample attacks.
Native saves store voice order, handles, time and panning fields without
device handles.

The DOS replay profile preserves the recorded toggle and suppresses
allocation. DOS TaskMan's physical MIDI timing is a separate observation
from the native live clock. See [compatibility](COMPATIBILITY.md) and
[audio verification](VALIDATION.md).
