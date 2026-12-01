/* Asset immutability and the legacy writable overlay are part of the port ABI. */
#define LD_PLATFORM_IMPLEMENTATION
#include "ld_platform.h"
#include "ld_clock.h"
#include "timer_counter.h"
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

volatile unsigned char keystatus[256];
static unsigned timer_callbacks;
static unsigned legacy_callbacks, live_callbacks;
void timerhandler(void) { ++timer_callbacks; ++legacy_callbacks; }
void ld_game_timer_tick(void) { ++timer_callbacks; ++live_callbacks; }
void ld_audio_poll(void) {}
void ld_game_reset_mouse(void) {}
void ld_pump_events(void) { ld_clock_poll(); }
void ld_sleep(unsigned milliseconds) { Sleep(milliseconds); ld_pump_events(); }
void ld_platform_shutdown(void) { ld_timer_stop(); }
void ld_fatal(const char *message) { fprintf(stderr, "%s\n", message); exit(3); }
extern void SDL_SetMainReady(void);

static void check(int condition, const char *message)
{
    if (!condition) { fprintf(stderr, "platform paths: %s\n", message); exit(1); }
}

static void check_timer_interval(double expected_hz, unsigned milliseconds)
{
    LARGE_INTEGER begin, end, frequency;
    unsigned before = timer_callbacks;
    double expected;
    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&begin);
    ld_sleep(milliseconds);
    QueryPerformanceCounter(&end);
    expected = (double)(end.QuadPart-begin.QuadPart)*expected_hz/frequency.QuadPart;
    check(timer_callbacks-before+2 >= expected && timer_callbacks-before <= expected+2,
          "wall clock delivered the wrong number of timer callbacks");
}

static void check_timer(double expected_hz)
{
    timer_callbacks = 0;
    ld_timer_start(); check_timer_interval(expected_hz, 1000); ld_timer_stop();
    unsigned stopped = timer_callbacks;
    ld_sleep(30);
    check(timer_callbacks == stopped, "stopped timer delivered callbacks");
}

int main(void)
{
    char asset[4096], proof[4096];
    int fd; char value; FILE *file;
    SDL_SetMainReady();
    check(timerInitCounter() == 0, "shared counter initialization failed");
    _mkdir("obj/lameduke/path-test");
    _mkdir("obj/lameduke/path-test/assets");
    _fullpath(asset, "obj/lameduke/path-test/assets/source.bin", sizeof(asset));
    _fullpath(proof, "obj/lameduke/path-test/assets/forbidden.bin", sizeof(proof));
    _unlink(proof);
    file = fopen(asset, "wb"); check(file != NULL, "cannot create fixture");
    fputc('A', file); fclose(file);
    check(ld_platform_init("obj/lameduke/path-test/assets/", "obj/lameduke/path-test/user/", 1) == 0,
          "trailing separators must be supported");
    check(ld_open(proof, O_CREAT|O_TRUNC|O_WRONLY, S_IREAD|S_IWRITE) == -1,
          "absolute asset write must fail");
    check(ld_open("../assets/forbidden.bin", O_CREAT|O_TRUNC|O_WRONLY, S_IREAD|S_IWRITE) == -1,
          "relative escape into assets must fail");
    check(_access(proof, 0) == -1, "rejected asset writes created a file");
    fd = ld_open("source.bin", O_RDWR);
    check(fd >= 0, "legacy O_RDWR asset read must open");
    check(_read(fd, &value, 1) == 1 && value == 'A', "incorrect asset data");
    check(_write(fd, "Z", 1) == -1, "legacy asset descriptor is writable");
    _close(fd);
    ld_set_map_alias(asset, "M2.MAP");
    fd = ld_open("M2.MAP", O_RDONLY);
    check(fd >= 0 && _read(fd, &value, 1) == 1 && value == 'A', "selected map alias failed");
    _close(fd);
    check(ld_open("L1.MAP", O_RDONLY) == -1, "map alias changed the wrong episode/level");
    ld_set_map_alias(NULL, NULL);
    fd = ld_open("settings.tmp", O_CREAT|O_TRUNC|O_WRONLY, S_IREAD|S_IWRITE);
    check(fd >= 0, "cannot create user overlay");
    check(_write(fd, "B", 1) == 1, "cannot write user overlay"); _close(fd);
    fd = ld_open("settings.tmp", O_RDONLY);
    check(fd >= 0 && _read(fd, &value, 1) == 1 && value == 'B', "overlay read priority failed");
    _close(fd);
    check_timer(120.0);
    ld_timer_set_bios_chain(1);
    check(ld_timer_hz() > 18.2 && ld_timer_hz() < 18.21, "incorrect BIOS chain rate");
    check_timer(1193182.0/65536.0);
    ld_timer_set_bios_chain(0);
    check(ld_timer_hz() == 120.0, "timer did not restore the non-music rate");
    ld_timer_start();
    check_timer_interval(120.0, 100);
    ld_timer_set_bios_chain(1);
    check_timer_interval(1193182.0/65536.0, 150);
    ld_timer_set_bios_chain(0);
    check_timer_interval(120.0, 100);
    ld_timer_stop();
    unsigned legacy_before_live = legacy_callbacks;
    ld_timer_set_bios_chain(1);
    ld_timer_start_live();
    check_timer_interval(LD_CLOCK_HZ, 350);
    ld_timer_set_bios_chain(0);
    check_timer_interval(LD_CLOCK_HZ, 350);
    ld_timer_set_bios_chain(1);
    check_timer_interval(LD_CLOCK_HZ, 350);
    ld_timer_stop();
    check(legacy_callbacks == legacy_before_live && live_callbacks >= 120,
          "live clock used the legacy IRQ callback or followed the music rate");
    ld_timer_set_bios_chain(0);
    ld_platform_shutdown();
    check(ld_platform_init("obj/lameduke/path-test/assets/", "obj/lameduke/path-test/assets/blocked-user/", 1) == -1,
          "user overlay inside the asset root must be rejected");
    check(_access("obj/lameduke/path-test/assets/blocked-user", 0) == -1,
          "rejected overlay modified the asset tree");
    timerUninitCounter();
    puts("LameDuke platform path and timer checks passed");
    return 0;
}
