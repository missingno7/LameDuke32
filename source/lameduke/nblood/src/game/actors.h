#ifndef ACTORS_H
#define ACTORS_H

#include "records.h"
#include "ld_actor_state.h"

/* Short names for the records.h layouts (the typedefs also hold this unit's symbol slots). */
typedef struct player_struct playertype;

typedef char player_stride[(sizeof(playertype) == 176) ? 1 : -1];

extern playertype ps[LD_MAXPLAYERS];

extern short screenpeek, camsprite, music_volume;
extern short randomstash, disable_armor;
extern uint32_t syncbits[];
extern unsigned char synctics;

extern int32_t msy[1024], msx[1024];

/* The can passes a full tile slot. EGS uses its low 16 bits. */

/* The crane hook call passes the full msy slot. ENGINE reads the low word. */

/* Old-style declaration, as ACTORS evidently saw it (int return, no prototype; lockin audit 2026-11-27). */

/* ACTORS passes the full crane sector slot. SECTOR reads the low word. */

#ifndef LAMEDUKE_NATIVE
extern void MUSIC_SetVolume(int32_t volume);
#endif

/* ACTORS passes the reactor shade as a full-width expression. */
/* ACTORS passes the reactor shade as a full-width expression. */

/* Original Build intrinsic from Ken Silverman's BUIL0615/PRAGMAS.H. */

#endif
