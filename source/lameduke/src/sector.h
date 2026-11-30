#ifndef SECTOR_H
#define SECTOR_H

#include "records.h"
#include "ld_actor_state.h"
#include "ld_animation.h"

#define MAXANIMATES LD_ANIMATION_CAPACITY
#define MAXANIMWALLS 256
#define MASTERSWITCH 51
#define SECTOREFFECTOR 175
#define FORCEFIELD 1184
#define SOUND_LIFT_START 0
#define SOUND_LIFT_STOP 35
#define SOUND_LIFT_MOVING 36

/* Short names for the records.h layouts (the typedefs also hold this unit's symbol slots). */
typedef struct player_struct playertype;
typedef struct animwalltype animwalltype;

extern playertype ps[17];
extern short connecthead, connectpoint2[];

extern short  screenpeek, camsprite;

extern uint32_t syncbits[];
extern unsigned char option[];
extern volatile unsigned char keystatus[];
extern short gamepaused, disable_armor;
extern int32_t menupage;

extern void movelava(unsigned char *tile);

/* Original Build absolute-value intrinsic, from BUIL0615/PRAGMAS.H. */

extern animwalltype animwall[MAXANIMWALLS];
extern short numanimwalls;

#endif
