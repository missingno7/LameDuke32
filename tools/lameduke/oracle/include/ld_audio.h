#ifndef LD_AUDIO_H
#define LD_AUDIO_H
#include <stdint.h>

/* Sized native boundary; the shared AudioLib keeps its own public ABI. */
#ifdef __cplusplus
extern "C" {
#endif
void ld_audio_init(int enabled);
void ld_audio_shutdown(void);
void ld_audio_poll(void);
/* Clear adapter callback state after both devices have stopped. */
void ld_audio_reset(void);

enum { LD_SOUND_VOICE_LIMIT = 4 };
/* Select the silent DOS replay profile before entering its level. */
void ld_sound_set_reference_silent(void);
/* Advance at the simulation's lockclock update, before any sound consumers. */
void ld_sound_advance(unsigned tics);
/* Gameplay stop for level entry and the S-key toggle. */
void ld_sound_stop_all(void);
/* Recreate device playback for the current logical voices. */
void ld_sound_refresh_device(void);

int ld_fx_setup_card(int card, void *device);
int ld_fx_init(int card, int voices, int channels, int bits, unsigned rate);
int ld_fx_shutdown(void);
int ld_fx_device_active(void);
char *ld_fx_error_string(int error);
int ld_fx_set_callback(void (*function)(unsigned long));
void ld_fx_set_volume(int volume);
int ld_fx_play_voc_3d(char *data, uint32_t length, int pitch, int angle,
                      int distance, int priority, unsigned long sound_id);
int ld_fx_pan_3d(int handle, int angle, int distance);
int ld_fx_stop_sound(int handle);
void ld_fx_stop_all_sounds(void);
int ld_fx_sound_active(int handle);
int ld_fx_voice_available(int priority);

int ld_music_init(int card, int address);
int ld_music_shutdown(void);
char *ld_music_error_string(int error);
void ld_music_set_volume(int volume);
void ld_music_pause(void);
void ld_music_continue(void);
int ld_music_stop_song(void);
/* The caller keeps MIDI bytes stable until stop/shutdown, including the worker. */
int ld_music_play_song(unsigned char *data, uint32_t length, int loopflag);
#ifdef __cplusplus
}
#endif
#endif
