#include "config.h"

#include "build.h"
#include "fx_man.h"
#include "music.h"
#include "renderlayer.h"

#include <atomic>

extern int FX_Installed;
extern char SDLAudioDriverName[16];

namespace lameduke
{
#include "ld_audio.h"

extern int ld_headless;
extern unsigned char option[6];
void loadsounds();
void ld_restart_level_music();

namespace
{
bool started, midiActive;
int effectsEnabled, musicEnabled;
char audioDriver[16];
std::atomic<bool> deviceChanged{false};

int watchAudioDevice(void *, SDL_Event *event)
{
    if ((event->type == SDL_AUDIODEVICEREMOVED || event->type == SDL_AUDIODEVICEADDED) &&
        !event->adevice.iscapture)
        deviceChanged.store(true, std::memory_order_relaxed);
    return 0;
}

uint32_t readBig32(const unsigned char *data)
{
    return (uint32_t(data[0]) << 24) | (uint32_t(data[1]) << 16) |
           (uint32_t(data[2]) << 8) | data[3];
}

bool validMidi(const unsigned char *data, uint32_t length)
{
    if (!data || length < 14 || length > INT_MAX || memcmp(data, "MThd", 4))
        return false;
    auto const header = readBig32(data + 4);
    unsigned const tracks = (data[10] << 8) | data[11];
    if (header != 6 || tracks == 0)
        return false;

    uint32_t offset = 8 + header;
    for (unsigned i = 0; i < tracks; ++i)
    {
        if (length - offset < 8 || memcmp(data + offset, "MTrk", 4))
            return false;
        auto const trackLength = readBig32(data + offset + 4);
        offset += 8;
        if (trackLength > length - offset)
            return false;
        offset += trackLength;
    }
    return true;
}

void openDevices()
{
    effectsEnabled = gSetup.effects;
    musicEnabled = gSetup.music;
    Bstrncpyz(audioDriver, SDLAudioDriverName, sizeof(audioDriver));
    if (effectsEnabled || musicEnabled)
    {
        if (FX_Init(gSetup.voices, gSetup.channels, gSetup.mixRate, nullptr) == FX_Ok)
            LOG_F(INFO, "AudioLib PCM initialized (%d Hz, %d channels)", FX_MixRate, gSetup.channels);
        else
            LOG_F(WARNING, "AudioLib PCM: %s", FX_ErrorString(FX_Error));
    }
    if (musicEnabled)
    {
        int status = MUSIC_Init(gSetup.musicDevice);
        if (status != MUSIC_Ok && gSetup.musicDevice != ASS_AutoDetect)
            status = MUSIC_Init(ASS_AutoDetect);
        midiActive = status == MUSIC_Ok;
        if (midiActive)
        {
            gSetup.musicDevice = MIDI_GetDevice();
            if (!FX_Installed && (gSetup.musicDevice == ASS_OPL3 || gSetup.musicDevice == ASS_SF2))
            {
                ld_music_shutdown();
                LOG_F(WARNING, "AudioLib MIDI device %d requires an active PCM mixer", gSetup.musicDevice);
            }
            else
                LOG_F(INFO, "AudioLib MIDI initialized (device %d)", gSetup.musicDevice);
        }
        else
            LOG_F(WARNING, "AudioLib MIDI: %s", MUSIC_ErrorString(status));
    }
    S_ApplyVolume();
}
}

void S_ApplyVolume()
{
    if (FX_Installed)
        FX_SetVolume(gSetup.effectsVolume);
    if (midiActive)
        MUSIC_SetVolume(gSetup.musicVolume);
}

void S_Startup()
{
    if (started || ld_headless)
        return;
    started = true;
    openDevices();
    SDL_AddEventWatch(watchAudioDevice, nullptr);
}

void S_Shutdown()
{
    if (!started)
        return;
    SDL_DelEventWatch(watchAudioDevice, nullptr);
    ld_music_shutdown();
    ld_fx_shutdown();
    deviceChanged.store(false, std::memory_order_relaxed);
    started = false;
}

void S_Restart()
{
    if (!started)
        return;
    ld_music_shutdown();
    ld_fx_shutdown();
    if (frontendReady())
        CONFIG_CaptureGameSettings();
    openDevices();
    ld_sound_refresh_device();
    ld_restart_level_music();
    deviceChanged.store(false, std::memory_order_relaxed);
}

void S_Poll()
{
    if (!started)
        return;
    if (deviceChanged.exchange(false, std::memory_order_relaxed) ||
        effectsEnabled != gSetup.effects || musicEnabled != gSetup.music ||
        Bstrcmp(audioDriver, SDLAudioDriverName))
        S_Restart();
}

void ld_audio_init(int)
{
    // Match the silent DOS replay profile even when no device can open.
    // The logical voice pool needs sample timing in the normal silent case too.
    option[1] = 1;
    option[2] = !ld_headless;
    loadsounds();
}

int ld_fx_shutdown() { return FX_Shutdown(); }
int ld_fx_device_active() { return effectsEnabled && FX_Installed; }
int ld_fx_set_callback(void (*)(uint32_t)) { return FX_Ok; }
void ld_fx_set_volume(int volume) { if (FX_Installed) FX_SetVolume(volume); }

int ld_fx_play_voc_3d(char *data, uint32_t length, int pitch, int angle, int distance, int priority, uint32_t sound)
{
    if (!ld_fx_device_active() || !data || !length)
        return -1;
    return FX_Play3D(data, length, FX_ONESHOT, pitch, angle, distance, priority, fix16_one, sound);
}

int ld_fx_stop_sound(int handle)
{
    return FX_Installed && handle > 0 ? FX_StopSound(handle) : FX_Ok;
}

void ld_fx_stop_all_sounds() { if (FX_Installed) FX_StopAllSounds(false); }

int ld_fx_pan_3d(int handle, int angle, int distance)
{
    return FX_Installed ? FX_Pan3D(handle, angle, clamp(distance, 0, 255)) : FX_Ok;
}

int ld_music_device_active() { return midiActive; }

int ld_music_shutdown()
{
    if (!midiActive)
        return MUSIC_Ok;
    midiActive = false;
    return MUSIC_Shutdown();
}

void ld_music_set_volume(int volume) { if (midiActive) MUSIC_SetVolume(volume); }
void ld_music_pause() { if (midiActive) MUSIC_Pause(); }
void ld_music_continue() { if (midiActive) MUSIC_Continue(); }
int ld_music_stop_song() { return midiActive ? MUSIC_StopSong() : MUSIC_Ok; }

int ld_music_play_song(unsigned char *data, uint32_t length, int loop)
{
    if (!midiActive || !validMidi(data, length))
        return MUSIC_Warning;
    return MUSIC_PlaySong(reinterpret_cast<char *>(data), int(length), loop);
}
}
