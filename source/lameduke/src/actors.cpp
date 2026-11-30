#include "game_engine.h"

namespace lameduke
{
/* ACTORS: per-tick sprite updates by status list (1 actors, 2 sleeping actors, 4 projectiles, 5 effects, 6 standables, 10 players, 11 music/sound fx) plus small spawn helpers (guts, blood, gibs, nuke, hitradius).
   Status 1/2 keep Ken Silverman's Sep-94 GAME.C meanings ('active monster' / 'monster waiting for you'); the rest is 3D Realms code and the direct ancestor of Duke Nukem 3D 1.5 ACTORS.C (1996):
   ms, movefta, ifsquished, ifhitsectors, ifhitbyweapon, ssp, guts, hitradius, moveweapons, moveexplosions (statnum 5), movestandables, moveplayers, movefx keep their roles there.
   Hard-coded tiles are DEFS.CON names; everything else is handed to the CON interpreter execute(). BINARY_DERIVED. */

#include "actors.h"

/* O6: an ownerless HEAVYHBOMB indexes hittype[-1][0]. The original links
 * ps[17] immediately before hittype, so that word is bytes 0x9c..0x9f of
 * ps[16] (gotweapon[0..3]), little-endian. Read that alias explicitly rather
 * than whatever the native linker places before the array. Other negative
 * owners and out-of-range results select no player. */
static int bomb_owner_player(short owner, int32_t *player)
{
    int32_t value;
    if (owner >= 0 && owner < LD_MAXSPRITES)
        value = hittype[owner][0];
    else if (owner == -1) {
        const unsigned char *alias = ps[16].gotweapon;
        value = (int32_t)((uint32_t)alias[0] | (uint32_t)alias[1] << 8 |
                          (uint32_t)alias[2] << 16 | (uint32_t)alias[3] << 24);
    } else
        return 0;
    if (value < 0 || value >= 17)
        return 0;
    *player = value;
    return 1;
}

/* Ken's PRAGMAS.H sign helper, also used by PREMAP. */

/* Tile names from the prototype DEFS.CON. */
#define RADIUSEXPLOSION 46
#define MASTERSWITCH 51
#define SEENINE 57
#define FLAIR 174
#define SHOTSPARK1 191
#define LASERSITE 214
#define WATERBUBBLE 215
#define BULLET 389
#define BLOOD 488
#define RPG 563
#define REACTOR 620
#define HEAVYHBOMB 721
#define ARMPIECE 870
#define HEADPIECE 874
#define LEGPIECE 878
#define BOUNCEMINE 940
#define WATERDRIP 960
#define GREENSLIME 961
#define OOZ 1122
#define DOORSHOCK 1123
#define SHELL 1165
#define CRANE 1175
#define WATERSPLASH 1190
#define CANWITHSOMETHING 1200
#define OTHERSHOTSPARK 1210
#define CLUB 1230
#define SHARK 1280
#define EXPLOSION 1370
#define STICKSPARK 1404
#define BLUESPARK 1406
#define CAM1 1408

extern int32_t msx[1024], msy[1024];
extern struct user_defs ud;         /* the 21-byte USERDEFS.TMP block defined by GLOBAL */

/* dataown: one object, one name. Code uses the fields of GLOBAL's settings block ud directly; the unused
   externs disable_armor and music_volume in actors.h only keep this unit's symbol slots (docs/BSS_LAYOUT.md). */

/* Give player p the weapon tile and switch to it if new or force is set (Duke 1.5 addweapon role). */
void addweapon(short p, unsigned short weapon, unsigned char force)
{
    switch (weapon) {
    case CLUB:
        if (ps[p].gotweapon[0] == 0 || force) {
            ps[p].weapon_pos = 5;
            ps[p].last_weapon = ps[p].current_weapon;
            ps[p].current_weapon = CLUB;
        }
        ps[p].gotweapon[0] = 1;
        break;
    case SHOTSPARK1:
        if (ps[p].gotweapon[1] == 0 || force) {
            ps[p].weapon_pos = 5;
            ps[p].last_weapon = ps[p].current_weapon;
            ps[p].current_weapon = SHOTSPARK1;
        }
        ps[p].gotweapon[1] = 1;
        break;
    case BULLET:
        if (ps[p].gotweapon[2] == 0 || force) {
            ps[p].weapon_pos = 5;
            ps[p].last_weapon = ps[p].current_weapon;
            ps[p].current_weapon = BULLET;
        }
        ps[p].gotweapon[2] = 1;
        break;
    case HEAVYHBOMB:
        if (ps[p].gotweapon[3] == 0 || force) {
            ps[p].weapon_pos = 5;
            ps[p].last_weapon = ps[p].current_weapon;
            ps[p].current_weapon = HEAVYHBOMB;
        }
        ps[p].gotweapon[3] = 1;
        break;
    case RPG:
        if (ps[p].gotweapon[4] == 0 || force) {
            ps[p].weapon_pos = 5;
            ps[p].last_weapon = ps[p].current_weapon;
            ps[p].current_weapon = RPG;
        }
        ps[p].gotweapon[4] = 1;
        break;
    }
    ps[p].kickback_pic = 0;
}

/* Damage everything in status 1/6/10 within r of sprite i by spawning RADIUSEXPLOSION damage sprites. */
void hitradius(short i, int32_t r, short hp)
{
    unsigned char statlist[3] = { 1, 6, 10 };
    short k, j, hit;
    int32_t dx, dy, dy_squared;

    for (k = 0; k < 3; k++)
        for (j = headspritestat[statlist[k]]; j >= 0; j = nextspritestat[j]) {
            dy = sprite[i].y - sprite[j].y;
            dy_squared = dy * dy;
            dx = sprite[i].x - sprite[j].x;
            if (dx * dx + dy_squared < r * r) {
                /* COMPILER_STEERED: reuse dy for the direction passed to getangle. */
                dy = sprite[j].y - sprite[i].y;
                sprite[i].ang = getangle(sprite[j].x - sprite[i].x, dy);
                if (sprite[j].extra >= 0) {
                    hit = EGS(sprite[j].sectnum, sprite[j].x, sprite[j].y, sprite[j].z,
                        0, RADIUSEXPLOSION, -16, 0, 0, sprite[i].ang, 32, 0, sprite[i].owner, 4);
                    sprite[hit].extra = hp;
                }
            }
        }
}

/* Spawn one moving gib (status 5) of tile gtype from sprite i. */
void spawn_gib(short i, short gtype, short ang, short speed, int32_t zvel)
{
    EGS(sprite[i].sectnum, sprite[i].x, sprite[i].y, sprite[i].z - (36 << 8),
        0, gtype, -16, 24, 24, ang, speed, zvel, i, 5);
}

#define MOVE_ALONG(i, dz, clip) \
    movesprite((i), (sprite[(i)].xvel * engineGetSineTable()[(sprite[(i)].ang + 512) & 2047]) >> 14, \
        (engineGetSineTable()[(short)(sprite[(i)].ang & 2047)] * sprite[(i)].xvel) >> 14, \
        (dz), 128, 1024, 1024, (clip), synctics)

/* Move sprite i by its velocity; 1 if the move was not blocked. */
short ssp(short i, short cliptype)
{
    return MOVE_ALONG(i, sprite[i].zvel, cliptype) == 0;
}

/* CON 'nuke': FLAIR flash plus EXPLOSION at (x,y,z) from sprite i. */
void nuke(int32_t x, int32_t y, int32_t z, short i)
{
    EGS(sprite[i].sectnum, x, y, z + (20 << 8), 2, FLAIR, -127, 96, 48, 0, 0, 0, i, 5);
    spawn(i, EXPLOSION);
}

/* Spawn one BLOOD drop from sprite i. */
void spawn_blood(short i, short at, short ang, short speed)
{
    EGS(sprite[i].sectnum, sprite[i].x, sprite[i].y, sprite[at].z,
        0, BLOOD, -16, 24, 13, ang + (krand() & 127),
        speed + (krand() & 31), -(krand() & 511), i, 5);
}

/* Move sector effector i and drag its walls (msx/msy from T2, angle T3). */
void ms(short i)
{
    int32_t tx, ty;
    short sn, startwall, w, endwall;
    int32_t j;

    sprite[i].x += (sprite[i].xvel * engineGetSineTable()[(sprite[i].ang + 512) & 2047]) >> 14;
    sn = sprite[i].sectnum;
    sprite[i].y += (sprite[i].xvel * engineGetSineTable()[(short)(sprite[i].ang & 2047)]) >> 14;
    j = hittype[i][1];
    startwall = sector[sn].wallptr;
    endwall = sector[sn].wallnum + startwall;
    w = startwall;
    for (; w < endwall; w++) {
        ld_rotatepoint(0, 0, msx[j], msy[j], hittype[i][2] & 2047, &tx, &ty);
        j++;
        dragpoint(w, sprite[i].x + tx, sprite[i].y + ty, 0);
    }
    {
        int32_t index = i;
        int32_t z = sprite[index].z, y = sprite[index].y, x = sprite[index].x;
        setsprite(index, x, y, z);
    }
}

/* Wake status-2 actors that can see a player (Duke 1.5 movefta; check_fta_sounds inline). */
void movefta(void)
{
    short i, nexti, p;

    for (i = headspritestat[STAT_ZOMBIEACTOR]; i >= 0; i = nexti) {
        int32_t dist;

        nexti = nextspritestat[i];
        p = findplayer(i, &dist);
        if (cansee(sprite[i].x, sprite[i].y, sprite[i].z - (sprite[i].yrepeat << 7),
                sprite[i].sectnum, ps[p].posx, ps[p].posy, ps[p].posz - (16 << 8),
                ps[p].cursectnum)) {
            switch ((unsigned short)sprite[i].picnum) {
            case 408:
                spritesound(21, i);
                FTA(0);
                break;
            case 490: case 1680:
                spritesound(20, i);
                FTA(0);
                break;
            case 579: case 1536:
                spritesound(22, i);
                FTA(3);
                break;
            case 38: case 1125:
                FTA(1);
                break;
            case REACTOR:
                FTA(2);
                break;
            case 60:
                FTA(6);
                break;
            }
            changespritestat(i, STAT_ACTOR);
        }
    }
}

/* Crush test for sprite i in a closing sector; returns i if squished, else -1. */
short ifsquished(short i, short p)
{
    short sn = sprite[i].sectnum;
    short result;

    if (sector[sn].floorz - sector[sn].ceilingz < (28 << 8)
        && (sector[sn].lotag & 0x8000) == 0 && (sector[sn].lotag & 0x7fff) != 0) {
        if ((short)(sector[sn].lotag & 0x7fff) != 23)
            sector[sn].ceilingz -= 4 << 8;
        result = i;
        sprite[i].z = sector[sprite[i].sectnum].floorz;
        switch ((unsigned short)sprite[i].picnum) {
        case 408: case 490: case 631: case 1536: case 1680: case 1820:
            ps[p].squashable++;
            sprite[result].xvel = 0;
            sprite[result].cstat &= ~1;
            FTA(10);
            return result;
        case 579:
            sprite[i].xvel = 0;
            ps[p].squashable++;
            FTA(10);
            return i;
        }
        return result;
    }
    return -1;
}

/* First status-5 effect sprite in sprite i's sector, or -1 (Duke 1.5 ifhitsectors). */
short ifhitsectors(short i)
{
    short j, sn = sprite[i].sectnum;

    for (j = headspritestat[STAT_MISC]; j >= 0; j = nextspritestat[j])
        if (sn == sprite[j].sectnum && sprite[j].picnum != LASERSITE)
            return j;
    return -1;
}

/* Projectile (status 4) touching sprite i: apply its damage and return it, else -1. */
short ifhitbyweapon(short i)
{
    short j;

    for (j = headspritestat[STAT_PROJECTILE]; j >= 0; j = nextspritestat[j])
        if (i != j && sprite[j].owner != i
            && klabs(sprite[i].x - sprite[j].x) + klabs(sprite[i].y - sprite[j].y) < 768
            && klabs((sprite[i].z - sprite[j].z) >> 8) <= 48) {
            if (sprite[i].statnum != STAT_EFFECTOR) {
                sprite[i].extra -= sprite[j].extra;
                sprite[i].xvel = sprite[j].xvel;
                sprite[i].ang = sprite[j].ang;
                if ((sprite[i].statnum == STAT_ACTOR || sprite[i].statnum == STAT_PLAYER)
                    && sprite[j].picnum == BULLET)
                    spawn(i, STICKSPARK);
            }
            return j;
        }
    return -1;
}

/* CON 'guts': throw arm, leg and head pieces from sprite i. */
void guts(short i)
{
    spawn_gib(i, ARMPIECE, sprite[i].ang + 1536, 64, -623);
    spawn_gib(i, ARMPIECE, sprite[i].ang - 512, 48, -447);
    sprite[i].z += 8 << 8;
    spawn_gib(i, LEGPIECE, sprite[i].ang + 512, 32, -508);
    spawn_gib(i, LEGPIECE, sprite[i].ang - 512, 24, -768);
    sprite[i].z -= 8 << 8;
    spawn_gib(i, HEADPIECE, sprite[i].ang - 1024, 32, -768);
}

#define FALL(s) do { \
    if ((s)->z < sector[(s)->sectnum].floorz) { \
        if ((s)->zvel < 2048) \
            (s)->zvel += 256; \
        (s)->z += (s)->zvel; \
    } else { \
        (s)->zvel = 0; \
        (s)->z = sector[(s)->sectnum].floorz; \
    } \
} while (0)

