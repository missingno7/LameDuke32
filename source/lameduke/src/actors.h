#ifndef ACTORS_H
#define ACTORS_H

#include "records.h"
#include "ld_actor_state.h"

typedef struct player_struct playertype;

typedef char player_stride[(sizeof(playertype) == 176) ? 1 : -1];

extern playertype ps[LD_MAXPLAYERS];

extern short screenpeek, camsprite;
extern short randomstash;
extern uint32_t syncbits[];
extern unsigned char synctics;

extern int32_t msy[1024], msx[1024];

#endif
