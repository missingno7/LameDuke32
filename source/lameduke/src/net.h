#pragma once

#include <cstdint>

namespace lameduke
{

extern short connecthead, myconnectindex, numplayers;
extern short connectpoint2[16];

void initmultiplayers(unsigned char transport, unsigned char rate);
} // namespace lameduke