#define HURT(p, damage) do { \
    if (ud.debug == 0 && ps[(p)].shield_amount > 0) \
        ps[(p)].shield_amount -= 4; \
    else if (ps[(p)].health > 0) \
        ps[(p)].health -= (damage); \
    else \
        ps[(p)].health = 0; \
} while (0)

/* Update active actors (status 1): hard-coded tiles here, everything else through CON execute(). */
void moveactors(void)
{
    short j;
    int32_t dist;
    int32_t l;
    short i;
    short nexti;
    int32_t *t;
    int32_t zoffset;
    short zstep;
    short sect;
    short p;

    for (i = headspritestat[STAT_ACTOR]; i >= 0; i = nexti) {
        short pic;

        nexti = nextspritestat[i];
        p = findplayer(i, &dist);
        sect = sprite[i].sectnum;
        t = hittype[i];
        if (sprite[i].picnum == CAM1) {
            if (dist < 2048)
                camsprite = i;
            continue;
        }
        if (sprite[i].picnum == MASTERSWITCH) {
            /* Fire an armed master switch when its countdown expires. */
            if (sprite[i].yvel != 1)
                continue;
            sprite[i].hitag--;
            if (sprite[i].hitag > 0)
                continue;
            operatesectors(sect, i);
            for (j = headspritesect[sect]; j >= 0; j = nextspritesect[j]) {
                if (sprite[j].statnum == STAT_EFFECTOR)
                    switch (sprite[j].lotag) {
                    case 2:
                    case 21:
                        LD_ACTOR_SCALAR(hittype[j][0]) = 1;
                        break;
                    case 3:
                        LD_ACTOR_SCALAR(hittype[j][4]) = 1;
                        break;
                    case 23:
                        sprite[i].shade = 1;
                        break;
                    }
                else if (sprite[j].statnum == STAT_STANDABLE) {
                    pic = sprite[j].picnum;
                    if (pic == SEENINE)
                        sprite[j].shade = -31;
                }
            }
            deletesprite(i);
            continue;
        }
        if (sprite[i].picnum == SHARK) {
            unsigned char frames[4] = { 0, 1, 0, 3 };

            if (MOVE_ALONG(i, sprite[i].zvel, 0))
                sprite[i].ang += 1024;
            LD_ACTOR_MODIFY(t[1])++;
            j = ifhitbyweapon(i);
            if (j >= 0) {
                if (sprite[i].extra < 0) {
                    /* COMPILER_STEERED: the addend order affects register allocation. */
                    ps[screenpeek].score = ps[screenpeek].score + 5000;
                    spawn(i, EXPLOSION);
                    deletesprite(i);
                    continue;
                }
                LD_ACTOR_SCALAR(t[2]) = -1;
                sprite[i].ang += 1024;
            }
            switch (t[2]) {
            case 0:
                if ((krand() >> 8) >= 251) {
                    LD_ACTOR_SCALAR(t[2]) = 1;
                    goto shark_steer;
                }
                /* fall through */
            case -1:
                if (t[2] == -1)
                    LD_ACTOR_MODIFY(t[2])++;
shark_steer:
                /* j keeps the hit index when the shark steers toward the player. */
                if ((krand() >> 8) >= 247)
                    sprite[i].ang += getincangle(sprite[i].ang, getangle(ps[p].posx - sprite[i].x, ps[p].posy - sprite[i].y), 2);
                else {
                    j = engineGetSineTable()[(t[1] << 4) & 2047] >> 8;
                    sprite[i].ang += j;
                }
                /* COMPILER_STEERED: use the strict lower steering bound. */
                if (j < -32 || j >= 33) {
                    /* COMPILER_STEERED: separate stores preserve the SHARK case targets. */
                    if (j < 0)
                        LD_ACTOR_SCALAR(t[0]) = 4;
                    else
                        LD_ACTOR_SCALAR(t[0]) = 2;
                    if (sprite[i].xvel > 64)
                        sprite[i].xvel -= 8;
                } else {
                    LD_ACTOR_SCALAR(t[0]) = frames[t[1] & 3];
                    if (sprite[i].xvel < 112)
                        sprite[i].xvel += 8;
                }
                break;
            case 1:
                if (ps[p].posz + 768 < sprite[i].z)
                    sprite[i].z -= 1024;
                else if (ps[p].posz - 768 > sprite[i].z)
                    sprite[i].z += 1024;
                sprite[i].ang = sprite[i].ang + getincangle(sprite[i].ang, getangle(ps[p].posx - sprite[i].x, ps[p].posy - sprite[i].y), 3);
                if (sprite[i].xvel < 144) {
                    LD_ACTOR_SCALAR(t[0]) = frames[t[1] & 3];
                    sprite[i].xvel += 16;
                } else
                    LD_ACTOR_SCALAR(t[0]) = 0;
                if (dist < 768) {
                    if ((krand() >> 8) >= 247)
                        LD_ACTOR_SCALAR(t[2]) = 2;
                    else
                        LD_ACTOR_SCALAR(t[2]) = 0;
                    sprite[i].ang += 1024;
                }
                break;
            case 2:
                sprite[i].x = ps[p].posx + (engineGetSineTable()[(ps[p].ang + 512) & 2047] >> 6);
                sprite[i].y = (engineGetSineTable()[ps[p].ang & 2047] >> 6) + ps[p].posy;
                sprite[i].z = ps[p].posz + 3072;
                LD_ACTOR_SCALAR(t[0]) = frames[t[1] & 3];
                ps[p].ang += engineGetSineTable()[(t[1] << 8) & 2047] >> 12;
                sprite[i].ang = ps[p].ang + 1024;
                if ((krand() >> 8) >= 223)
                    LD_ACTOR_SCALAR(t[2]) = 0;
                break;
            }
            continue;
        }
        if (sprite[i].picnum == OOZ) {
            if (++LD_ACTOR_MODIFY(t[0]) > 1024) {
                deletesprite(i);
                continue;
            }
            if (dist > 0x2000) {
                deletesprite(i);
                continue;
            }
            j = klabs(sector[sect].ceilingz - sector[sect].floorz) >> 9;
            sprite[i].yrepeat = j;
            sprite[i].xrepeat = 25 - (j >> 1);
            sprite[i].z = sector[sect].floorz;
            continue;
        }
        if (sprite[i].picnum >= 961 && sprite[i].picnum <= 968) {
            LD_ACTOR_MODIFY(t[1]) += 128;
            if (t[0] == -4) {
                setsprite(i, sprite[i].x, sprite[i].y, sprite[i].z);
                sprite[i].cstat &= ~8;
                sprite[i].ang = ps[p].ang;
                if (syncbits[p] & SB_FIRE) {
                    ps[p].kickback_pic = 0;
                    sprite[i].xvel = 128;
                    sprite[i].zvel = ((100 - ps[p].horiz) << 4) - 512;
                    LD_ACTOR_SCALAR(t[0]) = 0;
                    ps[p].somethingonplayer = -1;
                }
                sprite[i].z = ps[p].posz - t[2] + 2048;
                sprite[i].z += (100 - ps[p].horiz) << 4;
                if (t[2] > 512)
                    LD_ACTOR_MODIFY(t[2]) -= 128;
                if (t[2] < 348)
                    LD_ACTOR_MODIFY(t[2]) += 128;
                if (t[3] > 0) {
                    short frames[8] = { 5, 5, 6, 6, 7, 7, 6, 5 };

                    sprite[i].picnum = 961 + frames[t[3]];
                    if (t[3] == 4) {
                        HURT(p, 5);
                        spritesound(13, ps[p].i);
                    }
                    if (t[3] < 7)
                        LD_ACTOR_MODIFY(t[3])++;
                    else
                        LD_ACTOR_SCALAR(t[3]) = 0;
                } else {
                    sprite[i].picnum = 966;
                    if ((krand() >> 8) >= 223)
                        LD_ACTOR_SCALAR(t[3]) = 1;
                }
                sprite[i].xrepeat = (engineGetSineTable()[t[1] & 2047] >> 13) + 20;
                sprite[i].yrepeat = (engineGetSineTable()[t[1] & 2047] >> 13) + 15;
                sprite[i].x = ps[p].posx + (engineGetSineTable()[(ps[p].ang + 512) & 2047] >> 7);
                sprite[i].y = ps[p].posy + (engineGetSineTable()[ps[p].ang & 2047] >> 7);
                continue;
            }
            if (sprite[i].xvel < 64 && dist < 512 && ps[p].somethingonplayer == -1) {
                ps[p].somethingonplayer = i;
                if (t[0] == 3 || t[0] == 2)
                    LD_ACTOR_SCALAR(t[2]) = 3072;
                else
                    LD_ACTOR_SCALAR(t[2]) = -3328;
                LD_ACTOR_SCALAR(t[0]) = -4;
            } else if (t[0] == -3) {
                if (sprite[i].xrepeat > 4)
                    sprite[i].xrepeat -= 4;
                if (sprite[i].yrepeat <= 4)
                    deletesprite(i);
                else
                    sprite[i].yrepeat -= 4;
                continue;
            }
            j = ifhitbyweapon(i);
            if (j >= 0) {
                ps[p].score += 1000;
                if (sprite[j].picnum == BULLET) {
                    LD_ACTOR_SCALAR(t[0]) = -3;
                    continue;
                }
                if ((krand() >> 8) >= 251 && klabs(sector[sect].floorz - sector[sect].ceilingz) < 49152
                    && (t[0] == 0 || t[0] == 2))
                    LD_ACTOR_MODIFY(t[0])++;
            }
            if (t[0] == -1) {
                FALL(&sprite[i]);
                sprite[i].picnum = 965;
                sprite[i].cstat &= ~8;
                if (sprite[i].yrepeat > 62)
                    guts(i);
                if (sprite[i].xrepeat > 32)
                    sprite[i].xrepeat -= krand() & 7;
                if (sprite[i].yrepeat > 16)
                    sprite[i].yrepeat -= krand() & 7;
                else {
                    sprite[i].xrepeat = 40;
                    sprite[i].yrepeat = 16;
                    sprite[i].owner = -1;
                    LD_ACTOR_SCALAR(t[0]) = 0;
                }
                continue;
            }
            if (t[0] == -2) {
                FALL(&sprite[i]);
                /* COMPILER_STEERED: read the owner angle before stopping it and set the animation frame after the coordinates. */
                l = sprite[sprite[i].owner].ang;
                sprite[sprite[i].owner].xvel = 0;
                sprite[i].y = (engineGetSineTable()[l & 2047] >> 11) + sprite[sprite[i].owner].y;
                sprite[i].z = sprite[sprite[i].owner].z;
                sprite[i].x = (engineGetSineTable()[(l + 512) & 2047] >> 11) + sprite[sprite[i].owner].x;
                sprite[i].picnum = 963 + (randomstash & 1);
                if (sprite[i].yrepeat < 64)
                    sprite[i].yrepeat += 2;
                else if (sprite[i].xrepeat < 32)
                    sprite[i].xrepeat += 4;
                else {
                    LD_ACTOR_SCALAR(t[0]) = -1;
                    dist = klabs(sprite[i].x - sprite[sprite[i].owner].x) + klabs(sprite[i].y - sprite[sprite[i].owner].y);
                    if (dist < 768)
                        deletesprite(sprite[i].owner);
                }
                continue;
            }
            /* Check randomly for an actor to swallow. */
            if ((krand() >> 8) >= 223)
                for (j = headspritesect[sect]; j >= 0; j = nextspritesect[j])
                    switch (sprite[j].picnum) {
                    case 408: case 490: case 1536: case 1680: case 1820:
                        if (klabs(sprite[i].x - sprite[j].x) + klabs(sprite[i].y - sprite[j].y) < 768
                            && klabs(sprite[i].z - sprite[j].z) < 8192) {
                            sprite[i].owner = j;
                            LD_ACTOR_SCALAR(t[0]) = -2;
                            LD_ACTOR_SCALAR(t[1]) = 0;
                            goto BOLT;
                        }
                    }
            /* Moving on the ground or ceiling. */
            if (t[0] == 0 || t[0] == 2) {
                sprite[i].picnum = GREENSLIME;
                if (t[0] == 2) {
                    sprite[i].zvel = 0;
                    sprite[i].cstat &= ~8;
                    if (sector[sect].ceilingz + 6144 < sprite[i].z) {
                        sprite[i].z += 2048;
                        LD_ACTOR_MODIFY(t[0])++;
                        continue;
                    }
                } else {
                    sprite[i].cstat |= 8;
                    if (sprite[i].z < sector[sprite[i].sectnum].floorz) {
                        if (sprite[i].zvel < 2048)
                            sprite[i].zvel += 256;
                        sprite[i].z += sprite[i].zvel;
                    } else {
                        sprite[i].zvel = 0;
                        sprite[i].z = sector[sprite[i].sectnum].floorz;
                    }
                }
                MOVE_ALONG(i, sprite[i].zvel, 0);
                if (sprite[i].xvel > 96) {
                    sprite[i].xvel -= 2;
                    continue;
                }
                if (sprite[i].xvel < 32)
                    sprite[i].xvel += 4;
                sprite[i].xvel = 64 - (engineGetSineTable()[(t[1] + 512) & 2047] >> 9);
                sprite[i].ang += getincangle(sprite[i].ang, getangle(ps[p].posx - sprite[i].x, ps[p].posy - sprite[i].y), 3);
                sprite[i].xrepeat = (engineGetSineTable()[(t[1] + 512) & 2047] >> 11) + 36;
                sprite[i].yrepeat = (engineGetSineTable()[t[1] & 2047] >> 13) + 16;
                if ((krand() >> 8) >= 251 && klabs(sector[sect].floorz - sector[sect].ceilingz) < 49152) {
                    sprite[i].zvel = 0;
                    LD_ACTOR_MODIFY(t[0])++;
                }
            }
            if (t[0] == 1) {
                sprite[i].picnum = GREENSLIME;
                if (sprite[i].yrepeat < 40)
                    sprite[i].yrepeat += 8;
                if (sprite[i].xrepeat > 8)
                    sprite[i].xrepeat -= 4;
                if (sprite[i].zvel > -3072)
                    sprite[i].zvel -= 348;
                /* COMPILER_STEERED: hold the rising slime height through the ceiling test. */
                l = sprite[i].z + sprite[i].zvel;
                sprite[i].z = l;
                if (sector[sect].ceilingz + 4096 > l) {
                    sprite[i].z = sector[sect].ceilingz + 4096;
                    sprite[i].xvel = 0;
                    LD_ACTOR_MODIFY(t[0])++;
                }
            }
            if (t[0] == 3) {
                sprite[i].picnum = 962;
                if (sprite[i].zvel < 3072)
                    sprite[i].zvel += 348;
                sprite[i].z += sprite[i].zvel;
                if (sector[sect].floorz - 0x2000 < sprite[i].z) {
                    sprite[i].yrepeat -= 4;
                    sprite[i].xrepeat += 2;
                } else {
                    if (sprite[i].yrepeat < 36)
                        sprite[i].yrepeat += 8;
                    if (sprite[i].xrepeat > 8)
                        sprite[i].xrepeat -= 4;
                }
                if (sector[sect].floorz - 2048 < sprite[i].z) {
                    sprite[i].z = sector[sect].floorz - 2048;
                    LD_ACTOR_SCALAR(t[0]) = 0;
                    sprite[i].xvel = 0;
                }
            }
        } else if (sprite[i].picnum == WATERDRIP) {
            /* A drip: grows on the ceiling, falls, splashes. */
            if (dist > 0x2000)
                continue;
            if (t[0] == 0) {
                if (t[1] > 0)
                    LD_ACTOR_MODIFY(t[1])--;
                else {
                    sprite[i].yrepeat++;
                    sprite[i].xrepeat -= 2;
                    if (sprite[i].yrepeat > 8) {
                        LD_ACTOR_SCALAR(t[0]) = 1;
                        sprite[i].xrepeat = 8;
                    }
                }
            }
            if (t[0] == 1) {
                FALL(&sprite[i]);
                if (sector[sect].floorz - 2048 < sprite[i].z) {
                    LD_ACTOR_SCALAR(t[0]) = 2;
                    spritesound(17, i);
                }
            }
            if (t[0] == 2) {
                sprite[i].xrepeat += 8;
                sprite[i].yrepeat -= 2;
                if (sprite[i].yrepeat < 2) {
                    sprite[i].z = sector[sect].ceilingz + 512;
                    LD_ACTOR_SCALAR(t[0]) = 0;
                    LD_ACTOR_SCALAR(t[1]) = krand() & 31;
                    sprite[i].xrepeat = 16;
                    sprite[i].yrepeat = 0;
                }
            }
        } else if (sprite[i].picnum >= 930 && sprite[i].picnum <= 931) {
            /* Floor (930) and ceiling (931) turrets. */
            j = ifhitbyweapon(i);
            if (j >= 0) {
                LD_ACTOR_SCALAR(t[4]) = 0;
                if (sprite[i].extra < 0) {
                    ps[p].score += 1000;
                    spawn(i, EXPLOSION);
                    for (dist = 0; dist < 30; dist += 3)
                        EGS(sect, sprite[i].x, sprite[i].y, sprite[i].z, 0, (short)(krand() % 11 + 235), -8, 32, 32,
                            krand() & 2047, (krand() & 128) + 64, -(krand() & 511) - 512, i, 5);
                    ps[p].actors_killed++;
                    LD_ACTOR_SCALAR(t[0]) = 2;
                    sprite[i].xrepeat = sprite[i].yrepeat = 0;
                }
            }
            if (t[0] == 0) {
                LD_ACTOR_SCALAR(t[4]) = 0;
                if (sprite[i].xrepeat == 0) {
                    deletesprite(i);
                    continue;
                }
                if (dist < 4096) {
                    if (klabs(sprite[i].z - ps[p].posz) < 2048) {
                        LD_ACTOR_SCALAR(t[1]) = 0;
                        LD_ACTOR_MODIFY(t[0])++;
                    } else {
                        zstep = ksgn(ps[p].posz - sprite[i].z) << 11;
                        sprite[i].z += zstep;
                        if (sprite[i].picnum == 930)
                            sector[sect].floorz += zstep;
                        else
                            sector[sect].ceilingz += zstep;
                    }
                }
            }
            if (t[0] == 1) {
                sprite[i].ang += getincangle(sprite[i].ang, getangle(ps[p].posx - sprite[i].x, ps[p].posy - sprite[i].y), 1) << 1;
                sprite[i].ang &= 0xff80;
                if (++LD_ACTOR_MODIFY(t[1]) < 8) {
                    LD_ACTOR_MODIFY(t[4]) ^= 1;
                    if (t[4]) {
                        sprite[i].z -= 0x2000;
                        shoot(i, BULLET, 0);
                        /* COMPILER_STEERED: set the shade before restoring the firing height. */
                        sprite[i].shade = -16;
                        sprite[i].z += 0x2000;
                    }
                } else {
                    /* COMPILER_STEERED: set the idle shade before clearing the turret timer. */
                    sprite[i].shade = 4;
                    LD_ACTOR_SCALAR(t[1]) = 0;
                    if (dist > 1024) {
                        LD_ACTOR_SCALAR(t[0]) = 4;
                        goto wait;
                    }
                }
            }
            if (t[0] == 2) {
                LD_ACTOR_SCALAR(t[4]) = 0;
                if (sprite[i].picnum == 930) {
                    sprite[i].z += 2048;
                    sector[sect].floorz += 2048;
                    if (sector[sect].floorz > t[3]) {
                        LD_ACTOR_SCALAR(t[0]) = 0;
                        continue;
                    }
                } else {
                    sprite[i].z -= 2048;
                    sector[sect].ceilingz -= 2048;
                    if (sector[sect].ceilingz < t[3]) {
                        LD_ACTOR_SCALAR(t[0]) = 0;
                        continue;
                    }
                }
            }
            if (t[0] > 3) {
wait:
                LD_ACTOR_MODIFY(t[0])++;
                if (dist > 4096)
                    LD_ACTOR_SCALAR(t[0]) = 2;
                else if (t[0] > 10)
                    LD_ACTOR_SCALAR(t[0]) = 1;
                sprite[i].ang = getangle(ps[p].posx - sprite[i].x, ps[p].posy - sprite[i].y);
            }
        } else if (sprite[i].picnum == HEAVYHBOMB) {
            int32_t player = 0;
            int has_player = bomb_owner_player(sprite[i].owner, &player);
            j = ifsquished(i, p);
            if (j >= 0 && sprite[i].extra < 0 && has_player)
                ps[player].hbomb_on = 0;
            FALL(&sprite[i]);
            if (sprite[i].xvel > 0) {
                sprite[i].xvel -= 4;
                if (sprite[i].xvel & 8)
                    sprite[i].cstat ^= 4;
            } else
                sprite[i].xvel = 0;
            MOVE_ALONG(i, sprite[i].zvel, 0);
            if (has_player && ps[player].hbomb_on == 0 && ps[player].i == sprite[i].owner) {
                sprite[i].yvel++;
                if (sprite[i].xrepeat || sprite[i].yrepeat) {
                    sprite[i].xrepeat = sprite[i].yrepeat = 0;
                    hitradius(i, 3092, sprite[i].extra);
                }
                if (sprite[i].yvel & 1)
                    for (j = 0; j < 2047; j += 256)
                        EGS(sprite[i].sectnum, sprite[i].x, sprite[i].y, sprite[i].z - (sprite[i].yvel << 10), 0,
                            EXPLOSION, -127, 48, 48, j, 0, 0, i, 5);
                if (sprite[i].yvel > 20)
                    deletesprite(i);
            } else if (dist > 512 && dist < 768) {
                ps[p].ammo_h_amount++, addweapon(p, HEAVYHBOMB, 1);
                deletesprite(i);
            }
        } else if (sprite[i].picnum == DOORSHOCK) {
            if (dist > 0x2000)
                continue;
            j = klabs(sector[sect].ceilingz - sector[sect].floorz) >> 9;
            sprite[i].xrepeat = 16;
            sprite[i].yrepeat = j + 8;
            sprite[i].z = sector[sect].floorz;
        } else if (sprite[i].picnum == 32) {
            /* Touch plate: range (lotag + hitag << 16) >> 13, or a player standing in its sector. */
            l = (sprite[i].lotag + (sprite[i].hitag << 16)) >> 13;
            if (l != 0 && sprite[i].hitag != 0) {
                if (dist < l && klabs(sprite[i].z - ps[p].posz) < 12288) {
                    if (t[0] == 0) {
                        LD_ACTOR_SCALAR(t[0]) = 1;
                        operatemasterswitches(sprite[i].lotag);
                        operateactivators(sprite[i].lotag);
                    }
                } else
                    LD_ACTOR_SCALAR(t[0]) = 0;
            } else {
                j = checkcursectnums(sect);
                if (j >= 0 && ps[j].on_ground) {
                    if (t[0] == 0) {
                        LD_ACTOR_SCALAR(t[0]) = 1;
                        operatemasterswitches(sprite[i].lotag);
                        operateactivators(sprite[i].lotag);
                    }
                } else
                    LD_ACTOR_SCALAR(t[0]) = 0;
            }
        } else if (sprite[i].picnum >= 305 && sprite[i].picnum <= 308) {
            /* Flickering light. */
            if (dist > 0x2000)
                continue;
            if (t[3] == 0)
                LD_ACTOR_SCALAR(t[3]) = sector[sect].floorshade;
            for (;;) {
                if (t[2]) {
                    LD_ACTOR_MODIFY(t[2])--;
                    sector[sect].floorshade = 20;
                    sector[sect].ceilingshade = 20;
                    goto BOLT;
                }
                if ((sprite[i].xrepeat | sprite[i].yrepeat) == 0) {
                    sprite[i].xrepeat = t[0];
                    sprite[i].yrepeat = t[1];
                    break;
                }
                if (krand() & 8)
                    break;
                LD_ACTOR_SCALAR(t[0]) = sprite[i].xrepeat;
                LD_ACTOR_SCALAR(t[1]) = sprite[i].yrepeat;
                LD_ACTOR_SCALAR(t[2]) = randomstash & 4;
                sprite[i].xrepeat = sprite[i].yrepeat = 0;
            }
            l = randomstash & 7;
            sprite[i].xrepeat = l + 8;
            sprite[i].picnum++;
            if (l & 1)
                sprite[i].cstat ^= 2;
            if (dist < 512)
                spritesound(24, i);
            if (sprite[i].picnum == 309)
                sprite[i].picnum = 305;
            if (sprite[i].picnum & 1) {
                sector[sect].floorshade = 0;
                sector[sect].ceilingshade = 0;
            } else {
                sector[sect].floorshade = 20;
                sector[sect].ceilingshade = 20;
            }
        } else if (sprite[i].picnum >= REACTOR && sprite[i].picnum <= 625) {
            if ((krand() >> 8) >= 63)
                sprite[i].picnum = 620 + t[2];
            else
                sprite[i].picnum = 623 + t[2];
            if (++LD_ACTOR_MODIFY(t[2]) == 3)
                LD_ACTOR_SCALAR(t[2]) = 0;
            if (dist < 4096) {
                LD_ACTOR_MODIFY(t[0]) += 128;
                myos(246, 18, 611, (engineGetSineTable()[t[0] & 2047] >> 11) + 8, 1);
                if (t[3] == 0) {
                    spritesound(26, i);
                    LD_ACTOR_SCALAR(t[3]) = 1;
                }
            } else {
                LD_ACTOR_SCALAR(t[3]) = 0;
                stopsound(26);
            }
            if (t[1]) {
                if (++LD_ACTOR_MODIFY(t[1]) == 24) {
                    ps[screenpeek].score += 100000;
                    stopsound(26);
                    deletesprite(i);
                    continue;
                }
                sprite[i].ang += 300;
                sprite[i].z -= 6144;
                shoot(i, 0, 1);
                sprite[i].z += 6144;
                switch (t[1]) {
                case 2:
                    for (j = headspritestat[STAT_EFFECTOR]; j >= 0; j = nextspritestat[j])
                        if (sprite[j].lotag == 3)
                            LD_ACTOR_SCALAR(hittype[j][4]) = 1;
                case 4:
                case 7:
                case 10:
                case 15:
                    /* COMPILER_STEERED: stage the flare coordinates around the random height draw. */
                    {
                        int32_t x;
                        int32_t y;

                        x = sprite[i].x;
                        y = sprite[i].y;
                        zoffset = krand() & 0x3FFF;
                        EGS(sprite[i].sectnum, x, y, sprite[i].z - zoffset + 5120, 2, FLAIR,
                            -127, 96, 48, 0, 0, 0, i, 5);
                    }
                    spawn(i, EXPLOSION);
                    for (j = 0; j < 16; j += 2)
                        EGS(sect, sprite[i].x, sprite[i].y, sprite[i].z + (j << 9), 0, 235, -8, 32, 32,
                            sprite[i].ang, (krand() & 255) + 128, -(krand() & 1023), i, 5);
                }
            }
            if (t[1] == 0) {
                j = ifhitbyweapon(i);
                if (j >= 0 && sprite[i].extra < 0)
                    LD_ACTOR_SCALAR(t[1]) = 1;
            }
        } else if (sprite[i].picnum == 265) {
            sprite[i].owner += 8;
            if (sprite[i].owner < 128)
                sprite[i].ang += 8;
            else if (sprite[i].owner < 384)
                sprite[i].ang -= 8;
            else if (sprite[i].owner < 512)
                sprite[i].ang += 8;
            else {
                sprite[i].owner = 8;
                sprite[i].ang += 16;
            }
        } else if (sprite[i].picnum == 273) {
            if (dist > 4096)
                continue;
            FALL(&sprite[i]);
            if (++LD_ACTOR_MODIFY(t[0]) > 1024) {
                deletesprite(i);
                continue;
            }
            if (MOVE_ALONG(i, sprite[i].zvel, 0)) {
                sprite[i].z = sector[sect].floorz;
                if (sector[sect].lotag == 1)
                    deletesprite(i);
            }
        } else if (sprite[i].picnum == 263) {
            if (dist > 4096)
                continue;
            j = ifhitbyweapon(i);
            if (j >= 0 && sprite[i].extra < 0) {
                sprite[i].picnum = 273;
                LD_ACTOR_SCALAR(t[0]) = 0;
                sprite[i].cstat &= ~1;
                continue;
            }
            switch (t[0]) {
            case 0:
                if (dist < 4096)
                    LD_ACTOR_MODIFY(t[0])++;
                break;
            case 1:
                LD_ACTOR_MODIFY(t[0])++;
                sprite[i].ang = getangle(ps[p].posx - sprite[i].x, ps[p].posy - sprite[i].y);
                /* COMPILER_STEERED: adding the height offset first affects the state switch. */
                if (dist != 0)
                    sprite[i].zvel = ((ps[p].posz + 2048 - sprite[i].z) << 8) / dist;
                sprite[i].xvel = 16;
                break;
            case 2:
                if (sprite[i].zvel > -1024)
                    sprite[i].zvel -= 64;
                sprite[i].z += sprite[i].zvel;
                if (sprite[i].xvel < 256)
                    sprite[i].xvel += 16;
                {
                    int32_t dz = sprite[i].zvel;
                    if (MOVE_ALONG(i, dz, 0))
                        LD_ACTOR_MODIFY(t[0])++;
                }
                if (dist < 768) {
                    j = 1024 - (randomstash & 2047);
                    sprite[i].ang += j;
                    if (ud.debug == 0 && ps[p].shield_amount > 0) {
                        ps[p].shield_amount -= 4;
                        break;
                    }
                    if (ps[p].health > 0)
                        ps[p].health--;
                    else
                        ps[p].health = 0;
                }
                break;
            case 3:
                if (MOVE_ALONG(i, sprite[i].zvel, 0)) {
                    sprite[i].ang += 512;
                    LD_ACTOR_SCALAR(t[0]) = 1;
                }
                break;
            }
        } else
            execute(i, p, dist);
BOLT:
        ;
    }
}

