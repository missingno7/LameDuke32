#pragma once

#include "build.h"
#include "palette.h"
#include "renderlayer.h"
#include "vfs.h"

#include <cctype>
#include <cerrno>
#include <cinttypes>
#include <climits>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <io.h>
#include <sys/stat.h>
#include <direct.h>
#ifdef _WIN32
#include <windows.h>
#endif

#ifndef O_BINARY
#define O_BINARY 0
#endif
#define filelength _filelength
#define chsize _chsize
#define __interrupt
#define __far
#define _disable() ((void)0)
#define _enable() ((void)0)

namespace lameduke
{
using ::sectortype;
using ::spritetype;
using ::walltype;
using ::sprite;
using ::sector;
using ::wall;
using ::numwalls;
using ::numsectors;
using ::headspritesect;
using ::headspritestat;
using ::nextspritesect;
using ::nextspritestat;
using ::prevspritesect;
using ::prevspritestat;
using ::sintable;
using ::tilesiz;
using ::waloff;
using ::show2dwall;
using ::show2dsprite;
using ::gotsector;
using ::automapping;
using ::parallaxtype;
extern int16_t numpalookups;

inline const unsigned char *textBytes(const char *text)
{
    return reinterpret_cast<const unsigned char *>(text);
}

enum { LD_MAXSECTORS = 1024, LD_MAXWALLS = 8192, LD_MAXSPRITES = 4096,
       LD_MAXSTATUS = 1024, LD_MAXTILES = 4096, LD_MAXPLAYERS = 17, MAXEXTRAS = 4096 };

#include "ld_host.h"
#include "pragmas.h"
#include "records.h"
#include "ld_animation.h"
#include "ld_audio_legacy.h"
#include "ld_con_metadata.h"
#include "ld_con_ref.h"
#include "ld_actor_state.h"
#include "ld_game.h"
#include "ld_render_effects.h"
#include "ld_compat.h"
#include "ld_v5_io.h"
#include "game_functions.h"

inline int32_t gametext(int32_t x, int32_t y, const char *text, unsigned char shade)
{
    return gametext(x, y, textBytes(text), shade);
}

inline int32_t minitext(int32_t x, int32_t y, const char *text, unsigned char shade)
{
    return minitext(x, y, textBytes(text), shade);
}

extern volatile unsigned char keystatus[256];
extern unsigned char keys[17], option[6], visibility;
extern char spritepal[LD_MAXSPRITES], gotpic[LD_VIEW_TILE_BYTES];
extern int32_t totalclock, totalclocklock, randomseed;
extern short pskyoff[256], pskybits, moustat, numextras;
extern extratype extra[MAXEXTRAS];
extern int32_t qsetmode;
extern int ld_sound_enabled;

void (*_dos_getvect(unsigned vector))(void);
unsigned outp(unsigned port, unsigned value);
void ld_timer_set_bios_chain(int enabled);
void ld_audio_init(int enabled);
int prepareHeadlessReplayAssets();
int runHeadlessReplay(int argc, const char *const *argv);
void encodeWorld(uint8_t *sprites, uint8_t *sectors, uint8_t *walls, int16_t *sectorHeads,
                 int16_t *statusHeads, int16_t *sectorPrev, int16_t *sectorNext);
int32_t legacyWallTailRead(uint32_t field);
void legacyWallTailWrite(uint32_t field, int32_t value);

int32_t krand();
int32_t ld_ksqrt(int32_t value);
int32_t ld_getangle(int32_t x, int32_t y);
int32_t setsprite(int16_t i, int32_t x, int32_t y, int32_t z);
int32_t ld_insertsprite(int16_t sect, int16_t stat);
int32_t ld_deletesprite(int16_t i);
int32_t ld_changespritestat(int16_t i, int16_t stat);
int32_t ld_changespritesect(int16_t i, int16_t sect);
void ld_updatesector(int32_t x, int32_t y, int16_t *sect);
int32_t ld_nextsectorneighborz(int16_t sect, int32_t z, int16_t plane, int16_t direction);
void ld_rotatepoint(int32_t pivotx, int32_t pivoty, int32_t x, int32_t y, int16_t angle, int32_t *outx, int32_t *outy);
int32_t clipinsidebox(int32_t x, int32_t y, int16_t wallnum, int32_t distance);
int32_t ld_cansee(int32_t x1, int32_t y1, int32_t z1, int16_t sect1, int32_t x2, int32_t y2, int32_t z2, int16_t sect2);
int32_t clipmove(int32_t *x, int32_t *y, int32_t *z, int16_t *sectnum, int32_t xv, int32_t yv,
                 int32_t radius, int32_t ceilingclearance, int32_t floorclearance, int32_t cliptype);
int32_t movesprite(int16_t i, int32_t dx, int32_t dy, int32_t dz, int32_t radius,
                   int32_t ceilingclearance, int32_t floorclearance, int32_t cliptype, int32_t tics);
void hitscan(int32_t x, int32_t y, int32_t z, int16_t sectnum, int32_t xv, int32_t yv, int32_t zv,
             int16_t *hitsect, int16_t *hitwall, int16_t *hitsprite, int32_t *hitx, int32_t *hity, int32_t *hitz);
void getzrange(int32_t x, int32_t y, int32_t z, int16_t sectnum, int32_t *cz, int32_t *ch,
               int32_t *fz, int32_t *fh, int32_t distance, int32_t cliptype);
void neartag(int32_t x, int32_t y, int32_t z, int16_t sectnum, int16_t ang,
             int16_t *tagsector, int16_t *tagwall, int16_t *tagsprite, int32_t *distance, int32_t range);
void ld_dragpoint(int16_t wallnum, int32_t x, int32_t y);
int32_t klabs(int32_t value);
int32_t ksgn(int32_t value);
void fill_dwords(void *dest, uint32_t value, uint32_t count);
void getmousevalues(int16_t *x, int16_t *y, int16_t *buttons);
int loadboard(const char *name, int32_t *x, int32_t *y, int32_t *z, int16_t *ang, int16_t *sect);
void call_level_load_hook(char *name);
void initengine();
void uninitengine();
void loadpics(const char *filename);
void loadtile(int32_t tile);
void setgamemode();
void setvmode(int32_t mode);
void qsetmode640480();
void resetparallax();
void makepalookup(int32_t index, char *remap, int8_t r, int8_t g, int8_t b);
void setbrightness(char brightness);
void setview(int32_t x1, int32_t y1, int32_t x2, int32_t y2);
void drawrooms(int32_t x, int32_t y, int32_t z, int32_t angle, int32_t horizon, int32_t sect);
void drawmasks();
void draw2dscreen(int32_t x, int32_t y, int32_t angle, int32_t zoom, int32_t grid);
void rotatesprite(int32_t x, int32_t y, int32_t zoom, int16_t angle, int16_t tile);
void overwritesprite(int32_t x, int32_t y, int32_t tile, int32_t shade, int32_t flags, int32_t pal);
void permanentwritesprite(int32_t x, int32_t y, int32_t tile, int32_t shade,
                          int32_t x1, int32_t y1, int32_t x2, int32_t y2);
void nextpage();
void int5();
void copybuf(intptr_t source, intptr_t dest, int32_t count);
void clearbuf(intptr_t dest, int32_t count, int32_t value);
void copybufbyte(intptr_t source, intptr_t dest, int32_t count);
void clearbufbyte(intptr_t dest, int32_t count, int32_t value);
} // namespace lameduke
