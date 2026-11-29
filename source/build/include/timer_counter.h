// Host performance counters, independent of Build world, clocks and OSD.
#ifndef BUILD_TIMER_COUNTER_H
#define BUILD_TIMER_COUNTER_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum buildtimertype
{
    TIMER_AUTO = 0,
    TIMER_QPC,
    TIMER_SDL,
    TIMER_RDTSC,
    NUMTIMERS,
};

// Initialize once at application startup. Repeated calls do not acquire
// additional SDL subsystem references. Failure does not select another backend.
int timerInitCounter(void);
void timerUninitCounter(void);
// Normalize unavailable/out-of-range selections as the existing sys_timer
// command did. Callers that maintain a logical clock must rebase it on change.
int timerSetCounterType(int type);
uint64_t timerGetPerformanceCounter(void);
uint64_t timerGetPerformanceFrequency(void);

#ifdef __cplusplus
}
#endif
#endif