/* Convert the full findplayer result to the signed low word used by Watcom's
   four-byte stack home for this original short local. */
static short projectile_distance_low(int32_t distance)
{
    uint32_t low = (uint32_t)distance & 0xffffUL;
    if (low & 0x8000UL)
        return (short)((int32_t)low - 0x10000L);
    return (short)low;
}

/* Update projectiles (status 4): flight, player hits and impacts, then CON. */
void moveweapons(void)
{
    /* Watcom 9.5 reserved a dword home for its short distance local. Keep the
       full output object-wide here, then use the original signed low word. */
    short p, i, nexti, distance16;
    int32_t distance;
    /* COMPILER_STEERED: keep the call result wide before narrowing the player index. */
    int player;

    for (i = headspritestat[STAT_PROJECTILE]; i >= 0; i = nexti) {
        nexti = nextspritestat[i];
        player = findplayer(i, &distance);
        p = player;
        distance16 = projectile_distance_low(distance);
        if (sprite[i].picnum == BLUESPARK) {
            execute(i, p, distance16);
            continue;
        }
        if (sprite[i].picnum == RADIUSEXPLOSION) {
            if (sprite[i].shade == -15) {
                shoot(i, CLUB, 1);
                if (distance16 < 512 && sprite[i].owner != ps[p].i) {
                    kickview(p, i);
                    HURT(p, sprite[i].extra);
                }
            } else
                sprite[i].shade = -15;
            execute(i, p, distance16);
            continue;
        }
        if (sprite[i].picnum == BOUNCEMINE) {
            execute(i, p, distance);
            continue;
        }
        if (sprite[i].picnum == RPG) {
            if (sprite[i].extra >= 0) {
                if (sprite[i].owner != ps[p].i && distance16 < 768
                    && klabs((ps[p].posz - sprite[i].z) >> 8) <= 48) {
                    spritesound(13, ps[p].i);
                    kickview(p, i);
                    HURT(p, sprite[i].extra);
                    sprite[i].extra = -1;
                }
                if (MOVE_ALONG(i, sprite[i].zvel, 1)) {
                    shoot(i, RPG, 1);
                    sprite[i].extra = -1;
                }
            }
            execute(i, p, distance16);
            continue;
        }
        if (sprite[i].picnum == BULLET) {
            if (sprite[i].extra >= 0) {
                if (distance16 < 768 && sprite[i].owner != ps[p].i
                    && klabs((ps[p].posz - sprite[i].z) >> 8) <= 48) {
                    HURT(p, sprite[i].extra);
                    kickview(p, i);
                    spritesound(13, ps[p].i);
                    sprite[i].extra = -1;
                    continue;
                }
                if (MOVE_ALONG(i, sprite[i].zvel, 1)) {
                    shoot(i, BULLET, 1);
                    sprite[i].extra = -1;
                }
            }
            execute(i, p, distance16);
        }
        if (sprite[i].picnum == SHOTSPARK1) {
            if (distance16 < 512)
                kickview(p, i);
            if (sprite[i].shade == -15)
                shoot(i, 191, 1);
            else
                sprite[i].shade = -15;
            execute(i, p, distance16);
        } else if (sprite[i].picnum == OTHERSHOTSPARK) {
            if (distance16 < 512)
                kickview(p, i);
            if (sprite[i].shade == -15) {
                shoot(i, OTHERSHOTSPARK, 1);
                if (sprite[i].yvel >= 0)
                    spritesound(30, i);
            } else
                sprite[i].shade = -15;
            execute(i, p, distance16);
        }
    }
}

