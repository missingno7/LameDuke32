#ifndef PLAYER_H
#define PLAYER_H

#include "records.h"

typedef char player_stride[(sizeof(struct player_struct) == 176) ? 1 : -1];

extern struct player_struct ps[LD_MAXPLAYERS];

extern volatile unsigned char keystatus[256];
extern unsigned char synctics, visibility;
extern signed char syncangvel[], syncsvel[], syncvel[];
extern uint32_t syncbits[];
extern int32_t totalclock, lockclock, angvel, svel, vel;
extern short screenpeek, myconnectindex, moustat;
extern short menu_x, menu_y, menu_drag;

#endif
