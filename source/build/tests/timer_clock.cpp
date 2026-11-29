/* Exercise the real modern clock/counter split. Only OSD registration/command
 * parsing and the test-owned clock are supplied here; time comes from the real
 * shared host and ENet implementations. No world/renderer objects are linked. */
#define SDL_MAIN_HANDLED
#include "build.h"
#include "build_cpuid.h"
#include "pragmas.h"
#include <chrono>
#include <thread>
#ifdef RENDERTYPESDL
# include "sdl_inc.h"
#endif

ClockTicks totalclock;
cpuinfo_t cpu{};
static osdcvardata_t *setting;
static int (*setting_callback)(osdcmdptr_t);
static unsigned registrations, callbacks;

void OSD_RegisterCvar(osdcvardata_t *data, int (*callback)(osdcmdptr_t))
{
    setting = data;
    setting_callback = callback;
    ++registrations;
}
int osdcmd_cvar_set(osdcmdptr_t) { return OSDCMD_OK; }
int OSD_ParsingScript(void) { return 0; }
extern "C" void initputs(const char *message) { fputs(message, stderr); }

static void tick() { ++callbacks; }
static void require(bool condition, const char *message)
{
    if (!condition) { fprintf(stderr, "modern clock: %s\n", message); exit(1); }
}
static void advance()
{
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    timerUpdateClock();
}

int main()
{
#ifdef RENDERTYPESDL
    SDL_SetMainReady();
#endif
    engineCreateAllocator();
    initdivtables();
    require(timerInit(120) == 0 && timerGetClockRate() == 120, "120 Hz init failed");
    require(registrations == 1, "counter CVAR was not registered exactly once");
    require(timerSetCallback(tick) == nullptr, "initial callback was not empty");
    advance();
    require(callbacks > 0 && callbacks == (unsigned)(int32_t)totalclock,
            "callback count differs from logical tick advancement");
    require(totalclock.getFraction() >= 0 && totalclock.getFraction() < 65536,
            "fractional clock escaped its range");

    const char *argument = "1";
    osdfuncparm_t command = { 1, "sys_timer", &argument, "sys_timer 1" };
    *setting->i32 = TIMER_QPC; // Test the hand-off, not the OSD parser.
    require(setting_callback(&command) == OSDCMD_OK, "counter command failed");
    unsigned before = callbacks;
    int32_t whole = (int32_t)totalclock;
    advance();
    require(callbacks-before == (unsigned)((int32_t)totalclock-whole),
            "counter selection changed logical callback accounting");

    require(timerInit(240) == 0 && registrations == 1, "rate change registered another CVAR");
    before = callbacks;
    advance();
    require(callbacks == before, "rate change retained an old callback");
    require(timerSetCallback(tick) == nullptr, "rate change did not clear callback");
    whole = (int32_t)totalclock;
    advance();
    require(callbacks-before == (unsigned)((int32_t)totalclock-whole),
            "240 Hz callback count differs from clock");
    timerUninit();
    whole = (int32_t)totalclock;
    before = callbacks;
    advance();
    require(timerGetClockRate() == 0 && (int32_t)totalclock == whole && callbacks == before,
            "clock or callback advanced after shutdown");
    require(timerInit(120) == 0 && registrations == 1, "reinitialization failed");
    timerUninit();
    timerUninit();
    engineDestroyAllocator();
    puts("modern clock lifecycle and callback checks passed");
    return 0;
}
