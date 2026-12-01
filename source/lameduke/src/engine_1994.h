#pragma once

#include "build.h"
#include "palette.h"
#include "renderlayer.h"
#include "vfs.h"
#include "v5_io.h"

#include <cctype>
#include <cerrno>
#include <cinttypes>
#include <climits>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#ifdef _WIN32
# include <io.h>
# include <windows.h>
#else
# include <unistd.h>
#endif


uint8_t renderGet19941230SectorSpritePalette(int16_t sectnum);
void renderSet19941230SpritePaletteResolver(uint8_t (*resolver)(int16_t index, int16_t sectnum));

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



extern volatile unsigned char keystatus[256];
extern unsigned char keys[17], option[6], visibility;
extern char spritepal[LD_MAXSPRITES];
extern int32_t totalclock, totalclocklock;
extern short moustat, numextras;
extern extratype extra[MAXEXTRAS];
extern int32_t qsetmode;
extern int ld_sound_enabled;

bool readReplaySetup();
void encodeWorld(uint8_t *sprites, uint8_t *sectors, uint8_t *walls, int16_t *sectorHeads,
                 int16_t *statusHeads, int16_t *sectorPrev, int16_t *sectorNext);
int32_t legacyWallTailRead(uint32_t field);
void legacyWallTailWrite(uint32_t field, int32_t value);

int32_t setsprite(int16_t i, int32_t x, int32_t y, int32_t z);
void ld_rotatepoint(int32_t pivotx, int32_t pivoty, int32_t x, int32_t y, int16_t angle, int32_t *outx, int32_t *outy);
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
void fill_dwords(void *dest, uint32_t value, uint32_t count);
int loadboard(const char *name, int32_t *x, int32_t *y, int32_t *z, int16_t *ang, int16_t *sect);
int loadMapForView(const char *name, vec3_t *pos, int16_t *angle, int16_t *sect);
void initengine();
void loadtile(int32_t tile);
void setgamemode();
void resetparallax();
void makepalookup(int32_t index, char *remap, int8_t r, int8_t g, int8_t b);
void setbrightness(char brightness);
void setview(int32_t x1, int32_t y1, int32_t x2, int32_t y2);
void draw2dscreen(int32_t x, int32_t y, int32_t angle, int32_t zoom, int32_t grid);
void rotatesprite(int32_t x, int32_t y, int32_t zoom, int16_t angle, int16_t tile);
void overwritesprite(int32_t x, int32_t y, int32_t tile, int32_t shade, int32_t flags, int32_t pal);
void permanentwritesprite(int32_t x, int32_t y, int32_t tile, int32_t shade,
                          int32_t x1, int32_t y1, int32_t x2, int32_t y2);
void nextpage();
void int5();
void copybufbyte(intptr_t source, intptr_t dest, int32_t count);
void clearbufbyte(intptr_t dest, int32_t count, int32_t value);

extern uint32_t ld_libc_rand_state;
enum { LD_CLASSIC_WIDTH = 320, LD_CLASSIC_HEIGHT = 200, LD_CLASSIC_PITCH = LD_CLASSIC_WIDTH,
       LD_UI_WIDTH = LD_CLASSIC_WIDTH, LD_UI_HEIGHT = LD_CLASSIC_HEIGHT,
       LD_CAMERA_SIZE = 96, LD_LINEAR_MODE = LD_CLASSIC_HEIGHT,
       LD_MAX_RENDER_DIMENSION = 8192 };

void ld_timer_start();
void ld_timer_stop();
void ld_timer_tick();
void ld_fatal(const char *message);
int ld_rand();
void ld_srand(unsigned seed);
int ld_getch();
void precache();
void qsetmode640350();
void restoreV5Sidecars(const v5_sectortype *sectors, const v5_walltype *walls);

/* Call-site helpers for confirmed original compiler/layout behavior. */
int32_t ld_legacy_sprite_angle(short index);
int32_t ld_legacy_checkhitceiling(short sect);
uwallptr_t ld_legacy_wall(short index);
sectortype *ld_legacy_sector(short index);

void ld_copybuf(intptr_t src, intptr_t dst, int32_t dword_count);

void ld_check_world_extensions();
} // namespace lameduke
