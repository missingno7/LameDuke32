/* Exercise the real shared AudioLib through LameDuke's sized audio boundary.
 * This test owns a hidden Win32 window; no desktop input or fake audio backend
 * participates in the checks. */
#define WIN32_LEAN_AND_MEAN
#include "compat.h"             /* modern AudioLib compatibility header first */
#include <windows.h>

#include <cstdint>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>

#include "music.h"
#include "sndcards.h"
#include "ld_audio.h"
#include "ld_runtime.h"

namespace {

constexpr unsigned kSoundCount = 39;
constexpr DWORD kLoopObservationMs = 1200;   /* > 3 x the ~0.33s ELEV2 loop */
constexpr DWORD kOneShotLimitMs = 3000;
constexpr DWORD kMusicTransitionLimitMs = 2000;

struct FxDeviceRecord {
    int32_t max_voices;
    int32_t max_sample_bits;
    int32_t max_channels;
};

HWND audio_window;
DWORD main_thread_id;
volatile LONG callback_counts[kSoundCount];
volatile LONG callback_total;
volatile LONG callback_bad_id;
volatile LONG callback_wrong_thread;
bool fx_active;
bool music_active;

LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    (void)wparam;
    (void)lparam;
    return DefWindowProcA(window, message, wparam, lparam);
}

void fail(const char *message)
{
    std::fprintf(stderr, "audio integration: %s\n", message);
    if (music_active) {
        ld_music_stop_song();
        ld_music_shutdown();
        music_active = false;
    }
    if (fx_active) {
        ld_fx_stop_all_sounds();
        ld_fx_shutdown();
        fx_active = false;
    }
    ld_audio_reset();
    ld_runtime_shutdown();
    if (audio_window != nullptr) {
        DestroyWindow(audio_window);
        audio_window = nullptr;
    }
    std::exit(1);
}

void require(bool condition, const char *message)
{
    if (!condition)
        fail(message);
}

LONG callback_count(unsigned sound_id)
{
    return InterlockedCompareExchange(&callback_counts[sound_id], 0, 0);
}

LONG callback_sum(unsigned first, unsigned last)
{
    LONG total = 0;
    for (unsigned id = first; id <= last; ++id)
        total += callback_count(id);
    return total;
}

std::vector<unsigned char> read_asset(const std::string &root, const char *name)
{
    const std::string path = root + "\\" + name;
    std::ifstream file(path, std::ios::binary);
    require(file.good(), (std::string("cannot open asset: ") + path).c_str());
    file.seekg(0, std::ios::end);
    const std::streamoff size = file.tellg();
    require(size > 0, (std::string("empty asset: ") + path).c_str());
    file.seekg(0, std::ios::beg);
    std::vector<unsigned char> bytes(static_cast<size_t>(size));
    file.read(reinterpret_cast<char *>(bytes.data()), size);
    require(file.good() || file.eof(), (std::string("cannot read asset: ") + path).c_str());
    require(static_cast<std::streamoff>(file.gcount()) == size,
            (std::string("short asset read: ") + path).c_str());
    return bytes;
}

void create_hidden_window(void)
{
    WNDCLASSA window_class = {};
    window_class.lpfnWndProc = window_proc;
    window_class.hInstance = GetModuleHandleA(nullptr);
    window_class.lpszClassName = "LameDukeAudioIntegrationHidden";
    const ATOM atom = RegisterClassA(&window_class);
    require(atom != 0 || GetLastError() == ERROR_CLASS_ALREADY_EXISTS,
            "cannot register hidden audio window class");
    audio_window = CreateWindowExA(0, window_class.lpszClassName,
                                   "LameDuke audio integration", WS_OVERLAPPED,
                                   0, 0, 64, 64, nullptr, nullptr,
                                   window_class.hInstance, nullptr);
    require(audio_window != nullptr, "cannot create hidden DirectSound host window");
}

