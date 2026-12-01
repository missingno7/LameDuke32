#pragma once

#include "gamestructures.h"
#include "actor_state.h"

namespace lameduke
{

void addweapon(short p, unsigned short weapon, unsigned char force);
void guts(short i);
void hitradius(short i, int32_t r, short hp);
short ifhitbyweapon(short i);
short ifhitsectors(short i);
short ifsquished(short i, short p);
void moveactors(void);
void moveexplosions(void);
void movefta(void);
void movefx(void);
void moveplayers(void);
void movestandables(void);
void moveweapons(void);
void ms(short i);
void nuke(int32_t x, int32_t y, int32_t z, short i);
void spawn_blood(short i, short at, short ang, short speed);
void spawn_gib(short i, short gtype, short ang, short speed, int32_t zvel);
short ssp(short i, short cliptype);
} // namespace lameduke
