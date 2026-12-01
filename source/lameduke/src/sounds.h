#pragma once

#include "gamestructures.h"

namespace lameduke
{
/* Sized native boundary; the shared AudioLib keeps its own public ABI. */
void S_Init(int enabled);

enum { LD_SOUND_VOICE_LIMIT = 4 };
/* Select the silent DOS replay profile before entering its level. */
void S_SetReferenceSilent(void);
/* Advance at the simulation's lockclock update, before any sound consumers. */
void S_AdvanceVoices(unsigned tics);
/* Gameplay stop for level entry and the S-key toggle. */
void S_StopAllVoices(void);
/* Recreate device playback for the current logical voices. */
void S_RefreshDeviceVoices(void);

int S_ShutdownFX(void);
int S_FXDeviceActive(void);
void S_SetFXVolume(int volume);
int S_PlayDeviceVoice(char *data, uint32_t length, int pitch, int angle,
                      int distance, int priority, uint32_t sound_id);
int S_PanDeviceVoice(int handle, int angle, int distance);
int S_StopDeviceVoice(int handle);
void S_StopDeviceVoices(void);

int S_MusicDeviceActive();
void S_RestartLevelMusic();
int S_ShutdownMusic(void);
void S_SetMusicVolume(int volume);
void S_PauseMusic(void);
void S_ContinueMusic(void);
int S_StopMusic(void);
/* The caller keeps MIDI bytes stable until stop/shutdown, including the worker. */
int S_PlayMusic(unsigned char *data, uint32_t length, int loopflag);

#define NUM_SOUNDS 39

#define LD_SOUND_LOOP UINT32_MAX

struct LogicalVoice {
    int32_t handle;
    uint32_t remaining;
    uint8_t sound, angle, distance;
};

struct SoundSnapshot {
    struct sound_voice latest[NUM_SOUNDS];
    struct LogicalVoice active[LD_SOUND_VOICE_LIMIT]; /* Oldest first, zero handles at the end. */
    int32_t last_handle;
    uint8_t toggle;
};

char *bootleg_cache_alloc(int32_t size);
void bootleg_cache_pop(void);
void init_bootleg_cache(void);
void S_CaptureVoices(struct SoundSnapshot *state);
void S_RestoreVoices(const struct SoundSnapshot *state);
int S_ValidateVoices(const struct SoundSnapshot *state);
void loadsounds(void);
void pan3dsound(void);
void playmusic(const char *fn);
void spritesound(short number, short source);
void stopsound(short num);
void xyzsound(short num, short i, int32_t x, int32_t y, int32_t z);
} // namespace lameduke
