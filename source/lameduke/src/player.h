#ifndef PLAYER_H
#define PLAYER_H

#include "records.h"

typedef char player_stride[(sizeof(struct player_struct) == 176) ? 1 : -1];

extern struct player_struct ps[LD_MAXPLAYERS];

extern volatile unsigned char keystatus[256];
extern unsigned char synctics, user_visibility, visibility;
extern signed char syncangvel[], syncsvel[], syncvel[];
extern uint32_t syncbits[];
extern int32_t totalclock, lockclock, angvel, svel, vel;
extern short screenpeek, myconnectindex, moustat;
extern short menu_x, menu_y, menu_drag, mouse_sensitivity;
extern short sound_volume, disable_armor;

#ifndef LAMEDUKE_NATIVE
extern int32_t FX_SetVolume(int32_t volume);
#endif

/* PLAYER's draw calls use promoted arguments. */

/* COMPILER_STEERED: CLUB keeps the full return register in its unused local. */

/* The native declaration follows sector.c; ld_legacy_checkhitceiling models
   the original PLAYER caller's historical long/char ABI mismatch. */

/* Original Build inline helper, from the June 1994 PRAGMAS.H: pragma only, no prototype, as in Ken's header. */

#endif
