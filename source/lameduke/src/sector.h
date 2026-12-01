#pragma once

#include "gamestructures.h"
#include "actor_state.h"
#include "world_ref.h"

namespace lameduke
{
#define MAXANIMATES LD_ANIMATION_CAPACITY
#define MAXANIMWALLS 256
#define MASTERSWITCH 51
#define SECTOREFFECTOR 175
#define FORCEFIELD 1184
#define SOUND_LIFT_START 0
#define SOUND_LIFT_STOP 35
#define SOUND_LIFT_MOVING 36

typedef struct animwalltype animwalltype;

enum { LD_ANIMATION_CAPACITY=512 };
void doanimations(int32_t tics);
int32_t getanimationgoal(ld_world_ref target);
int32_t setanimation(int16_t sector, ld_world_ref target, int32_t goal, int32_t velocity);
ld_world_ref ld_animation_target(unsigned index);
int ld_animation_validate(unsigned *bad_slot);
/* Original LDV0001 observable pointer words, including inactive slots. */
int ld_animation_legacy_words(uint32_t words[LD_ANIMATION_CAPACITY], unsigned *bad_slot);

void activatewarpelevators(short s, short d);
void allignwarpelevators(void);
void animatecamsprite(short snum);
void animatewalls(void);
void cheatkeys(short snum);
short checkcursectnums(short sect);
char checkhitceiling(short sn);
void checkhitswitch(int32_t w);
void checkhitwall(int32_t dawallnum, int32_t x, int32_t y, int32_t z, short atwith);
void checksectors(short snum);
short findplayer(short sn, int32_t *d);
void operateactivators(short low);
void operateforcefields(short low);
void operatemasterswitches(short low);
void operatesectors(short sn, short ii);
} // namespace lameduke
