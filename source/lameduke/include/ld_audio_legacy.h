#ifndef LD_AUDIO_LEGACY_H
#define LD_AUDIO_LEGACY_H
#include "ld_audio.h"

/* Rename only the historical caller's API, never shared AudioLib exports.
 * Playback calls use explicit native data lengths in sounds.c. */
#define FX_SetupCard ld_fx_setup_card
#define FX_Init ld_fx_init
#define FX_Shutdown ld_fx_shutdown
#define FX_ErrorString ld_fx_error_string
#define FX_SetCallBack ld_fx_set_callback
#define FX_SetVolume ld_fx_set_volume
#define FX_Pan3D ld_fx_pan_3d
#define FX_StopSound ld_fx_stop_sound
#define FX_StopAllSounds ld_fx_stop_all_sounds
#define FX_SoundActive ld_fx_sound_active
#define FX_VoiceAvailable ld_fx_voice_available
#define MUSIC_Init ld_music_init
#define MUSIC_Shutdown ld_music_shutdown
#define MUSIC_ErrorString ld_music_error_string
#define MUSIC_SetVolume ld_music_set_volume
#define MUSIC_Pause ld_music_pause
#define MUSIC_Continue ld_music_continue
#define MUSIC_StopSong ld_music_stop_song
#endif