/* Update effect sprites (status 5): debris, gibs, casings and splashes; other effects run CON. */
void moveexplosions(void)
{
    short i, nexti;
    int32_t x;
    short p;
    /* COMPILER_STEERED: keep the arm blood angle in a separate short. */
    short angle;

    for (i = headspritestat[STAT_MISC]; i >= 0; i = nexti) {
        int32_t *t;
        short sect;

        nexti = nextspritestat[i];
        sect = sprite[i].sectnum;
        t = hittype[i];
        p = findplayer(i, &x);
        switch (sprite[i].picnum) {
        case WATERBUBBLE:
            sprite[i].ang = krand() & 2047;
            sprite[i].xvel = (short)(16 - (krand() & 31));
            /* fall through */
        case LASERSITE:
        case BLOOD:
        case 686:
        case 1359:
        case 1360:
        case EXPLOSION:
        case STICKSPARK:
            execute(i, p, x);
            continue;
        }
        if (sprite[i].picnum == SHELL) {
            if (ssp(i, 0)) {
                if (sprite[i].zvel < 512)
                    sprite[i].zvel += 64;
                if (sprite[i].xvel > 0) {
                    sprite[i].xvel -= 4;
                    if (sprite[i].xvel < 0)
                        sprite[i].xvel = 0;
                } else if (sprite[i].xvel < 0) {
                    sprite[i].xvel += 4;
                    if (sprite[i].xvel > 0)
                        sprite[i].xvel = 0;
                }
            } else if (hittype[i][1]) {
                deletesprite(i);
            } else {
                sprite[i].xvel = (short)-sprite[i].xvel;
                sprite[i].zvel = (short)-sprite[i].zvel;
                LD_ACTOR_SCALAR(hittype[i][1]) = 1;
            }
            continue;
        }
        if (sprite[i].picnum == WATERSPLASH) {
            if ((sector[sect].lotag & 0x7FFF) != 1) {
                deletesprite(i);
                continue;
            }
            LD_ACTOR_MODIFY(t[0]) += 128;
            if (t[0] > 2047) {
                deletesprite(i);
                continue;
            }
            sprite[i].cstat ^= 4;
            sprite[i].yrepeat = sprite[i].xrepeat = (unsigned char)((engineGetSineTable()[t[0]] >> 11) + 8);
        }
        if (sprite[i].picnum >= 970 && sprite[i].picnum <= 973) {
            FALL(&sprite[i]);
            ssp(i, 0);
            if (klabs(sprite[i].z - sector[sect].floorz) < 2048) {
                sprite[i].zvel = -1024;
                sprite[i].xrepeat >>= 1;
                sprite[i].yrepeat >>= 1;
                LD_ACTOR_MODIFY(t[0])++;
            }
            if (t[0] > 2) {
                deletesprite(i);
                continue;
            }
        }
        if (sprite[i].picnum >= 1201 && sprite[i].picnum <= 1205) {
            FALL(&sprite[i]);
            if (sprite[i].xvel > 0) {
                if (sprite[i].zvel > 512) {
                    if (sprite[i].picnum == 1204)
                        sprite[i].picnum = 1202;
                    if (sprite[i].picnum == 1205)
                        sprite[i].picnum = 1203;
                }
                if (sprite[i].picnum == 1202 || sprite[i].picnum == 1203)
                    sprite[i].cstat ^= 4;
                sprite[i].xvel -= 6;
                if ((krand() >> 8) >= 191)
                    spawn(i, 686);
            } else {
                sprite[i].xvel = 0;
                if ((krand() >> 8) >= 127)
                    sprite[i].cstat ^= 0x80;
            }
            /* COMPILER_STEERED: calling ssp changes the inlined move layout. */
            if (!ssp(i, 0) && sector[sect].floorz - 1024 < sprite[i].z) {
                sprite[i].zvel = (short)-sprite[i].zvel;
                if (++LD_ACTOR_MODIFY(t[0]) == 3) {
                    sprite[i].z = sector[sect].floorz - 512;
                    changespritestat(i, STAT_DEFAULT);
                    continue;
                }
            }
        }
        if (sprite[i].picnum >= 870 && sprite[i].picnum <= 873) {
            if (t[2]) {
                if (t[4] < 256)
                    LD_ACTOR_MODIFY(t[4])++;
                else if (x > 4096)
                    deletesprite(i);
                continue;
            }
            LD_ACTOR_MODIFY(t[0])++;
            if (t[0] & 1)
                sprite[i].picnum++;
            if (sprite[i].picnum == HEADPIECE)
                sprite[i].picnum = ARMPIECE;
            if (sprite[i].xvel > 0)
                sprite[i].xvel--;
            else
                sprite[i].xvel = 0;
            sprite[i].zvel += 192;
            /* COMPILER_STEERED: expanding the movement here changes the arm-piece register allocation. */
            if (MOVE_ALONG(i, sprite[i].zvel, 0)) {
                LD_ACTOR_MODIFY(t[1])++;
                sprite[i].zvel = (short)-sprite[i].zvel;
            }
            if ((krand() >> 8) >= 239) {
                /* COMPILER_STEERED: Watcom emits SHL by 0x40. The 386 masks the count to zero. */
                angle = (short)t[0];

                spawn_blood(i, i, angle, (short)(krand() & 32));
            }
            if (sprite[i].z + 2048 > sector[sect].floorz && t[1] > 1) {
                sprite[i].picnum = 871;
                sprite[i].z = sector[sect].floorz - 512;
                sprite[i].cstat |= krand() & 4;
                LD_ACTOR_SCALAR(t[2]) = 1;
            }
        }
        if (sprite[i].picnum >= 874 && sprite[i].picnum <= 877) {
            if (t[2]) {
                if (t[4] < 256)
                    LD_ACTOR_MODIFY(t[4])++;
                else if (x > 4096)
                    deletesprite(i);
                continue;
            }
            LD_ACTOR_MODIFY(t[0])++;
            if (t[0] & 1)
                sprite[i].picnum++;
            if (sprite[i].picnum == LEGPIECE)
                sprite[i].picnum = HEADPIECE;
            if (sprite[i].xvel > 0)
                sprite[i].xvel--;
            else
                sprite[i].xvel = 0;
            sprite[i].zvel += 128;
            if (!ssp(i, 0)) {
                LD_ACTOR_MODIFY(t[1])++;
                sprite[i].zvel = (short)-sprite[i].zvel;
            }
            if ((krand() >> 8) >= 239) {
                /* COMPILER_STEERED: reuse the player slot for the blood angle. */
                p = (short)t[0] << 7;
                spawn_blood(i, i, p, (short)(krand() & 32));
            }
            if (sprite[i].z + 2048 > sector[sect].floorz && t[1] > 1) {
                sprite[i].picnum = 875;
                sprite[i].z = sector[sect].floorz - 512;
                LD_ACTOR_SCALAR(t[2]) = 1;
                sprite[i].cstat |= krand() & 4;
            }
        }
        if (sprite[i].picnum >= 878 && sprite[i].picnum <= 881) {
            if (t[2]) {
                if (t[4] < 256)
                    LD_ACTOR_MODIFY(t[4])++;
                else if (x > 4096)
                    deletesprite(i);
                continue;
            }
            LD_ACTOR_MODIFY(t[0])++;
            if (t[0] & 1)
                sprite[i].picnum++;
            if (sprite[i].picnum == 882)
                sprite[i].picnum = LEGPIECE;
            if (sprite[i].xvel > 0)
                sprite[i].xvel--;
            else
                sprite[i].xvel = 0;
            sprite[i].zvel += 192;
            if (!ssp(i, 0)) {
                LD_ACTOR_MODIFY(t[1])++;
                sprite[i].zvel = (short)-sprite[i].zvel;
            }
            if ((krand() >> 8) >= 239) {
                /* COMPILER_STEERED: reuse the player local for the leg-piece angle. */
                p = (short)t[0];
                spawn_blood(i, i, (short)p << 7, (short)(krand() & 32));
            }
            if (sprite[i].z + 4096 > sector[sect].floorz && t[1] > 1) {
                sprite[i].picnum = 879;
                sprite[i].z = sector[sect].floorz - 512;
                LD_ACTOR_SCALAR(t[2]) = 1;
                sprite[i].cstat |= krand() & 4;
            }
        }
        if (sprite[i].picnum == FLAIR) {
            if (t[0] == 0)
                LD_ACTOR_SCALAR(t[1]) = (krand() & 3) + 1;
            LD_ACTOR_MODIFY(t[0])++;
            if (sprite[i].xrepeat == 96)
                sprite[i].xrepeat = 191;
            else
                sprite[i].xrepeat -= 48;
            sprite[i].yrepeat -= 3;
            if (t[0] == t[1])
                /* COMPILER_STEERED: reuse the distance for the loop and the player index for the emission angle. */
                for (x = 0; x < 2048; x += 768) {
                    short emission = randomstash;
                    emission &= 255;
                    p = x + emission;
                    sprite[i].ang = p;
                    spawn(i, EXPLOSION);
                }
            if (t[0] > 3) {
                deletesprite(i);
                continue;
            }
        }
        if (sprite[i].picnum >= 235 && sprite[i].picnum <= 246) {
            sprite[i].picnum++;
            if (sprite[i].picnum == 239)
                sprite[i].picnum = 235;
            else if (sprite[i].picnum == 243)
                sprite[i].picnum = 239;
            else if (sprite[i].picnum == 247)
                sprite[i].picnum = 243;
            if (klabs(sector[sect].ceilingz - sector[sect].floorz) < 7680)
                sprite[i].xvel = 64;
            if (ssp(i, 1) && sprite[i].z < sector[sect].floorz) {
                if ((sprite[i].zvel >> 2) < 1024)
                    sprite[i].zvel += 128;
                sprite[i].z += sprite[i].zvel;
                if (sprite[i].xvel > 16)
                    sprite[i].xvel -= 4;
            } else if (++LD_ACTOR_MODIFY(t[0]) == 2) {
                deletesprite(i);
            } else {
                sprite[i].zvel = (short)-sprite[i].zvel;
            }
        }
    }
}

