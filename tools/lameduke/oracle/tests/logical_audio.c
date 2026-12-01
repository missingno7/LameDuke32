#include "ld_platform.h"
#include "../engine/build.h"
#include "game.h"
#include "ld_actor_state.h"
#include "ld_game.h"
#include "ld_runtime.h"
#include "ld_savegame.h"
#include "ld_validation.h"
#include "sounds.h"
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <SDL_audio.h>

enum { PREFILL = 10, FOLLOW = 48, STOP_SUBWAY = 29 };
int ld_sound_enabled;
extern long lockclock, msx[], msy[], tempwallptr;

static unsigned running_completions;

static void check(int condition, const char *message)
{
    if (!condition) {
        fprintf(stderr, "logical audio: %s\n", message);
        exit(1);
    }
}

static void shutdown_test(void)
{
    ld_audio_shutdown();
    ld_platform_shutdown();
    ld_runtime_shutdown();
}

static void device_callback(unsigned long sound)
{
    if (sound == 2)
        ++running_completions;
    TestCallBack((long)sound);
}

static void restart_device(void)
{
    ld_audio_shutdown();
    check(!ld_fx_device_active(), "real PCM device shut down");
    ld_audio_init(1);
    check(ld_fx_device_active(), "real PCM device restarted");
}

static struct ld_sound_snapshot snapshot(void)
{
    struct ld_sound_snapshot state = {0};
    ld_sound_capture(&state);
    check(ld_sound_validate(&state), "invalid captured sound state");
    return state;
}

static void play(short sound)
{
    xyzsound(sound, -1, ps[0].posx, ps[0].posy, ps[0].posz);
}

static void verify_pool(void)
{
    ud.SoundToggle = 0;
    play(32);
    check(!snapshot().last_handle && !sound_voices[32].num, "disabled toggle allocates nothing");
    ud.SoundToggle = 1;

    play(32);
    play(0);
    play(1);
    play(2);
    int32_t oldest = sound_voices[32].voice;
    check(snapshot().active[3].sound == 2, "four voices fit");
    play(3);
    struct ld_sound_snapshot state = snapshot();
    check(state.active[0].handle == oldest && state.active[1].sound == 1 &&
          state.active[2].sound == 2 && state.active[3].sound == 3 && !sound_voices[0].num,
          "equal priority steals the oldest minimum, preserving the protected voice");
    play(32);
    play(32);
    state = snapshot();
    check(state.active[1].sound == 3 && sound_voices[32].num == 3 &&
          !sound_voices[1].num && !sound_voices[2].num, "priority 255 steals priority zero");
    play(32);
    check(snapshot().last_handle == state.last_handle, "fourth counted copy rejected before stealing");

    stopsound(32);
    check(sound_voices[32].num == 1 && snapshot().active[2].sound == 32,
          "stopping the latest copy removes one slot and decrements the count twice");
    stopsound(32);
    check(!sound_voices[32].num && snapshot().active[2].sound == 32,
          "stopping a stale handle still decrements the count");
    play(32);
    play(32);
    state = snapshot();
    check(state.active[3].sound == 32 && !sound_voices[3].num, "four protected slots after count drift");
    play(0);
    check(!sound_voices[0].num && snapshot().last_handle == state.last_handle,
          "lower priority cannot steal a protected voice");
    play(32);
    check(snapshot().active[0].handle != oldest && sound_voices[32].num == 2,
          "equal high priority steals the oldest protected slot after count drift");
    keystatus[0x1f] = 1;
    nonsharedkeys();
    check(!ud.SoundToggle && !sound_voices[32].num && !snapshot().active[0].handle,
          "historical S key disables logical effects and drains all slots even without PCM");
    keystatus[0x1f] = 1;
    nonsharedkeys();

    play(38);
    check(snapshot().active[0].remaining == 111, "RPG continuation contributes to one rounded duration");
    ld_sound_advance(110);
    check(sound_voices[38].num == 1 && snapshot().active[0].remaining == 1,
          "finite voice remains active before its deadline");
    ld_sound_advance(1);
    check(!sound_voices[38].num && !snapshot().active[0].handle, "finite voice completes at its deadline");
    play(32);
    ld_sound_advance(UINT32_MAX);
    check(snapshot().active[0].remaining == LD_SOUND_LOOP, "SUBWAY repeat has no natural deadline");
    ld_game_start(0, 0, 1);
    check(!sound_voices[32].num && !snapshot().active[0].handle, "level transition drains loops");
}

static short subway_effect, locator[2];

