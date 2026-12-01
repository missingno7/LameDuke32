#include "engine_1994.h"

namespace lameduke
{
/* The prototype libc RNG is gameplay state, independent of host CRT/OS. */

uint32_t ld_libc_rand_state = 1;

int ld_rand(void)
{
    ld_libc_rand_state = ld_libc_rand_state * UINT32_C(1103515245) + UINT32_C(12345);
    return (ld_libc_rand_state >> 16) & 32767;
}
void ld_srand(unsigned seed) { ld_libc_rand_state = seed; }

} // namespace lameduke
