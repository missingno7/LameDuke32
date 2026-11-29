// Build engine timer stuff

#include "timer.h"

#include "build.h"
#include "build_cpuid.h"
#include "compat.h"
#include "enet.h"
#include "renderlayer.h"

#include <time.h>

#if defined RENDERTYPESDL && (SDL_MAJOR_VERSION >= 2)
# define HAVE_TIMER_SDL
#endif

#if !defined _WIN32 && !defined HAVE_TIMER_SDL && !defined HAVE_TIMER_RDTSC
# error No platform timer implementation!
#endif

#define CLOCK_FREQ 1000000ULL

EDUKE32_STATIC_ASSERT(CLOCK_FREQ <= 1000000000ULL && CLOCK_FREQ >= 1000000ULL);

#ifdef CLOCK_MONOTONIC_RAW
# define CLOCK_TYPE CLOCK_MONOTONIC_RAW
#else
# define CLOCK_TYPE CLOCK_MONOTONIC
#endif

static int sys_timer;
uint64_t   clockLastSampleTime;
static int clockTicksPerSecond;

static void(*usertimercallback)(void);

// returns ticks since epoch in the format and frequency specified
template<typename T> T timerGetTicks(T freq)
{
    timespec ts;
    enet_gettime(CLOCK_TYPE, &ts);
    return ts.tv_sec * freq + (T)((uint64_t)ts.tv_nsec * freq / (T)1000000000);
}

int timerGetClockRate(void) { return clockTicksPerSecond; }
uint64_t timerGetNanoTickRate(void) { return CLOCK_FREQ / 100 * clockTicksPerSecond; }
uint64_t timerGetNanoTicks(void) { return timerGetTicks<uint64_t>(timerGetNanoTickRate()); }
uint32_t timer120(void) { return timerGetTicks<uint32_t>(120); }
uint32_t timerGetTicks(void) { return timerGetTicks<uint32_t>(1000); }
double   timerGetFractionalTicks(void) { return timerGetTicks<double>(1000.0); }

ATTRIBUTE((flatten)) void timerUpdateClock(void)
{
    if (!clockTicksPerSecond) return;

    auto time = timerGetNanoTicks();
    auto ld   = lldiv((time - clockLastSampleTime) * clockTicksPerSecond, timerGetNanoTickRate());

    totalclock.setFraction((ld.rem * 65536) / timerGetNanoTickRate());
#if 0
    DLOG_F(DEBUG, "totalclock fraction %d", totalclock.getFraction());
#endif

    if (ld.quot <= 0) return;

    totalclock += ld.quot;
    clockLastSampleTime += ld.quot * tabledivide64_noinline(timerGetNanoTickRate(), clockTicksPerSecond);

    if (usertimercallback)
        for (int cnt = ld.quot; cnt > 0; cnt--)
            usertimercallback();
}

static int osdcmd_sys_timer(osdcmdptr_t parm)
{
    static char constexpr const *s[] = { "auto", "QPC", "SDL", "RDTSC" };
    int const r = osdcmd_cvar_set(parm);

    if (r != OSDCMD_OK)
        goto print_and_return;

    sys_timer = timerSetCounterType(sys_timer);

    if (sys_timer != TIMER_AUTO || !OSD_ParsingScript())
print_and_return:
        LOG_F(INFO, "Using '%s' timer with %g MHz frequency", s[sys_timer], timerGetPerformanceFrequency() / 1.0e6);

#if defined EDUKE32_CPU_X86 && defined HAVE_TIMER_RDTSC
    if (sys_timer == TIMER_RDTSC && !cpu.features.invariant_tsc)
        LOG_F(WARNING, "Invariant TSC support not detected! You may experience timing issues.");
#endif

    clockLastSampleTime = timerGetNanoTicks();

    return r;
}

int timerInit(int const tickspersecond)
{
    static int initDone;

    if (initDone == 0)
    {
        static osdcvardata_t sys_timer_cvar = { "sys_timer",
                                                "engine timing backend:\n"
                                                "   0: auto\n"
#ifdef _WIN32
                                                "   1: WinAPI QueryPerformanceCounter\n"
#endif
#ifdef HAVE_TIMER_SDL
                                                "   2: SDL_GetPerformanceCounter\n"
#endif
#ifdef HAVE_TIMER_RDTSC
                                                "   3: CPU RDTSC instruction\n"
#endif
                                                , (void *)&sys_timer, CVAR_INT | CVAR_FUNCPTR, 0, 4 };

        OSD_RegisterCvar(&sys_timer_cvar, osdcmd_sys_timer);

        initDone = 1;
    }

    if (timerInitCounter() != 0) return -1;
    sys_timer = timerSetCounterType(sys_timer);

    clockTicksPerSecond = tickspersecond;
    clockLastSampleTime = timerGetNanoTicks();

    usertimercallback = nullptr;

    return 0;
}

void timerUninit(void)
{
    clockTicksPerSecond = 0;
    usertimercallback = nullptr;
    timerUninitCounter();
}

void(*timerSetCallback(void(*callback)(void)))(void)
{
    void(*oldtimercallback)(void);

    oldtimercallback = usertimercallback;
    usertimercallback = callback;

    return oldtimercallback;
}