/* Update player sprites (status 10) and holoduke decoys. */
void moveplayers(void)
{
    short i, nexti;

    for (i = headspritestat[STAT_PLAYER]; i >= 0; i = nexti) {
        nexti = nextspritestat[i];
        if (sprite[i].owner >= 0) {
            if (ps[sprite[i].yvel].newowner >= 0) {
                parallaxtype = 2;
                sprite[i].x = ps[sprite[i].yvel].oposx;
                sprite[i].y = ps[sprite[i].yvel].oposy;
                sprite[i].z = ps[sprite[i].yvel].oposz + (36 << 8);
                sprite[i].ang = ps[sprite[i].yvel].oang;
            } else {
                execute(i, sprite[i].yvel, 0);
                ps[sprite[i].yvel].fire_flag = 0;
                sprite[i].x = ps[sprite[i].yvel].posx;
                sprite[i].y = ps[sprite[i].yvel].posy;
                sprite[i].z = ps[sprite[i].yvel].posz + (36 << 8);
                sprite[i].ang = ps[sprite[i].yvel].ang;
            }
            setsprite(i, sprite[i].x, sprite[i].y, sprite[i].z);
        } else if (ps[sprite[i].yvel].holoduke_on == 0) {
            deletesprite(i);
        } else {
            if (sprite[i].z < sector[sprite[i].sectnum].floorz) {
                if (sprite[i].zvel < 2048)
                    sprite[i].zvel += 256;
                sprite[i].z += sprite[i].zvel;
            } else {
                sprite[i].zvel = 0;
                sprite[i].z = sector[sprite[i].sectnum].floorz;
            }
            if ((krand() >> 8) >= 239) {
                sprite[i].shade = 0;
                sprite[i].cstat |= 2;
            } else {
                sprite[i].shade = 4;
                sprite[i].cstat &= 0xfd;
            }
            if (sprite[i].yvel < 8) {
                sprite[i].xvel = 128;
                sprite[i].ang = ps[sprite[i].yvel].ang;
                sprite[i].yvel++;
                movesprite(i, (sprite[i].xvel * engineGetSineTable()[(sprite[i].ang + 512) & 2047]) >> 14,
                    (engineGetSineTable()[(short)(sprite[i].ang & 2047)] * sprite[i].xvel) >> 14,
                    sprite[i].zvel, 128, 1024, 1024, 0, synctics);
            } else {
                sprite[i].ang = 2047 - ps[sprite[i].yvel].ang;
                setsprite(i, sprite[i].x, sprite[i].y, sprite[i].z);
            }
        }
    }
}

