#ifndef PLAYER_H
#define PLAYER_H

#include "records.h"

#define MAXPLAYERS 17
#define MAXSPRITES 4096
#define MAXSECTORS 1024

typedef char player_stride[(sizeof(struct player_struct) == 176) ? 1 : -1];
typedef char sprite_stride[(sizeof(struct spritetype) == 38) ? 1 : -1];
typedef char sector_stride[(sizeof(struct sectortype) == 37) ? 1 : -1];

extern struct player_struct ps[MAXPLAYERS];
extern struct spritetype sprite[MAXSPRITES];
extern struct sectortype sector[MAXSECTORS];
extern short sintable[2048];
extern volatile unsigned char keystatus[256];
extern unsigned char synctics, user_visibility, visibility;
extern signed char syncangvel[], syncsvel[], syncvel[];
extern unsigned long syncbits[];
extern long totalclock, lockclock, angvel, svel, vel;
extern short screenpeek, myconnectindex, moustat;
extern short menu_x, menu_y, menu_drag, mouse_sensitivity;
extern short sound_volume, disable_armor;
extern long *actorscrptr[4096];

extern int getangle(long x, long y);
extern int getincangle(short a, long b, short shift);
extern long ksqrt(long square);
extern long krand(void);
#ifndef LAMEDUKE_NATIVE
extern long FX_SetVolume(long volume);
#endif
extern void spritesound(short sound, short i);
/* PLAYER's draw calls use promoted arguments. */
extern void myos();
extern void getmousevalues(short *x, short *y, short *buttons);
extern void hitscan(long x, long y, long z, short sectnum, long xv, long yv, long zv,
    short *hitsect, short *hitwall, short *hitsprite, long *hitx, long *hity, long *hitz);
/* COMPILER_STEERED: CLUB keeps the full return register in its unused local. */
extern int EGS();
extern long setsprite(short i, long x, long y, long z);
/* The native declaration follows sector.c; ld_legacy_checkhitceiling models
   the original PLAYER caller's historical long/char ABI mismatch. */
extern char checkhitceiling(short sect);
extern void checkhitswitch(short wall);
extern void checkhitwall(short wall, long x, long y, long z, short weapon);
extern short findplayer(short i, long *distance);
extern void updatesector(long x, long y, short *sectnum);
extern void clipmove(long *x, long *y, long *z, short *sectnum, long xv, long yv,
    long radius, long ceiling_dist, long floor_dist, long cliptype);
extern void getzrange(long x, long y, long z, short sectnum, long *cz, long *ch,
    long *fz, long *fh, long distance, long cliptype);
extern void stopsound(short sound);
extern short spawn(short i, short tile);
extern void addweapon(short p, short tile, short amount);

/* Original Build inline helper, from the June 1994 PRAGMAS.H: pragma only, no prototype, as in Ken's header. */
#pragma aux klabs = \
    "test eax,eax" \
    "jns skipnegate" \
    "neg eax" \
    "skipnegate:" \
    parm nomemory [eax];

void kickview(short p, short i);
void spawn_pistol_tracer(short p);
void shoot(short i, short tile, unsigned char move_to_hit);
unsigned char animateknuckles(short shade, short p);
void displayweapon(short p);
void getinput(short p);
void update_air(short p);
void processinput(short p);

#endif
