#include "engine_1994.h"

#include "net.h"

namespace lameduke
{
/* Single-player transport boundary. Historical multiplayer is a later porting
 * task; reject a network request instead of pretending packets were delivered. */

short connecthead, myconnectindex, numplayers = 1;
short connectpoint2[16];
void initmultiplayers(unsigned char transport, unsigned char rate)
{
    unsigned i; (void)rate;
    if (transport) FatalError("native multiplayer transport is not implemented");
    connecthead = myconnectindex = 0; numplayers = 1;
    for (i=0; i<16; ++i) connectpoint2[i] = -1;
}
} // namespace lameduke
