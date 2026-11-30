/* Executable contracts for PLAYER's hitscan result handling. The real shoot
 * and spawn_pistol_tracer bodies are linked with only their engine effects
 * stubbed, so miss outputs can deliberately remain untouched. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "player.h"
#include "ld_compat.h"
#include "ld_con_ref.h"

#define TEST_APLAYER 283
#define TEST_SHOTSPARK1 191
#define TEST_LASERSITE 214
#define TEST_OTHERSHOTSPARK 1210

struct player_struct ps[MAXPLAYERS];
struct spritetype sprite[MAXSPRITES];
struct sectortype sector[MAXSECTORS];
short sintable[2048];
short screenpeek;
short numsectors;
signed char syncangvel[MAXPLAYERS];
const int32_t *ld_con_actor_header(unsigned tile)
{
    (void)tile;
    return NULL;
}

enum hitscan_mode { HIT_UNTOUCHED_MISS, HIT_WALL, HIT_FLOOR, HIT_SPRITE };
static enum hitscan_mode g_hit_mode;
static int g_hitscan_calls;
static short g_hitscan_startsect;
static short g_wall_at_entry;
static int g_check_wall_seed;
static int g_sound31_calls, g_sound31_other;
static int g_egs_calls, g_setsprite_calls, g_switch_calls, g_hitwall_calls;
static int g_ksqrt_calls, g_ceiling_calls;
static int g_egs_index;
static int g_egs_sect, g_egs_tile;
static long g_egs_x, g_egs_y, g_egs_z;
static short g_checkhitwall_index, g_checkhitswitch_index;

static void fail(const char *name, long got, long expected)
{
    fprintf(stderr, "%s: got %ld, expected %ld\n", name, got, expected);
    exit(1);
}

#define CHECK(name, got, expected) do { \
    long check_got = (long)(got); \
    long check_expected = (long)(expected); \
    if (check_got != check_expected) fail((name), check_got, check_expected); \
} while (0)

void hitscan(long x, long y, long z, short sectnum, long xv, long yv, long zv,
             short *hitsect, short *hitwall, short *hitsprite,
             long *hitx, long *hity, long *hitz)
{
    (void)x; (void)y; (void)z; (void)xv; (void)yv; (void)zv;
    ++g_hitscan_calls;
    g_hitscan_startsect = sectnum;
    if (g_check_wall_seed)
        g_wall_at_entry = *hitwall;
    if (g_hit_mode == HIT_UNTOUCHED_MISS) {
        /* Model a no-result path that writes only hitsect and leaves the
         * caller's wall/sprite/XYZ locals untouched. */
        *hitsect = -1;
        return;
    }

    *hitsect = 5;
    *hitx = 1111;
    *hity = 2222;
    *hitz = 3333;
    *hitsprite = -1;
    *hitwall = -1;
    if (g_hit_mode == HIT_WALL)
        *hitwall = 17;
    else if (g_hit_mode == HIT_SPRITE)
        *hitsprite = 23;
}

int EGS(int sect, long x, long y, long z, int cstat, int tile,
        int shade, int xrepeat, int yrepeat, int ang, int xvel, int yvel,
        int owner, int statnum)
{
    int const index = g_egs_index;
    (void)cstat; (void)shade; (void)owner;
    ++g_egs_calls;
    g_egs_sect = sect;
    g_egs_tile = tile;
    g_egs_x = x; g_egs_y = y; g_egs_z = z;
    sprite[index].x = x; sprite[index].y = y; sprite[index].z = z;
    sprite[index].sectnum = (short)sect;
    sprite[index].statnum = (short)statnum;
    sprite[index].picnum = (short)tile;
    sprite[index].ang = (short)ang;
    sprite[index].xvel = (short)xvel;
    sprite[index].yvel = (short)yvel;
    sprite[index].xrepeat = (unsigned char)xrepeat;
    sprite[index].yrepeat = (unsigned char)yrepeat;
    return index;
}

long ksqrt(long value)
{
    ++g_ksqrt_calls;
    return value == 0 ? 0 : 1;
}

long klabs(long value)
{
    return value < 0 ? -value : value;
}

void spritesound(short sound, short index)
{
    (void)index;
    if (sound == 31)
        ++g_sound31_calls;
    else
        ++g_sound31_other;
}

long setsprite(short index, long x, long y, long z)
{
    ++g_setsprite_calls;
    sprite[index].x = x; sprite[index].y = y; sprite[index].z = z;
    return 0;
}

void checkhitswitch(short wall)
{
    ++g_switch_calls;
    g_checkhitswitch_index = wall;
}

