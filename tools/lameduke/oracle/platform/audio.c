/* Native game initialization for the shared NBlood AudioLib backend. */
#include "ld_audio_legacy.h"
#include "../game/records.h"
#include <stdio.h>

extern int ld_headless;
extern char option[];
extern struct user_defs ud;
extern struct fx_device fx_device;
extern int sound_device_map[];
extern void loadsounds(void);
static int music_output_active;

void ld_audio_init(int enabled)
{
    /* The S key controls logical effects even in a silent native session. */
    option[1] = 1;
    option[2] = music_output_active;
    loadsounds();
    if (!enabled || ld_headless)
        return;

    int device = sound_device_map[(unsigned char)option[1]];
    if (!ld_fx_device_active()) {
        int status = FX_SetupCard(device, &fx_device);
        if (!status)
            status = FX_Init(device, LD_SOUND_VOICE_LIMIT, 2, 16, 44100);
        if (status)
            fprintf(stderr, "PCM output unavailable: %s\n", FX_ErrorString(status));
        else {
            FX_SetVolume(ud.sound_volume);
            ld_sound_refresh_device();
        }
    }
    if (!option[2]) {
        int status = MUSIC_Init(device, 0);
        if (status)
            fprintf(stderr, "MIDI output unavailable: %s\n", MUSIC_ErrorString(status));
        else {
            option[2] = 1;
            music_output_active = 1;
            MUSIC_SetVolume(ud.music_volume);
        }
    }
}

void ld_audio_shutdown(void)
{
    MUSIC_Shutdown();
    FX_Shutdown();
    ld_audio_reset();
    option[2] = music_output_active = 0;
}