int init_audio(void)
{
    FxDeviceRecord device = {};
    int status = ld_fx_setup_card(ASS_DirectSound, &device);
    if (status != 0)
        return status;
    require(device.max_voices >= 4 && device.max_sample_bits >= 16 &&
            device.max_channels >= 2, "FX setup returned insufficient device capabilities");
    status = ld_fx_init(ASS_DirectSound, 4, 2, 16, 44100);
    if (status != 0)
        return status;
    fx_active = true;
    status = ld_music_init(ASS_WinMM, 0);
    if (status != MUSIC_Ok)
        return status;
    music_active = true;
    return 0;
}

int play_voc(const std::vector<unsigned char> &sample, int priority,
             unsigned long sound_id)
{
    return ld_fx_play_voc_3d(reinterpret_cast<char *>(
                                 const_cast<unsigned char *>(sample.data())),
                             static_cast<uint32_t>(sample.size()), 0, 0, 0,
                             priority, sound_id);
}

void wait_for_position_advance(const songposition &initial, DWORD timeout_ms)
{
    const DWORD start = GetTickCount();
    songposition current = {};
    do {
        Sleep(50);
        MUSIC_GetSongPosition(&current);
        if (current.tickposition > initial.tickposition ||
            current.milliseconds > initial.milliseconds)
            return;
    } while (GetTickCount() - start < timeout_ms);
    fail("MME song position did not advance after play/continue");
}

songposition wait_for_paused_position(void)
{
    songposition previous = {};
    songposition current = {};
    MUSIC_GetSongPosition(&previous);
    unsigned stable_samples = 0;
    for (DWORD elapsed = 0; elapsed < 1000; elapsed += 50) {
        Sleep(50);
        MUSIC_GetSongPosition(&current);
        if (current.tickposition == previous.tickposition &&
            current.milliseconds == previous.milliseconds) {
            if (++stable_samples >= 3)
                return current;
        } else {
            stable_samples = 0;
            previous = current;
        }
    }
    fail("MME song position did not settle after pause");
    return current;
}

void check_callback_delivery(void)
{
    require(InterlockedCompareExchange(&callback_bad_id, 0, 0) == 0,
            "audio callback delivered an ID outside 0..38");
    require(InterlockedCompareExchange(&callback_wrong_thread, 0, 0) == 0,
            "audio callback ran on a non-owner thread");
}

} // namespace

extern "C" void *ld_window_handle(void)
{
    return audio_window;
}

extern "C" void audio_integration_callback(unsigned long sound_id)
{
    if (GetCurrentThreadId() != main_thread_id)
        InterlockedExchange(&callback_wrong_thread, 1);
    if (sound_id >= kSoundCount) {
        InterlockedExchange(&callback_bad_id, 1);
        return;
    }
    InterlockedIncrement(&callback_counts[sound_id]);
    InterlockedIncrement(&callback_total);
}