void checkhitwall(short wall, long x, long y, long z, short weapon)
{
    (void)x; (void)y; (void)z; (void)weapon;
    ++g_hitwall_calls;
    g_checkhitwall_index = wall;
}

long ld_legacy_checkhitceiling(short sect)
{
    ++g_ceiling_calls;
    (void)sect;
    return 0;
}

short findplayer(short index, long *distance)
{
    (void)index;
    *distance = 1;
    return 0;
}

static void reset_case(void)
{
    memset(ps, 0, sizeof(ps));
    memset(sprite, 0, sizeof(sprite));
    memset(sector, 0, sizeof(sector));
    memset(sintable, 0, sizeof(sintable));
    memset(syncangvel, 0, sizeof(syncangvel));
    numsectors = 16;
    screenpeek = 0;
    g_hit_mode = HIT_UNTOUCHED_MISS;
    g_hitscan_calls = 0;
    g_hitscan_startsect = -999;
    g_wall_at_entry = 999;
    g_check_wall_seed = 0;
    g_sound31_calls = g_sound31_other = 0;
    g_egs_calls = g_setsprite_calls = g_switch_calls = g_hitwall_calls = 0;
    g_ksqrt_calls = g_ceiling_calls = 0;
    g_egs_index = 10;
    g_egs_sect = g_egs_tile = -999;
    g_egs_x = g_egs_y = g_egs_z = -999;
    g_checkhitwall_index = g_checkhitswitch_index = -999;
    ps[0].i = 1;
    ps[0].horiz = 100;
    ps[0].cursectnum = 3;
    ps[0].posx = 100;
    ps[0].posy = 200;
    ps[0].posz = 5000;
    ps[0].ang = 0;
    ps[0].weapon_pos = 0;
    sprite[1].picnum = TEST_APLAYER;
    sprite[1].sectnum = 3;
    sprite[1].x = 100;
    sprite[1].y = 200;
    sprite[1].z = 3000;
    sprite[1].yvel = 0;
    sector[3].ceilingz = 0;
    sector[5].ceilingz = 0;
    sector[5].floorz = 100000;
}

static void test_shoot_invalid_and_missed(void)
{
    reset_case();
    ps[0].cursectnum = -1;
    shoot(1, TEST_SHOTSPARK1, 0);
    CHECK("invalid fire start does not call hitscan", g_hitscan_calls, 0);
    CHECK("invalid fire start preserves sound 31", g_sound31_calls, 1);
    CHECK("invalid fire start creates no spark", g_egs_calls, 0);

    reset_case();
    g_check_wall_seed = 1;
    shoot(1, TEST_SHOTSPARK1, 0);
    CHECK("miss fire calls hitscan", g_hitscan_calls, 1);
    CHECK("miss fire uses player sector", g_hitscan_startsect, 3);
    CHECK("miss fire seeds no-wall sentinel", g_wall_at_entry, -1);
    CHECK("miss fire preserves sound 31", g_sound31_calls, 1);
    CHECK("miss fire preserves prototype pseudo-spark", g_egs_calls, 1);
    CHECK("miss fire spark keeps no-result sector", g_egs_sect, -1);
    CHECK("miss fire spark keeps muzzle x", g_egs_x, 100);
    CHECK("miss fire spark keeps muzzle y", g_egs_y, 200);
    CHECK("miss fire spark uses muzzle z offset", g_egs_z, 5000 + 3584 - 2816);
    CHECK("miss fire uses defined no-wall value", sprite[10].yvel, -1);
}

static void test_shoot_hit_outputs(void)
{
    reset_case();
    g_check_wall_seed = 1;
    g_hit_mode = HIT_WALL;
    shoot(1, TEST_SHOTSPARK1, 0);
    CHECK("wall fire creates one impact sprite", g_egs_calls, 1);
    CHECK("wall fire sprite sector", g_egs_sect, 5);
    CHECK("wall fire sprite tile", g_egs_tile, TEST_OTHERSHOTSPARK);
    CHECK("wall index is stored on spark", sprite[10].yvel, 17);
    CHECK("wall fire sound", g_sound31_calls, 1);

    reset_case();
    g_check_wall_seed = 1;
    g_hit_mode = HIT_FLOOR;
    shoot(1, TEST_SHOTSPARK1, 0);
    CHECK("floor fire creates one impact sprite", g_egs_calls, 1);
    CHECK("floor fire no-wall sentinel reaches spark", sprite[10].yvel, -1);

    reset_case();
    g_check_wall_seed = 1;
    g_hit_mode = HIT_SPRITE;
    shoot(1, TEST_SHOTSPARK1, 0);
    CHECK("sprite fire creates one impact sprite", g_egs_calls, 1);
    CHECK("sprite fire does not invent a wall", sprite[10].yvel, -1);
}

