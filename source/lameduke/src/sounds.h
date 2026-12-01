#pragma once

#include "gamestructures.h"

namespace lameduke
{
/* Sized native boundary; the shared AudioLib keeps its own public ABI. */
void ld_audio_init(int enabled);

enum { LD_SOUND_VOICE_LIMIT = 4 };
/* Select the silent DOS replay profile before entering its level. */
void ld_sound_set_reference_silent(void);
/* Advance at the simulation's lockclock update, before any sound consumers. */
void ld_sound_advance(unsigned tics);
/* Gameplay stop for level entry and the S-key toggle. */
void ld_sound_stop_all(void);
/* Recreate device playback for the current logical voices. */
void ld_sound_refresh_device(void);

int ld_fx_shutdown(void);
int ld_fx_device_active(void);
void ld_fx_set_volume(int volume);
int ld_fx_play_voc_3d(char *data, uint32_t length, int pitch, int angle,
                      int distance, int priority, uint32_t sound_id);
int ld_fx_pan_3d(int handle, int angle, int distance);
int ld_fx_stop_sound(int handle);
void ld_fx_stop_all_sounds(void);

int ld_music_device_active();
void ld_restart_level_music();
int ld_music_shutdown(void);
void ld_music_set_volume(int volume);
void ld_music_pause(void);
void ld_music_continue(void);
int ld_music_stop_song(void);
/* The caller keeps MIDI bytes stable until stop/shutdown, including the worker. */
int ld_music_play_song(unsigned char *data, uint32_t length, int loopflag);

#define NUM_SOUNDS 39

#define LD_SOUND_LOOP UINT32_MAX

struct ld_logical_voice {
    int32_t handle;
    uint32_t remaining;
    uint8_t sound, angle, distance;
};

struct ld_sound_snapshot {
    struct sound_voice latest[NUM_SOUNDS];
    struct ld_logical_voice active[LD_SOUND_VOICE_LIMIT]; /* Oldest first, zero handles at the end. */
    int32_t last_handle;
    uint8_t toggle;
};

/* Build's original absolute-value intrinsic (Build PRAGMAS.H). */

char *bootleg_cache_alloc(int32_t size);
void bootleg_cache_pop(void);
void init_bootleg_cache(void);
void ld_sound_capture(struct ld_sound_snapshot *state);
void ld_sound_restore(const struct ld_sound_snapshot *state);
int ld_sound_validate(const struct ld_sound_snapshot *state);
void loadsounds(void);
void pan3dsound(void);
void playmusic(const char *fn);
void spritesound(short number, short source);
void stopsound(short num);
void xyzsound(short num, short i, int32_t x, int32_t y, int32_t z);
} // namespace lameduke
