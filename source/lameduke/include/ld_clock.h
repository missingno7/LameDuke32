#ifndef LD_CLOCK_H
#define LD_CLOCK_H

#include <stdint.h>

/* Interactive port policy, following Duke/Redneck's 120 Hz clock and 30 Hz
 * game updates. Recorded demos keep their own variable synctics instead. */
enum { LD_CLOCK_HZ = 120, LD_LIVE_HZ = 30, LD_LIVE_TICS = LD_CLOCK_HZ / LD_LIVE_HZ };

/* Called by the platform after events; only the game owns pulse delivery. */
void ld_clock_poll(void);

static inline int ld_live_clock_due(uint32_t now, uint32_t *cursor)
{
    uint32_t elapsed = now - *cursor;
    /* enterlevel resets totalclock. Ordinary 32-bit clock wrap still gives
     * a small positive elapsed value through unsigned subtraction. */
    if (elapsed & UINT32_C(0x80000000)) { *cursor = now; return 0; }
    if (elapsed < LD_LIVE_TICS) return 0;
    *cursor += LD_LIVE_TICS;
    return 1;
}

#endif