static void test_impact_guard_and_wall_effects(void)
{
    reset_case();
    sprite[1].sectnum = -1;
    g_check_wall_seed = 1;
    shoot(1, TEST_OTHERSHOTSPARK, 1);
    CHECK("invalid impact start does not call hitscan", g_hitscan_calls, 0);
    CHECK("invalid impact start does not read output distance", g_ksqrt_calls, 0);
    CHECK("invalid impact start does not move sprite", g_setsprite_calls, 0);

    reset_case();
    g_check_wall_seed = 1;
    shoot(1, TEST_OTHERSHOTSPARK, 1);
    CHECK("impact miss calls hitscan", g_hitscan_calls, 1);
    CHECK("impact miss seeds no-wall sentinel", g_wall_at_entry, -1);
    CHECK("impact miss returns before distance", g_ksqrt_calls, 0);
    CHECK("impact miss leaves sprite in place", g_setsprite_calls, 0);

    reset_case();
    g_hit_mode = HIT_WALL;
    shoot(1, TEST_OTHERSHOTSPARK, 1);
    CHECK("wall impact reaches setsprite", g_setsprite_calls, 1);
    CHECK("wall impact checks switch", g_switch_calls, 1);
    CHECK("wall impact checks wall", g_hitwall_calls, 1);
    CHECK("wall impact switch index", g_checkhitswitch_index, 17);
    CHECK("wall impact wall index", g_checkhitwall_index, 17);

    reset_case();
    g_hit_mode = HIT_FLOOR;
    shoot(1, TEST_OTHERSHOTSPARK, 1);
    CHECK("floor impact reaches setsprite", g_setsprite_calls, 1);
    CHECK("floor impact has no switch check", g_switch_calls, 0);
    CHECK("floor impact has no wall check", g_hitwall_calls, 0);

    reset_case();
    g_hit_mode = HIT_SPRITE;
    shoot(1, TEST_OTHERSHOTSPARK, 1);
    CHECK("sprite impact reaches setsprite", g_setsprite_calls, 1);
    CHECK("sprite impact has no switch check", g_switch_calls, 0);
    CHECK("sprite impact has no wall check", g_hitwall_calls, 0);
}

static void test_tracer_invalid_and_ordinary_miss(void)
{
    reset_case();
    ps[0].cursectnum = -1;
    spawn_pistol_tracer(0);
    CHECK("invalid tracer start does not call hitscan", g_hitscan_calls, 0);
    CHECK("invalid tracer start creates no marker", g_egs_calls, 0);

    reset_case();
    ps[0].posx = 100; ps[0].posy = 200; ps[0].posz = 10000;
    spawn_pistol_tracer(0);
    CHECK("ordinary tracer miss calls hitscan", g_hitscan_calls, 1);
    CHECK("ordinary tracer miss preserves marker allocation", g_egs_calls, 1);
    CHECK("ordinary tracer miss uses pseudo-sector", g_egs_sect, -1);
    CHECK("ordinary tracer miss uses initialized x", g_egs_x, 100);
    CHECK("ordinary tracer miss uses initialized y", g_egs_y, 200);
    CHECK("ordinary tracer miss uses initialized z", g_egs_z, 10000 + 5376 + 1024);
    CHECK("ordinary tracer miss creates LASERSITE", g_egs_tile, TEST_LASERSITE);
}

static void test_tracer_hit(void)
{
    reset_case();
    g_hit_mode = HIT_WALL;
    spawn_pistol_tracer(0);
    CHECK("wall tracer creates marker", g_egs_calls, 1);
    CHECK("wall tracer uses hit sector", g_egs_sect, 5);
    CHECK("wall tracer creates LASERSITE", g_egs_tile, TEST_LASERSITE);
    CHECK("wall tracer performs one distance calculation", g_ksqrt_calls, 1);

    reset_case();
    g_hit_mode = HIT_FLOOR;
    spawn_pistol_tracer(0);
    CHECK("floor tracer creates marker", g_egs_calls, 1);
    CHECK("floor tracer uses hit sector", g_egs_sect, 5);
}

int main(void)
{
    test_shoot_invalid_and_missed();
    test_shoot_hit_outputs();
    test_impact_guard_and_wall_effects();
    test_tracer_invalid_and_ordinary_miss();
    test_tracer_hit();
    puts("PLAYER ray contract checks passed");
    return 0;
}