static void find_train(void)
{
    subway_effect = headspritestat[STAT_EFFECTOR];
    locator[0] = LocateTheLocator(0, 0);
    locator[1] = LocateTheLocator(1, 0);
    check(subway_effect >= 0 && sprite[subway_effect].lotag == 14 &&
          locator[0] >= 0 && locator[1] >= 0, "fixture train and locators");
}

static void position_train(void)
{
    short i = subway_effect;
    /* The old locator coincides with the train, so d is zero until the
     * sound-32 branch changes it. The next locator gives angle zero. */
    sprite[i].owner = locator[0];
    LD_ACTOR_SCALAR(hittype[i][3]) = 0;
    sprite[locator[0]].x = sprite[i].x;
    sprite[locator[1]].x = sprite[i].x + 1024;
}

static void start_train(int disabled)
{
    check(numsectors == 1 && ps[0].cursectnum == 0, "one-sector subway board");
    short i = EGS(0, 0, 0, -4096, 0, 175, 0, 0, 0, 0, 256, 0, -1, STAT_EFFECTOR);
    sprite[i].lotag = 14;
    for (int tag = 0; tag < 2; ++tag) {
        short j = EGS(0, 0, 0, -4096, 0, 34, 0, 0, 0, 0, 0, 0, -1, STAT_LOCATOR);
        sprite[j].lotag = tag;
    }
    sector[0].hitag = 1;
    for (int w = 0; w < sector[0].wallnum; ++w) {
        msx[w] = wall[w].x;
        msy[w] = wall[w].y;
    }
    tempwallptr = sector[0].wallnum;
    find_train();
    ud.SoundToggle = !disabled;
    long z = ps[0].posz;
    position_train();
    moveeffectors();
    check(ps[0].posz == z-1024 && sound_voices[32].num == !disabled,
          "first coincident locator lifts the passenger and requests sound 32");
    position_train();
    moveeffectors();
    check(ps[0].posz == z-(disabled ? 2048 : 1024),
          "the second lift depends on the gameplay toggle and active sound-32 count");
}

static void trace_audio(FILE *trace)
{
    struct ld_sound_snapshot state = snapshot();
    fprintf(trace, "%ld %ld %u %ld", lockclock, (long)ps[0].posz,
            (unsigned)state.toggle, (long)state.last_handle);
    for (unsigned slot = 0; slot < LD_SOUND_VOICE_LIMIT; ++slot) {
        const struct ld_logical_voice *voice = &state.active[slot];
        fprintf(trace, " %ld,%lu,%u,%u,%u", (long)voice->handle, (unsigned long)voice->remaining,
                (unsigned)voice->sound, (unsigned)voice->angle, (unsigned)voice->distance);
    }
    for (unsigned id = 0; id < NUM_SOUNDS; ++id) {
        const struct sound_voice *voice = &state.latest[id];
        if (voice->voice)
            fprintf(trace, " %u:%ld,%ld,%ld,%d,%ld,%u", id, voice->x, voice->y, voice->z,
                    voice->i, voice->voice, (unsigned)voice->num);
    }
    fputc('\n', trace);
}

static void run_train(const char *operation, const char *output, const char *inputs, int restart)
{
    int loading = !strcmp(operation, "load");
    int disabled = !strcmp(operation, "disabled");
    if (loading) {
        ud.SoundToggle = 0;
        check(ld_savegame_read(0), ld_savegame_error());
        check(ud.SoundToggle && sound_voices[32].num == 1 && sound_voices[0].num == 1,
              "load restores toggle, loop and pending finite voice");
        find_train();
    } else {
        ld_game_start(0, 0, 1);
        start_train(disabled);
        play(0);
        play(2);
        if (ld_fx_device_active()) {
            ld_fx_set_callback(device_callback);
            for (unsigned ms = 0; ms < 2000 && !running_completions; ms += 20)
                ld_sleep(20);
            check(running_completions && sound_voices[2].num == 1,
                  "real mixer completes a sample while simulation remains stopped");
        }
    }
    const uint8_t command[8] = {0, 0, 0, 4, 0, 0, 0, 0};
    char path[4096];
    snprintf(path, sizeof(path), "%s/state.ldc", output);
    check(ldv_open(NULL, path, NULL, inputs), "open train canonical trace");
    snprintf(path, sizeof(path), "%s/sound.tsv", output);
    FILE *trace = fopen(path, "wb");
    check(trace != NULL, "open train voice trace");
    unsigned first = loading ? PREFILL : 0;
    for (unsigned step = first; step < PREFILL + FOLLOW; ++step) {
        if (step == PREFILL && !loading && !disabled)
            check(ld_savegame_write(0), ld_savegame_error());
        if (step == 5 && restart) {
            check(sound_voices[32].num == 1 && sound_voices[2].num == 1, "restart during two active voices");
            restart_device();
        }
        if (step == STOP_SUBWAY)
            stopsound(32);
        position_train();
        totalclock += command[3];
        ld_game_simulate_step(command);
        pan3dsound();
        ld_audio_poll();
        check(sound_voices[32].num == !disabled, "train maintains the loop or stays logically disabled");
        if (!disabled) {
            check(sound_voices[2].num == (step < 5), "22-tic sample expires at the first due simulation step");
            check(sound_voices[0].num == (step < 31), "128-tic sample expires even after load");
        }
        check(ldv_step(step-first, command), "record train state");
        trace_audio(trace);
    }
    check(ldv_close() && fclose(trace) == 0, "close train traces");
}

