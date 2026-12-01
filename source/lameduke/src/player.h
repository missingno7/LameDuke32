#pragma once

#include "gamestructures.h"

namespace lameduke
{

unsigned char animateknuckles(short gs, short snum);
void displayweapon(short snum);
void getinput(short snum);
void kickview(short snum, short i);
void processinput(short snum);
void shoot(short i, short atwith, unsigned char impact);
void spawn_pistol_tracer(short snum);
void update_air(short snum);
} // namespace lameduke
