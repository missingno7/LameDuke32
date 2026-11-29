/* Historical pulse delivery over the shared host counter. This owns the
 * prototype/game cadence, never a window or an audio-device clock. */
#include "ld_platform.h"
#include "ld_clock.h"
#include "timer_counter.h"

static int timer_running, timer_live;
static uint64_t frequency, timer_origin, timer_delivered;
static unsigned timer_rate = 120, timer_divisor = 1;
extern void timerhandler(void);
extern void ld_game_timer_tick(void);

void ld_timer_start(void)
{
    frequency = timerGetPerformanceFrequency();
    timer_origin = timerGetPerformanceCounter(); timer_delivered = 0; timer_live = 0; timer_running = 1;
}
void ld_timer_start_live(void)
{
    frequency = timerGetPerformanceFrequency();
    timer_origin = timerGetPerformanceCounter(); timer_delivered = 0; timer_live = 1; timer_running = 1;
}
void ld_timer_stop(void) { timer_running = 0; }
void ld_timer_tick(void) { timerhandler(); }
double ld_timer_hz(void) { return (double)timer_rate / timer_divisor; }

void ld_timer_set_bios_chain(int enabled)
{
    unsigned rate = enabled ? 1193182u : 120u;
    unsigned divisor = enabled ? 65536u : 1u;
    if (timer_rate == rate && timer_divisor == divisor) return;
    /* TaskMan captures INT 8 when the first MIDI task starts. Its old-vector
     * chain runs once per 65536 PIT clocks; the game's handler itself still
     * performs the original six clock/input updates when music is enabled. */
    if (timer_running && !timer_live) ld_pump_events();
    timer_rate = rate; timer_divisor = divisor;
    if (!timer_live) { timer_origin = timerGetPerformanceCounter(); timer_delivered = 0; }
}

void ld_clock_poll(void)
{
    if (timer_running) {
        uint64_t now = timerGetPerformanceCounter();
        uint64_t due = (now - timer_origin) * (timer_live ? LD_CLOCK_HZ : timer_rate) /
              (frequency * (timer_live ? 1u : timer_divisor));
        while (timer_delivered < due) {
            ++timer_delivered;
            if (timer_live) ld_game_timer_tick(); else ld_timer_tick();
        }
    }
}
