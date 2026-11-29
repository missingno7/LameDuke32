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
/* Final process teardown, after devices stop; device reinit keeps this host alive. */
void ld_audio_release_host(void);
void *ld_audio_window_handle(void);

int ld_fx_setup_card(int card, void *device);
int ld_fx_init(int card, int voices, int channels, int bits, unsigned rate);
int ld_fx_shutdown(void);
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
