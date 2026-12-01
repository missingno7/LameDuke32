/* Own existing shared services at application scope. Devices may restart
 * without replacing the heap used by VFS, input and AudioLib allocations. */
#include "compat.h"
#include "pragmas.h"
#include "ld_runtime.h"
#include "timer_counter.h"
#include "sdl2host.h"

// Shared initprintf formatting targets the native console until startup UI
// supplies a view; diagnostic output does not depend on the game renderer.
extern "C" void initputs(const char *message)
{
    fputs(message, stderr);
}

static bool initialized;

extern "C" void ld_runtime_init(void)
{
    if (initialized)
        return;
    // An existing heap means two application owners, not a heap to borrow.
    if (g_sm_heap != nullptr)
        abort();
    engineCreateAllocator();
    initdivtables();
    sdl2Prepare();
    if (timerInitCounter() != 0)
    {
        fputs("LameDuke32: shared host timer initialization failed\n", stderr);
        engineDestroyAllocator();
        abort();
    }
    initialized = true;
}

extern "C" void ld_runtime_shutdown(void)
{
    if (!initialized)
        return;
    timerUninitCounter();
    engineDestroyAllocator();
    g_sm_heap = nullptr;
    initialized = false;
}

extern "C" int ld_runtime_ready(void)
{
    return initialized && g_sm_heap != nullptr;
}
