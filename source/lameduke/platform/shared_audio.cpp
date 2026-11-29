/*
 * LameDuke's narrow adapter to the shared NBlood AudioLib.
 *
 * Keep the reconstructed game's C ABI out of AudioLib's FX_/MUSIC_ namespace.
 * AudioLib owns VOC decoding/repeat handling, voice allocation and mixing;
 * this file only translates sized native calls and routes callbacks safely
 * back to the game thread.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <climits>
#include <cstdint>
#include <atomic>
#include <cstring>

#include "ld_audio.h"
#include "compat.h"
#include "fx_man.h"
#include "music.h"
#include "sndcards.h"

namespace
{
constexpr int kLegacySoundCount = 39;
constexpr int kMaxVoiceRecords = 16;

struct LegacyVoiceRecord
{
    bool active;
    int sound_id;
    int modern_handle;
    int logical_handle;
    uint64_t creation_sequence;
    int priority;
};

class VoiceListLock
{
public:
    VoiceListLock() { MV_Lock(); }
    ~VoiceListLock() { MV_Unlock(); }
    VoiceListLock(const VoiceListLock &) = delete;
    VoiceListLock &operator=(const VoiceListLock &) = delete;
};

static bool runtime_ready;
static bool allocator_owned;
static bool fx_active;
static int voice_limit;
static LegacyVoiceRecord voice_records[kMaxVoiceRecords]{};
static uint32_t next_logical_handle = 1;
static uint64_t next_creation_sequence;
static bool music_active;
static DWORD game_thread_id;
static std::atomic<void (*)(unsigned long)> game_callback{nullptr};
static volatile LONG callback_pending[kLegacySoundCount];

static void ensure_runtime()
{
    if (runtime_ready)
        return;

    game_thread_id = GetCurrentThreadId();
    if (g_sm_heap == nullptr)
    {
        engineCreateAllocator();
        allocator_owned = true;
    }
    initdivtables();
    runtime_ready = true;
}

static void audiolib_voice_callback(intptr_t sound_id)
{
    const uintptr_t address = static_cast<uintptr_t>(sound_id);
    const uintptr_t first = reinterpret_cast<uintptr_t>(&voice_records[0]);
    const uintptr_t limit = reinterpret_cast<uintptr_t>(&voice_records[kMaxVoiceRecords]);
    if (address < first || address >= limit ||
        ((address - first) % sizeof(voice_records[0])) != 0)
        return;

    auto *record = reinterpret_cast<LegacyVoiceRecord *>(address);
    int sound_id_to_report = -1;
    // AudioLib invokes this under its PCM lock, both from mixer completion
    // and from the synchronous MV_Kill path. The caller already serializes
    // all voice-record access, so do not enter the driver lock recursively.
    if (record->active)
    {
        sound_id_to_report = record->sound_id;
        record->active = false;
        record->modern_handle = -1;
        record->logical_handle = 0;
    }

    auto function = game_callback.load(std::memory_order_acquire);
    if (sound_id_to_report < 0 || sound_id_to_report >= kLegacySoundCount || function == nullptr)
        return;

    if (GetCurrentThreadId() == game_thread_id)
        function(static_cast<unsigned long>(sound_id_to_report));
    else
        InterlockedIncrement(&callback_pending[sound_id_to_report]);
}

static LegacyVoiceRecord *record_for_logical_handle(int handle)
{
    if (handle <= 0)
        return nullptr;
    for (int i = 0; i < voice_limit; ++i)
        if (voice_records[i].active && voice_records[i].logical_handle == handle)
            return &voice_records[i];
    return nullptr;
}

static LegacyVoiceRecord *first_free_voice_record()
{
    for (int i = 0; i < voice_limit; ++i)
        if (!voice_records[i].active)
            return &voice_records[i];
    return nullptr;
}

static LegacyVoiceRecord *oldest_lowest_priority_voice()
{
    LegacyVoiceRecord *selected = nullptr;
    for (int i = 0; i < voice_limit; ++i)
    {
        auto &candidate = voice_records[i];
        if (!candidate.active)
            continue;
        if (selected == nullptr || candidate.priority < selected->priority ||
            (candidate.priority == selected->priority &&
             candidate.creation_sequence < selected->creation_sequence))
            selected = &candidate;
    }
    return selected;
}

static int next_available_logical_handle()
{
    for (;;)
    {
        ++next_logical_handle;
        if (next_logical_handle == 0 || next_logical_handle > static_cast<uint32_t>(INT_MAX))
            next_logical_handle = 1;
        const int candidate = static_cast<int>(next_logical_handle);
        bool in_use = false;
        for (int i = 0; i < voice_limit; ++i)
            if (voice_records[i].active && voice_records[i].logical_handle == candidate)
            {
                in_use = true;
                break;
            }
        if (!in_use)
            return candidate;
    }
}

static void stop_records_oldest_first()
{
    for (int stopped = 0; stopped < voice_limit; ++stopped)
    {
        VoiceListLock lock;
        LegacyVoiceRecord *record = nullptr;
        for (int i = 0; i < voice_limit; ++i)
        {
            auto &candidate = voice_records[i];
            if (candidate.active &&
                (record == nullptr || candidate.creation_sequence < record->creation_sequence))
                record = &candidate;
        }
        if (record == nullptr || record->modern_handle < MV_MINVOICEHANDLE ||
            FX_StopSound(record->modern_handle) != MV_Ok)
            break;
    }
}

static bool valid_smf(const unsigned char *data, uint32_t length)
{
    if (data == nullptr || length < 14 || length > INT_MAX ||
        data[0] != 'M' || data[1] != 'T' || data[2] != 'h' || data[3] != 'd')
        return false;

    const uint32_t header_length = (static_cast<uint32_t>(data[4]) << 24) |
                                   (static_cast<uint32_t>(data[5]) << 16) |
                                   (static_cast<uint32_t>(data[6]) << 8) | data[7];
    if (header_length < 6 || header_length > length - 8)
        return false;

    const uint16_t tracks = static_cast<uint16_t>((data[10] << 8) | data[11]);
    if (tracks == 0)
        return false;

    uint64_t offset = 8u + header_length;
    for (uint16_t i = 0; i < tracks; ++i)
    {
        if (offset + 8 > length || data[offset] != 'M' || data[offset + 1] != 'T' ||
            data[offset + 2] != 'r' || data[offset + 3] != 'k')
            return false;
        const uint32_t track_length = (static_cast<uint32_t>(data[offset + 4]) << 24) |
                                      (static_cast<uint32_t>(data[offset + 5]) << 16) |
                                      (static_cast<uint32_t>(data[offset + 6]) << 8) |
                                      data[offset + 7];
        offset += 8;
        if (track_length > length - offset)
            return false;
        offset += track_length;
    }
    return true;
}
}

extern "C" int ld_fx_setup_card(int card, void *device)
{
    (void)card;
    ensure_runtime();

    // The legacy setup record supplies the loading-time cache limits. The
    // native mixer uses DirectSound and can honour the same voice/format caps.
    if (device != nullptr)
    {
        auto *caps = static_cast<int32_t *>(device);
        caps[0] = 16;
        caps[1] = 16;
        caps[2] = 2;
    }
    ASS_PCMSoundDriver = ASS_DirectSound;
    return 0;
}

extern "C" int ld_fx_init(int card, int voices, int channels, int bits, unsigned rate)
{
    (void)card;
    (void)bits;
    if (voices < 1 || voices > kMaxVoiceRecords)
        return FX_Error;
    ensure_runtime();
    if (fx_active)
    {
        stop_records_oldest_first();
        FX_Shutdown();
        fx_active = false;
        voice_limit = 0;
        ld_audio_poll();
    }

    ASS_PCMSoundDriver = ASS_DirectSound;
    const int status = FX_Init(voices, channels, static_cast<int>(rate), ld_audio_window_handle());
    if (status == FX_Ok)
    {
        fx_active = true;
        voice_limit = voices;
        {
            VoiceListLock lock;
            FX_SetCallBack(audiolib_voice_callback);
            for (int i = 0; i < kMaxVoiceRecords; ++i)
                voice_records[i] = {};
        }
        return 0;
    }
    return status;
}

extern "C" int ld_fx_shutdown(void)
{
    if (!fx_active)
        return FX_Ok;

    stop_records_oldest_first();
    const int status = FX_Shutdown();
    fx_active = false;
    voice_limit = 0;
    ld_audio_poll();
    return status;
}

extern "C" char *ld_fx_error_string(int error)
{
    return const_cast<char *>(FX_ErrorString(error));
}

extern "C" int ld_fx_set_callback(void (*function)(unsigned long))
{
    game_callback.store(function, std::memory_order_release);
    if (fx_active)
    {
        VoiceListLock lock;
        FX_SetCallBack(audiolib_voice_callback);
    }
    return 0;
}

extern "C" void ld_fx_set_volume(int volume)
{
    if (fx_active)
    {
        VoiceListLock lock;
        FX_SetVolume(volume);
    }
}

extern "C" int ld_fx_play_voc_3d(char *data, uint32_t length, int pitch, int angle,
                                  int distance, int priority, unsigned long sound_id)
{
    if (!fx_active || data == nullptr || length < 26 ||
        sound_id >= static_cast<unsigned long>(kLegacySoundCount) ||
        std::memcmp(data, "Creative Voice File", 19) != 0 ||
        (static_cast<uint32_t>(static_cast<unsigned char>(data[20])) |
         (static_cast<uint32_t>(static_cast<unsigned char>(data[21])) << 8)) >= length)
        return -1;

    ld_audio_poll();
    int logical_handle = -1;
    {
        VoiceListLock lock;
        auto *record = first_free_voice_record();
        if (record == nullptr)
        {
            record = oldest_lowest_priority_voice();
            if (record == nullptr || priority < record->priority)
                return -1;
            const int victim_handle = record->modern_handle;
            if (FX_StopSound(victim_handle) != MV_Ok || record->active)
                return -1;
        }

        record->sound_id = static_cast<int>(sound_id);
        record->modern_handle = -1;
        record->logical_handle = next_available_logical_handle();
        record->creation_sequence = ++next_creation_sequence;
        record->priority = priority;
        record->active = true;

        const int modern_handle = FX_Play3D(data, length, FX_ONESHOT, pitch, angle, distance, priority,
                                            fix16_one, reinterpret_cast<intptr_t>(record));
        if (modern_handle <= MV_Ok)
        {
            record->active = false;
            record->logical_handle = 0;
            record->modern_handle = -1;
            return -1;
        }
        record->modern_handle = modern_handle;
        logical_handle = record->logical_handle;
    }
    return logical_handle;
}

extern "C" int ld_fx_pan_3d(int handle, int angle, int distance)
{
    if (!fx_active)
        return -1;
    VoiceListLock lock;
    auto *record = record_for_logical_handle(handle);
    return record != nullptr ? FX_Pan3D(record->modern_handle, angle, distance) : -1;
}

extern "C" int ld_fx_stop_sound(int handle)
{
    if (!fx_active)
        return 0;
    int status = 0;
    {
        VoiceListLock lock;
        auto *record = record_for_logical_handle(handle);
        if (record != nullptr)
            status = FX_StopSound(record->modern_handle);
    }
    ld_audio_poll();
    return status;
}

extern "C" void ld_fx_stop_all_sounds(void)
{
    if (fx_active)
    {
        stop_records_oldest_first();
        ld_audio_poll();
    }
}

extern "C" int ld_fx_sound_active(int handle)
{
    if (!fx_active)
        return 0;
    VoiceListLock lock;
    auto *record = record_for_logical_handle(handle);
    return record != nullptr ? FX_SoundActive(record->modern_handle) : 0;
}

extern "C" int ld_fx_voice_available(int priority)
{
    if (!fx_active)
        return 0;
    VoiceListLock lock;
    if (first_free_voice_record() != nullptr)
        return 1;
    auto *victim = oldest_lowest_priority_voice();
    return victim != nullptr && victim->priority <= priority;
}

extern "C" int ld_music_init(int card, int address)
{
    (void)card;
    (void)address;
    ensure_runtime();
    if (music_active)
    {
        MUSIC_Shutdown();
        music_active = false;
    }

    ASS_MIDISoundDriver = ASS_WinMM;
    const int status = MUSIC_Init(ASS_WinMM);
    music_active = (status == MUSIC_Ok);
    return status;
}

extern "C" int ld_music_shutdown(void)
{
    if (!music_active)
        return MUSIC_Ok;
    const int status = MUSIC_Shutdown();
    music_active = false;
    return status;
}

extern "C" char *ld_music_error_string(int error)
{
    return const_cast<char *>(MUSIC_ErrorString(error));
}

extern "C" void ld_music_set_volume(int volume)
{
    if (music_active)
        MUSIC_SetVolume(volume);
}

extern "C" void ld_music_pause(void)
{
    if (music_active)
        MUSIC_Pause();
}

extern "C" void ld_music_continue(void)
{
    if (music_active)
        MUSIC_Continue();
}

extern "C" int ld_music_stop_song(void)
{
    return music_active ? MUSIC_StopSong() : MUSIC_Ok;
}

extern "C" int ld_music_play_song(unsigned char *data, uint32_t length, int loopflag)
{
    if (!music_active || !valid_smf(data, length))
        return MUSIC_Warning;
    return MUSIC_PlaySong(reinterpret_cast<char *>(data), static_cast<int>(length), loopflag, nullptr);
}

extern "C" void ld_audio_poll(void)
{
    auto function = game_callback.load(std::memory_order_acquire);
    if (GetCurrentThreadId() != game_thread_id || function == nullptr)
        return;

    for (int sound_id = 0; sound_id < kLegacySoundCount; ++sound_id)
    {
        LONG count = InterlockedExchange(&callback_pending[sound_id], 0);
        while (count-- > 0)
            function(static_cast<unsigned long>(sound_id));
    }
}

extern "C" void ld_audio_release_host(void)
{
    if (fx_active || music_active)
        return;
    ld_audio_poll();
    if (allocator_owned)
    {
        engineDestroyAllocator();
        allocator_owned = false;
    }
    runtime_ready = false;
    game_thread_id = 0;
    game_callback.store(nullptr, std::memory_order_release);
    for (auto &pending : callback_pending)
        InterlockedExchange(&pending, 0);
}
