// Existing Build hardware counters, separated from simulation clock and OSD.
#include "compat.h"
#include "timer_counter.h"
#include "rdtsc.h"

#if defined RENDERTYPESDL
# include "sdl_inc.h"
# if SDL_MAJOR_VERSION >= 2
#  define HAVE_TIMER_SDL
# endif
#endif
#ifdef _WIN32
# include "windows_inc.h"
#endif
#include <chrono>
#include <atomic>

#if !defined _WIN32 && !defined HAVE_TIMER_SDL && !defined HAVE_TIMER_RDTSC
# error No platform timer implementation!
#endif

static int counter_type;
static bool initialized;
#ifdef HAVE_TIMER_RDTSC
static uint64_t tsc_freq;

static FORCE_INLINE ATTRIBUTE((flatten)) void timerFenceRDTSC(void)
{
#if defined __SSE2__
    // On Intel, LFENCE serializes the instruction stream and MFENCE does not.
    // On AMD, MFENCE is dispatch serializing. LFENCE is not, unless:
    // - The processor is AMD family 0Fh/11h, or
    // - The processor is AMD family 10h/12h/14h or later, and MSR (Model Specific Register) C001_1029[1] is set by the kernel
    // https://hadibrais.wordpress.com/2018/05/14/the-significance-of-the-x86-lfence-instruction/
    // https://stackoverflow.com/a/50332912

#if 0
    // MFENCE before LFENCE is preferable when using both.
    // https://www.felixcloutier.com/x86/rdtsc
    _mm_mfence();
#else
    // The above conditions are reasonable assumptions to make for using only LFENCE.
    // In the future, we may want to detect CPUs requiring MFENCE and switch to that if necessary.
#endif

    _mm_lfence();

#elif defined EDUKE32_CPU_X86
    // 32-bit x86 without SSE2 uses CPUID.
    // Use inline assembly to avoid the compiler optimizing out the intrinsic versions.
# if defined _MSC_VER
    __asm
    {
        xor eax, eax
        cpuid
    }
# else
    asm volatile
    (
        "xor %%eax, %%eax\n"
        "cpuid"
        ::: "eax", "ebx", "ecx", "edx"
    );
# endif
#else
    // Everything else gets this.
# if defined __GNUC__
    __sync_synchronize();
# else
    std::atomic_thread_fence(memory_order_seq_cst);
# endif
#endif
}

static FORCE_INLINE ATTRIBUTE((flatten)) uint64_t timerSampleRDTSC(void)
{
    timerFenceRDTSC();  // We need to serialize the instruction stream before executing RDTSC.
    uint64_t const result = eduke32_rdtsc();
    timerFenceRDTSC();  // Some sources suggest serialization is also necessary or desirable after RDTSC.
    // If this code is ever changed to run by itself in a loop in its own thread, only one fence should be needed.

    return result;
}
#endif


static inline int timerGetEffectiveCounterType(void)
{
    switch (counter_type)
    {
#ifdef HAVE_TIMER_SDL
        default:
        case TIMER_AUTO:
        case TIMER_SDL:
            return TIMER_SDL;
#endif // HAVE_TIMER_SDL
#ifdef _WIN32
#if !defined HAVE_TIMER_SDL
        default:
        case TIMER_AUTO:
#endif // !HAVE_TIMER_SDL
        case TIMER_QPC:
            return TIMER_QPC;
#endif // _WIN32
#ifdef HAVE_TIMER_RDTSC
#if !defined _WIN32 && !defined HAVE_TIMER_SDL
        default:
        case TIMER_AUTO:
#endif // !_WIN32 && !HAVE_TIMER_SDL
        case TIMER_RDTSC:
            return TIMER_RDTSC;
#endif
    }
}

uint64_t timerGetPerformanceCounter(void)
{
    switch (timerGetEffectiveCounterType())
    {
        default:
#ifdef HAVE_TIMER_SDL
        case TIMER_SDL: return SDL_GetPerformanceCounter();
#endif
#ifdef _WIN32
        case TIMER_QPC:
        {
            LARGE_INTEGER li;
            QueryPerformanceCounter(&li);
            return li.QuadPart;
        }
#endif // _WIN32
#ifdef HAVE_TIMER_RDTSC
        case TIMER_RDTSC: return timerSampleRDTSC();
#endif
    }
}

uint64_t timerGetPerformanceFrequency(void)
{
    switch (timerGetEffectiveCounterType())
    {
        default:
#ifdef HAVE_TIMER_SDL
        case TIMER_SDL: return SDL_GetPerformanceFrequency();
#endif
#ifdef _WIN32
        case TIMER_QPC:
        {
            LARGE_INTEGER li;
            QueryPerformanceFrequency(&li);
            return li.QuadPart;
        }
#endif // _WIN32
#ifdef HAVE_TIMER_RDTSC
        case TIMER_RDTSC: return tsc_freq;
#endif
    }
}


int timerSetCounterType(int type)
{
#ifndef _WIN32
    if (type == TIMER_QPC) type = TIMER_AUTO;
#endif
#ifndef HAVE_TIMER_SDL
    if (type == TIMER_SDL) type = TIMER_AUTO;
#endif
#ifndef HAVE_TIMER_RDTSC
    if (type == TIMER_RDTSC) type = TIMER_AUTO;
#endif
    if ((unsigned)type >= NUMTIMERS) type = TIMER_AUTO;
    counter_type = type;
    return type;
}

int timerInitCounter(void)
{
    if (initialized) return 0;
#ifdef HAVE_TIMER_SDL
    if (SDL_InitSubSystem(SDL_INIT_TIMER) != 0) return -1;
#endif
#ifdef HAVE_TIMER_RDTSC
    if (tsc_freq == 0)
    {
        // Keep the existing 100 ms TSC sampling/overhead adjustment. The
        // calibration reference is a host monotonic clock, not ENet or Build.
        auto const end = std::chrono::steady_clock::now() + std::chrono::milliseconds(100);
        auto const samplePeriodBegin = timerSampleRDTSC();
        do { } while (std::chrono::steady_clock::now() < end);
        auto const samplePeriodEnd = timerSampleRDTSC();
        auto const timePerSample = timerSampleRDTSC() - samplePeriodEnd;
        tsc_freq = (samplePeriodEnd - samplePeriodBegin - timePerSample) * 10;
    }
#endif
    initialized = true;
    return 0;
}

void timerUninitCounter(void)
{
    if (!initialized) return;
#ifdef HAVE_TIMER_SDL
    SDL_QuitSubSystem(SDL_INIT_TIMER);
#endif
    initialized = false;
    counter_type = TIMER_AUTO;
}
