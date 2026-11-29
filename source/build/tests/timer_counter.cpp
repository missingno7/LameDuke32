/* Real shared hardware counters without Build world or OSD objects. */
#include "timer_counter.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <thread>

#ifdef RENDERTYPESDL
# define SDL_MAIN_HANDLED
# include "sdl_inc.h"
#endif

static void require(bool condition, const char *message)
{
    if (!condition)
    {
        std::fprintf(stderr, "shared counter: %s\n", message);
        std::exit(1);
    }
}

static void check_interval(int requested)
{
    int selected = timerSetCounterType(requested);
    uint64_t frequency = timerGetPerformanceFrequency();
    require(frequency != 0, "zero counter frequency");
    auto begin = std::chrono::steady_clock::now();
    uint64_t first = timerGetPerformanceCounter();
    uint64_t previous = first;
    for (unsigned i = 0; i < 4096; ++i)
    {
        uint64_t current = timerGetPerformanceCounter();
        require(current >= previous, "counter moved backwards");
        previous = current;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(120));
    uint64_t last = timerGetPerformanceCounter();
    auto end = std::chrono::steady_clock::now();
    double measured = double(last-first) / frequency;
    double elapsed = std::chrono::duration<double>(end-begin).count();
    require(measured >= elapsed*0.8 && measured <= elapsed*1.2,
            "counter delta/frequency disagrees with elapsed time");
    std::printf("counter %d selected %d: %.6f / %.6f seconds\n", requested, selected, measured, elapsed);
}

int main()
{
#ifdef RENDERTYPESDL
    SDL_SetMainReady();
#endif
    require(timerInitCounter() == 0, "initialization failed");
    require(timerInitCounter() == 0, "repeated initialization failed");
    require(timerSetCounterType(-1) == TIMER_AUTO, "negative selector was accepted");
    require(timerSetCounterType(NUMTIMERS) == TIMER_AUTO, "out-of-range selector was accepted");
#ifdef _WIN32
    require(timerSetCounterType(TIMER_QPC) == TIMER_QPC, "QPC selector was lost");
#endif
#ifdef RENDERTYPESDL
    require(timerSetCounterType(TIMER_SDL) == TIMER_SDL, "SDL selector was lost");
#else
    require(timerSetCounterType(TIMER_SDL) == TIMER_AUTO, "unavailable SDL selector was accepted");
#endif
    for (int type = TIMER_AUTO; type < NUMTIMERS; ++type)
        check_interval(type);
    timerUninitCounter();
    timerUninitCounter();
#ifdef RENDERTYPESDL
    require((SDL_WasInit(SDL_INIT_TIMER) & SDL_INIT_TIMER) == 0,
            "repeated initialization leaked a subsystem reference");
    require(SDL_InitSubSystem(SDL_INIT_TIMER) == 0, "external timer reference failed");
    require(timerInitCounter() == 0, "reinitialization failed");
    timerUninitCounter();
    require((SDL_WasInit(SDL_INIT_TIMER) & SDL_INIT_TIMER) != 0,
            "counter teardown released another owner's SDL reference");
    SDL_QuitSubSystem(SDL_INIT_TIMER);
#endif
    require(timerInitCounter() == 0, "final reinitialization failed");
    check_interval(TIMER_AUTO);
    timerUninitCounter();
    std::puts("shared performance-counter checks passed");
    return 0;
}
