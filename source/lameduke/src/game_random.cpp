#include "engine_1994.h"

namespace lameduke
{
/* The prototype libc RNG is gameplay state, independent of host CRT/OS. */

uint32_t legacyRandState = 1;

int legacyRand(void)
{
    legacyRandState = legacyRandState * UINT32_C(1103515245) + UINT32_C(12345);
    return (legacyRandState >> 16) & 32767;
}
void seedLegacyRand(unsigned seed) { legacyRandState = seed; }

} // namespace lameduke