/* Range-triggered sound effects and level/environment music switching (status 11). */
void movefx(void)
{
    short i;
    int32_t dist;
    ld_music_id song;

    for (i = headspritestat[STAT_FX]; i >= 0; i = nextspritestat[i]) {
        if (sprite[i].lotag > 999) {
            dist = (klabs(sprite[ps[screenpeek].i].x - sprite[i].x)
                + klabs(sprite[ps[screenpeek].i].y - sprite[i].y));
            if ((dist >> 3) < sprite[i].hitag) {
                if (hittype[i][0] == 0) {
                    spritesound(sprite[i].lotag - 1000, i);
                    LD_ACTOR_SCALAR(hittype[i][0]) = 1;
                }
            } else if (hittype[i][0] != 0) {
                stopsound(sprite[i].lotag - 1000);
                LD_ACTOR_SCALAR(hittype[i][0]) = 0;
            }
        } else if (hittype[i][1] > 0) {
            LD_ACTOR_MODIFY(hittype[i][1]) -= 12;
            if (hittype[i][1] < 0) {
                if (++LD_ACTOR_MODIFY(hittype[i][0]) > 3)
                    LD_ACTOR_SCALAR(hittype[i][0]) = 0;
                LD_ACTOR_SCALAR(hittype[i][1]) = 0;
            }
            MUSIC_SetVolume(hittype[i][1]);
        } else {
            dist = (klabs(sprite[ps[screenpeek].i].x - sprite[i].x)
                + klabs(sprite[ps[screenpeek].i].y - sprite[i].y));
            switch (hittype[i][0]) {
            case 0: case 2:
                if (hittype[i][0] == 0)
                    song = ld_level_music(ps[screenpeek].volume, ps[screenpeek].level);
                else
                    song = ld_environment_music(sprite[i].lotag);
                LD_ACTOR_MODIFY(hittype[i][0])++;
                if (song != LD_MUSIC_NONE && song != ps[screenpeek].music) {
                    ps[screenpeek].music = song;
                    playmusic(ld_music_name(song));
                    MUSIC_SetVolume(ud.music_volume);
                }
                break;
            case 1:
                if ((dist >> 3) < sprite[i].hitag)
                    LD_ACTOR_SCALAR(hittype[i][1]) = ud.music_volume;
                break;
            case 3:
                if ((dist >> 3) >= sprite[i].hitag)
                    LD_ACTOR_SCALAR(hittype[i][1]) = ud.music_volume;
                break;
            }
        }
    }
}