int main(int argc, char **argv)
{
    if (argc != 2) {
        std::fputs("usage: audio-integration <assets-dir>\n", stderr);
        return 2;
    }
    main_thread_id = GetCurrentThreadId();
    // Device APIs reject a missing application runtime instead of owning it.
    FxDeviceRecord uninitialized_device = {};
    require(ld_fx_setup_card(ASS_DirectSound, &uninitialized_device) != 0,
            "audio implicitly initialized the application runtime");
    ld_runtime_init();
    const sm_allocator process_heap = g_sm_heap;
    create_hidden_window();

    const std::string assets = argv[1];
    const auto elev2 = read_asset(assets, "ELEV2.VOC");
    const auto reactor = read_asset(assets, "REACTOR.VOC");
    const auto waterfal = read_asset(assets, "WATERFAL.VOC");
    const auto shooting = read_asset(assets, "SHOOTING.VOC");
    const auto e2m1 = read_asset(assets, "E2M1.MID");
    require(elev2.size() < UINT32_MAX && reactor.size() < UINT32_MAX &&
            waterfal.size() < UINT32_MAX && shooting.size() < UINT32_MAX &&
            e2m1.size() < UINT32_MAX, "an audio test asset exceeds the sized API limit");

    require(init_audio() == 0, "DirectSound/WinMM audio initialization failed");
    require(ld_fx_set_callback(audio_integration_callback) == 0,
            "cannot register the legacy sound completion callback");

    /* Invalid handles must be rejected before reaching the modern mixer.
     * In particular, the host voice pool has only four valid handles. */
    const int invalid_handles[] = { 0, -1, INT_MAX };
    for (int handle : invalid_handles) {
        require(!ld_fx_sound_active(handle),
                "invalid handle was reported as an active sound");
        require(ld_fx_stop_sound(handle) == 0,
                "stopping an invalid handle did not return safely");
        require(ld_fx_pan_3d(handle, 0, 0) == -1,
                "panning an invalid handle was not rejected");
    }

    /* ELEV2's authored VOC repeat should outlive at least three full sample
     * durations, without a completion reaching the owner before polling. */
    int loop_handle = play_voc(elev2, 255, 0);
    require(loop_handle > 0, "ELEV2 loop sample did not start");
    Sleep(kLoopObservationMs);
    require(ld_fx_sound_active(loop_handle),
            "ELEV2 VOC repeat stopped before three sample durations");
    require(callback_count(0) == 0,
            "loop completion callback was delivered before main-thread polling");
    ld_audio_poll();
    require(callback_count(0) == 0,
            "authored ELEV2 loop generated a premature completion callback");
    require(ld_fx_stop_sound(loop_handle) == 0,
            "cannot stop the ELEV2 loop voice");
    require(callback_count(0) == 1,
            "explicitly stopped ELEV2 voice lost or duplicated its callback");

    /* A one-shot must finish on the mixer thread, stay queued, then invoke the
     * original callback only when the owner thread polls. */
    int shot_handle = play_voc(shooting, 64, 1);
    require(shot_handle > 0, "SHOOTING one-shot sample did not start");
    for (DWORD waited = 0; waited < kOneShotLimitMs && ld_fx_sound_active(shot_handle);
         waited += 10)
        Sleep(10);
    require(!ld_fx_sound_active(shot_handle), "SHOOTING one-shot exceeded its time limit");
    require(callback_count(1) == 0,
            "natural sample-end callback escaped the queue before owner polling");
    for (unsigned i = 0; i < 100 && callback_count(1) == 0; ++i) {
        ld_audio_poll();
        Sleep(10);
    }
    require(callback_count(1) == 1,
            "natural SHOOTING completion was not delivered exactly once by polling");
    check_callback_delivery();

    /* Exercise the actual four-voice pool and original priority comparison. */
    int high_handles[4];
    for (unsigned i = 0; i < 4; ++i) {
        high_handles[i] = play_voc(i == 0 ? reactor : (i == 1 ? waterfal : elev2),
                                   255, 2 + i);
        require(high_handles[i] > 0 && ld_fx_sound_active(high_handles[i]),
                "could not fill an original-priority-255 voice slot");
    }
    require(ld_fx_voice_available(0) == 0,
            "low priority incorrectly reports a high-priority voice as available");
    require(ld_fx_voice_available(255) != 0,
            "priority 255 cannot replace an equal-priority voice");
    const LONG before_low = InterlockedCompareExchange(&callback_total, 0, 0);
    const int low_handle = play_voc(shooting, 0, 6);
    require(low_handle <= 0, "low-priority sample stole a priority-255 voice");
    require(InterlockedCompareExchange(&callback_total, 0, 0) == before_low,
            "rejected low-priority play generated a replacement callback");
    for (unsigned i = 0; i < 4; ++i)
        require(ld_fx_sound_active(high_handles[i]),
                "a high-priority voice was lost to the rejected low-priority play");

    /* Attenuation is not a selection criterion: make ID 4 substantially
     * quieter, then verify the equal-priority replacement still evicts the
     * oldest voice, ID 2. */
    require(ld_fx_pan_3d(high_handles[2], 0, 220) == 0,
            "cannot make the ID 4 voice quieter for the selection check");

    const LONG before_steal = InterlockedCompareExchange(&callback_total, 0, 0);
    const int replacement = play_voc(elev2, 255, 7);
    require(replacement > 0 && ld_fx_sound_active(replacement),
            "priority-255 replacement sample did not start");
    require(InterlockedCompareExchange(&callback_total, 0, 0) == before_steal + 1,
            "voice replacement lost or duplicated the displaced callback");
    for (unsigned i = 0; i < 4; ++i)
        require(replacement != high_handles[i],
                "replacement reused a stale logical legacy handle");
    unsigned displaced = 4;
    for (unsigned i = 0; i < 4; ++i)
        if (callback_count(2 + i) == 1)
            displaced = i;
    require(displaced < 4, "replacement did not report the displaced voice ID");
    require(displaced == 0,
            "equal-priority replacement did not evict oldest ID 2 after ID 4 was attenuated");
    /* A stale logical handle must remain invalid after replacement. The
     * completion callback identifies the displaced sound; surviving IDs must
     * still have active handles. */
    require(!ld_fx_sound_active(high_handles[displaced]),
            "displaced logical legacy handle still reports active");
    require(ld_fx_stop_sound(high_handles[displaced]) == 0 &&
            ld_fx_pan_3d(high_handles[displaced], 0, 0) == -1 &&
            ld_fx_sound_active(replacement),
            "stale displaced handle changed the replacement voice");
    for (unsigned i = 0; i < 4; ++i)
        if (i != displaced)
            require(ld_fx_sound_active(high_handles[i]),
                    "replacement removed more than one high-priority voice");

    unsigned pan_index = displaced == 0 ? 1 : 0;
    require(ld_fx_pan_3d(high_handles[pan_index], 256, 64) == 0,
            "cannot pan one active voice");
    require(ld_fx_sound_active(high_handles[pan_index]) &&
            ld_fx_sound_active(replacement),
            "panning one voice invalidated another active handle");
    for (unsigned i = 0; i < 4; ++i)
        if (i != displaced && i != pan_index)
            require(ld_fx_sound_active(high_handles[i]),
                    "panning changed an unrelated voice handle");
    check_callback_delivery();

    /* Repeated starts/stops keep one callback per ID, and stop-all delivers
     * every surviving voice before the FX subsystem is shut down. */
    for (unsigned i = 0; i < 3; ++i) {
        const unsigned sound_id = 8 + i;
        const int handle = play_voc(elev2, 255, sound_id);
        require(handle > 0 && ld_fx_sound_active(handle),
                "repeated loop start failed");
        require(ld_fx_stop_sound(handle) == 0, "repeated loop stop failed");
        require(callback_count(sound_id) == 1,
                "repeated play/stop lost or duplicated a callback");
    }
    ld_fx_stop_all_sounds();
    for (unsigned i = 0; i < 4; ++i)
        require(callback_count(2 + i) == 1,
                "stop-all lost or duplicated a high-priority voice callback");
    require(callback_count(7) == 1,
            "stop-all lost or duplicated the replacement voice callback");
    check_callback_delivery();

    /* Multiple simultaneous voices can share a legacy sound ID. Their
     * mixer-thread completions must remain a count, not collapse to one
     * pending bit while the owner thread is not polling. */
    int duplicate_handles[3];
    for (unsigned i = 0; i < 3; ++i) {
        duplicate_handles[i] = play_voc(shooting, 64, 12);
        require(duplicate_handles[i] > 0 &&
                ld_fx_sound_active(duplicate_handles[i]),
                "could not start three concurrent voices with one sound ID");
    }
    bool duplicate_voices_active = true;
    for (DWORD waited = 0; waited < kOneShotLimitMs && duplicate_voices_active;
         waited += 10) {
        Sleep(10);
        duplicate_voices_active = false;
        for (int handle : duplicate_handles)
            duplicate_voices_active = duplicate_voices_active ||
                                      ld_fx_sound_active(handle);
    }
    require(!duplicate_voices_active,
            "duplicate-ID SHOOTING voices did not all finish within the time limit");
    Sleep(50); /* Let the mixer publish the last queued completion. */
    require(callback_count(12) == 0,
            "duplicate-ID completion escaped before owner-thread polling");
    ld_audio_poll();
    require(callback_count(12) == 3,
            "pending callback counts collapsed completions sharing one sound ID");
    check_callback_delivery();

    /* Play a real MIDI file and observe its live MME/MIDI position. */
    require(ld_music_play_song(const_cast<unsigned char *>(e2m1.data()),
                               static_cast<uint32_t>(e2m1.size()), 1) == MUSIC_Ok,
            "E2M1.MID failed to start through the sized MIDI API");
    songposition initial = {};
    MUSIC_GetSongPosition(&initial);
    wait_for_position_advance(initial, kMusicTransitionLimitMs);
    ld_music_pause();
    const songposition paused = wait_for_paused_position();
    Sleep(250);
    songposition still_paused = {};
    MUSIC_GetSongPosition(&still_paused);
    require(still_paused.tickposition == paused.tickposition &&
            still_paused.milliseconds == paused.milliseconds,
            "MIDI position advanced after pause settled");
    ld_music_continue();
    wait_for_position_advance(paused, kMusicTransitionLimitMs);
    require(ld_music_stop_song() == MUSIC_Ok, "MIDI stop failed");
    songposition stopped = {};
    MUSIC_GetSongPosition(&stopped);
    Sleep(200);
    songposition stopped_later = {};
    MUSIC_GetSongPosition(&stopped_later);
    require(stopped_later.tickposition == stopped.tickposition &&
            stopped_later.milliseconds == stopped.milliseconds,
            "MIDI position advanced after stop");

    require(ld_music_shutdown() == MUSIC_Ok, "MIDI shutdown failed");
    music_active = false;
    require(ld_fx_shutdown() == 0, "FX shutdown failed");
    fx_active = false;

    /* Devices may be shut down and recreated while the shared process host
     * remains alive. Releasing host services is final process teardown only. */
    ld_audio_reset();
    require(ld_runtime_ready() && g_sm_heap == process_heap,
            "audio shutdown released the application heap");
    void *surviving_allocation = Xmalloc(64);
    require(init_audio() == 0, "DirectSound/WinMM reinitialization failed");
    require(ld_fx_set_callback(audio_integration_callback) == 0,
            "cannot restore the sound callback after reinitialization");
    require(ld_music_play_song(const_cast<unsigned char *>(e2m1.data()),
                               static_cast<uint32_t>(e2m1.size()), 1) == MUSIC_Ok,
            "MIDI playback failed after shutdown/reinitialization");
    songposition restarted = {};
    MUSIC_GetSongPosition(&restarted);
    wait_for_position_advance(restarted, kMusicTransitionLimitMs);
    require(ld_music_stop_song() == MUSIC_Ok, "reinitialized MIDI stop failed");
    require(ld_music_shutdown() == MUSIC_Ok, "reinitialized MIDI shutdown failed");
    music_active = false;
    require(ld_fx_shutdown() == 0, "reinitialized FX shutdown failed");
    fx_active = false;
    ld_audio_reset();
    require(g_sm_heap == process_heap, "audio restart replaced the application heap");
    Xfree(surviving_allocation);
    check_callback_delivery();
    ld_runtime_shutdown();
    require(!ld_runtime_ready() && g_sm_heap == nullptr, "application heap teardown failed");
    ld_runtime_shutdown();
    DestroyWindow(audio_window);
    audio_window = nullptr;

    std::puts("audio integration passed: VOC loops, queued callbacks, four-voice priority/pan, MIDI play/pause/resume/stop and reinit");
    return 0;
}
