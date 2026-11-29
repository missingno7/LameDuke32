/* Native game initialization for the shared NBlood AudioLib backend. */
#include "ld_audio_legacy.h"
#include "../game/records.h"

extern int ld_headless;
extern char option[];
extern struct user_defs ud;
extern struct fx_device fx_device;
extern int sound_device_map[];
extern void loadsounds(void);
extern void TestCallBack(unsigned long number);
extern void ld_fatal(const char *message);
static int ld_audio_active;

void ld_audio_init(int enabled)
{
    int status, device;
    if (ld_audio_active) return;
    if (!enabled || ld_headless) {
        option[1] = option[2] = 0;
        return;
    }
    option[1] = option[2] = 1;
    device = sound_device_map[(unsigned char)option[1]];
    status = FX_SetupCard(device, &fx_device);
    if (status) ld_fatal(FX_ErrorString(status));
    loadsounds();
    /* Host mixing quality is independent of the samples' authored rates. */
    status = FX_Init(device, 4, 2, 16, 44100);
    if (status) ld_fatal(FX_ErrorString(status));
    FX_SetCallBack(TestCallBack);
    FX_SetVolume(ud.sound_volume);
    status = MUSIC_Init(device, 0);
    if (status) ld_fatal(MUSIC_ErrorString(status));
    MUSIC_SetVolume(ud.music_volume);
    ld_audio_active = 1;
}

void ld_audio_shutdown(void)
{
    MUSIC_Shutdown();
    FX_Shutdown();
    ld_audio_release_host();
    ld_audio_active = 0;
}