/* Update standables (status 6): force posts, cranes, cans; script standables run CON. */
void movestandables(void)
{
    short nexti;
    short i, p;
    short j;
    short sect;
    short craneplayer;
    int32_t d;

    for (i = headspritestat[STAT_STANDABLE]; i >= 0; i = nexti) {
        int32_t *t;

        nexti = nextspritestat[i];
        sect = sprite[i].sectnum;
        t = hittype[i];
        if (sprite[i].picnum == SEENINE) {
            /* A force field post; one that dies sets every post of its hitag to
               -32, and each of those then bursts. */
            if (sprite[i].shade == -32)
                goto burst;
            j = ifhitbyweapon(i);
            if ((j >= 0 && sprite[i].extra < 0) || sprite[i].shade == -31) {
                for (j = headspritestat[STAT_STANDABLE]; j >= 0; j = nextspritestat[j])
                    if (sprite[i].hitag == sprite[j].hitag && sprite[j].picnum == SEENINE)
                        sprite[j].shade = -32;
            }
            goto nextstandable;
burst:
            spawn(i, EXPLOSION);
            {
                int32_t z = sprite[i].z;
                sprite[i].z = z - 0x2000;
            }
            shoot(i, OTHERSHOTSPARK, 1);
            sprite[i].z = sprite[i].z + 0x2000;
            spawn(i, EXPLOSION);
            spawn(i, EXPLOSION);
            deletesprite(i);
        } else if (sprite[i].picnum >= CRANE && sprite[i].picnum <= CRANE + 3) {
            sprite[i].xrepeat = sprite[i].yrepeat = 64;
            if (t[0] == 0) {
                if (checkcursectnums(t[1]) >= 0) {
                    sprite[i].ang = (short)getangle(msx[t[4] + 1] - sprite[i].x, msy[t[4] + 1] - sprite[i].y);
                    LD_ACTOR_MODIFY(t[0])++;
                } else {
                    for (j = headspritesect[t[1]]; j >= 0; j = nextspritesect[j]) {
                        if (sprite[j].picnum != 627)
                            continue;
                        sprite[i].ang = (short)getangle(msx[t[4] + 1] - sprite[i].x, msy[t[4] + 1] - sprite[i].y);
                        setsprite(j, msx[t[4] + 1], msy[t[4] + 1], sprite[j].z);
                        LD_ACTOR_MODIFY(t[0])++;
                        goto nextstandable;
                    }
                }
            } else if (t[0] == 1) {
                if (sprite[i].xvel < 184) {
                    sprite[i].picnum = 1176;
                    sprite[i].xvel += 8;
                }
                ssp(i, 0);
                if (sect == t[1])
                    LD_ACTOR_MODIFY(t[0])++;
            } else if (t[0] == 2 || t[0] == 7) {
                sprite[i].z += 1536;
                if (t[0] == 2) {
                    if (sector[sect].floorz - sprite[i].z < 12288 && sprite[i].picnum > CRANE)
                        sprite[i].picnum--;
                    if (sector[sect].floorz - sprite[i].z < 5120)
                        LD_ACTOR_MODIFY(t[0])++;
                }
                if (t[0] == 7) {
                    if (sector[sect].floorz - sprite[i].z >= 5120)
                        goto crane_hook;
                    if (sprite[i].picnum > CRANE)
                        sprite[i].picnum--;
                    else {
                        if (sprite[i].owner == -2) {
                            p = findplayer(i, &d);
                            if (ps[p].on_crane == i)
                                ps[p].on_crane = -1;
                        }
                        LD_ACTOR_MODIFY(t[0])++;
                        sprite[i].owner = -1;
                    }
                }
            } else if (t[0] == 3) {
                if (++sprite[i].picnum == 1177) {
                    p = checkcursectnums(t[1]);
                    if (p >= 0 && ps[p].on_ground) {
                        sprite[i].owner = -2;
                        ps[p].ang = (short)getangle(sprite[i].x - ps[p].posx, sprite[i].y - ps[p].posy);
                        ps[p].on_crane = i;
                    } else {
                        for (j = headspritesect[t[1]]; j >= 0; j = nextspritesect[j])
                            if (sprite[j].picnum == 627) {
                                sprite[i].owner = j;
                                break;
                            }
                    }
                    LD_ACTOR_SCALAR(t[2]) = 0;
                    LD_ACTOR_MODIFY(t[0])++;
                    continue;
                }
            } else if (t[0] == 4) {
                if (++LD_ACTOR_MODIFY(t[2]) > 10)
                    LD_ACTOR_MODIFY(t[0])++;
            } else if (t[0] == 5 || t[0] == 8) {
                if (t[0] == 8 && sprite[i].picnum < 1177) {
                    int32_t z = sprite[i].z;
                    if (sector[sect].floorz - z > 0x2000)
                        sprite[i].picnum++;
                }
                {
                    spritetype *s = &sprite[i];
                    int32_t goal = msx[t[4] + 2];
                    if (s->z < goal) {
                        LD_ACTOR_MODIFY(t[0])++;
                        sprite[i].xvel = 0;
                    } else {
                        sprite[i].z -= 1536;
                    }
                }
            } else if (t[0] == 6) {
                if (sprite[i].xvel < 192)
                    sprite[i].xvel += 8;
                {
                    int32_t y = msy[t[4]];
                    sprite[i].ang = (short)getangle(msx[t[4]] - sprite[i].x, y - sprite[i].y);
                }
                ssp(i, 0);
                {
                    int32_t y = msy[t[4]];
                    int32_t dy = sprite[i].y - y;
                    int32_t dx = sprite[i].x - msx[t[4]];
                    if (dx * dx + dy * dy < 0x4000)
                        LD_ACTOR_MODIFY(t[0])++;
                }
            } else if (t[0] == 9) {
                LD_ACTOR_SCALAR(t[0]) = 0;
            }
crane_hook:
            setsprite(msy[t[4] + 2], sprite[i].x, sprite[i].y, sprite[i].z - 8704);
            if (sprite[i].owner == -1)
                continue;
            craneplayer = findplayer(i, &d);
            j = ifhitbyweapon(i);
            if (j >= 0) {
                if (sprite[i].owner == -2 && ps[craneplayer].on_crane == i)
                    ps[craneplayer].on_crane = -1;
                sprite[i].owner = -1;
                sprite[i].picnum = CRANE;
            }
            if (sprite[i].owner >= 0)
                setsprite(sprite[i].owner, sprite[i].x, sprite[i].y, sprite[i].z);
            else if (sprite[i].owner == -2) {
                if (ps[craneplayer].on_crane == i && craneplayer == screenpeek)
                    sprite[i].xrepeat = sprite[i].yrepeat = 0;
                ps[craneplayer].posx = sprite[i].x - (engineGetSineTable()[(ps[craneplayer].ang + 512) & 2047] >> 6);
                ps[craneplayer].posy = sprite[i].y - (engineGetSineTable()[ps[craneplayer].ang & 2047] >> 6);
                ps[craneplayer].posz = sprite[i].z - 7168;
                clipmove(&ps[craneplayer].posx, &ps[craneplayer].posy, &ps[craneplayer].posz, &ps[craneplayer].cursectnum, 0, 0, 192, 1024, 1024, 0);
                setsprite(ps[craneplayer].i, ps[craneplayer].posx, ps[craneplayer].posy, ps[craneplayer].posz);
            }
        } else if (sprite[i].picnum == CANWITHSOMETHING) {
            FALL(&sprite[i]);
            j = ifhitbyweapon(i);
            if (j >= 0) {
                d = sprite[i].lotag;
                if (d)
                    EGS(sect, sprite[i].x, sprite[i].y, sprite[i].z - 4096, 1, d, -16, 32, 32, 0, 0, -1536, sprite[j].owner, 1);
                EGS(sect, sprite[i].x, sprite[i].y, sprite[i].z - 4096, 1, 1201, sprite[i].shade, 32, 32, sprite[j].ang, 128, -1024,
                    sprite[j].owner, 5);
                EGS(sect, sprite[i].x, sprite[i].y, sprite[i].z, 1, 1204, sprite[i].shade, 28, 32, sprite[j].ang - 512, 128, -1024,
                    sprite[j].owner, 5);
                EGS(sect, sprite[i].x, sprite[i].y, sprite[i].z, 1, 1205, sprite[i].shade, 28, 32, sprite[j].ang + 512, 128, -1024,
                    sprite[j].owner, 5);
                deletesprite(i);
            }
        } else {
            p = findplayer(i, &d);
            switch (sprite[i].picnum) {
            case 627:
            case 905:
            case 974:
                execute(i, p, d);
                break;
            }
        }
nextstandable:
        ;
    }
}

} // namespace lameduke