static void run_demo(const char *output, const char *demo, int pending_restart)
{
    FILE *file = fopen(demo, "rb");
    check(file && !fseek(file, 0, SEEK_END), "open shipped demo");
    long length = ftell(file);
    check(length >= 7 && !fseek(file, 0, SEEK_SET), "seek shipped demo");
    uint8_t *data = malloc(length);
    check(data && fread(data, 1, length, file) == (size_t)length && !fclose(file), "read shipped demo");
    unsigned count = data[3] | (unsigned)data[4] << 8 | (unsigned)data[5] << 16 | (unsigned)data[6] << 24;
    check(count >= 2 && count <= 16384 && length == 7 + 8 * (long)count, "shipped demo extent");
    ud.SoundToggle = 1;
    ld_game_start_demo(data[0], data[1], data[2], count);
    char path[4096];
    snprintf(path, sizeof(path), "%s/state.ldc", output);
    check(ldv_open(NULL, path, NULL, demo), "open shipped demo canonical trace");
    snprintf(path, sizeof(path), "%s/sound.tsv", output);
    FILE *trace = fopen(path, "wb");
    check(trace != NULL, "open shipped demo voice trace");
    unsigned cursor = 0;
    while (cursor < count - 1) {
        ld_game_demo_iteration();
        while (totalclock > lockclock) {
            check(cursor < count, "shipped demo consumed past final input");
            uint8_t input[8];
            for (unsigned lane = 0; lane < 4; ++lane)
                input[lane] = data[7+lane*count+cursor];
            memcpy(input+4, data+7+4*count+4*cursor, 4);
            input[6] &= 0xe7;
            ld_game_simulate_step(input);
            if (pending_restart && snapshot().active[0].handle) {
                restart_device();
                pending_restart = 0;
            }
            check(ldv_step(cursor++, input), "record shipped demo state");
            trace_audio(trace);
        }
        ld_game_render_frame();
        do {
            ld_game_timer_tick();
        } while (totalclock <= lockclock);
    }
    check(!pending_restart && snapshot().last_handle && ldv_close() && !fclose(trace),
          "shipped demo exercised logical audio and the requested restart");
    free(data);
}

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    check(argc == 6, "usage: logical-audio assets profile operation device inputs");
    const char *operation = argv[3], *device = argv[4];
    int headless = !strcmp(device, "headless") || !strcmp(device, "off");
    int pcm_expected = !headless && strcmp(device, "fail");
    ld_sound_enabled = strcmp(device, "off") != 0;
    ld_runtime_init();
    check(atexit(shutdown_test) == 0, "register cleanup");
    check(!ld_platform_init(argv[1], argv[2], headless), "initialize test profile");
    check(!ld_game_init(), "initialize game");
    if (!headless)
        ShowWindow(ld_window_handle(), SW_HIDE);
    ld_timer_stop();
    ud.debug = 1;
    check(ld_fx_device_active() == pcm_expected && ld_fx_voice_available(255) == pcm_expected,
          "expected PCM device state");
    if (pcm_expected)
        printf("PCM driver: %s\n", SDL_GetCurrentAudioDriver());
    if (!strcmp(device, "muted"))
        ld_fx_set_volume(0);

    if (!strcmp(operation, "pool")) {
        ld_game_start(0, 0, 1);
        verify_pool();
    } else if (!strcmp(operation, "demo")) {
        run_demo(argv[2], argv[5], !strcmp(device, "restart"));
    } else if (!strcmp(operation, "reject-v1")) {
        check(!ld_savegame_read(0) && strstr(ld_savegame_error(), "Unsupported native save version 1"),
              "v1 saves are rejected with the version diagnostic");
    } else {
        run_train(operation, argv[2], argv[5], !strcmp(device, "restart"));
    }
    return 0;
}
