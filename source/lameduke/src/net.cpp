#include "game_engine.h"

namespace lameduke
{
/* Single-player transport boundary. Historical multiplayer is a later porting
 * task; reject a network request instead of pretending packets were delivered. */

short connecthead, myconnectindex, numplayers = 1;
short connectpoint2[16];
void initmultiplayers(unsigned char transport, unsigned char rate)
{
    unsigned i; (void)rate;
    if (transport) ld_fatal("native multiplayer transport is not implemented");
    connecthead = myconnectindex = 0; numplayers = 1;
    for (i=0; i<16; ++i) connectpoint2[i] = -1;
}
void uninitmultiplayers(void) {}
void sendlogoff(void) {}
void sendlogon(void) { ld_fatal("native network logon is not implemented"); }
int32_t getoutputcirclesize(void) { return 0; }
void sendpacket(short player, unsigned char *buffer, short length)
{ (void)player; (void)buffer; (void)length; ld_fatal("network packet sent in single-player mode"); }
short getpacket(short *player, unsigned char *buffer)
{ (void)player; (void)buffer; return 0; }
void flushpackets(void) {}

} // namespace lameduke
