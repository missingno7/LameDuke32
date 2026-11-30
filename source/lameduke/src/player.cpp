#include "game_engine.h"
#include "input.h"

namespace lameduke
{
/* PLAYER: per-tick input sampling (getinput), player physics and weapon state machine (processinput), first-person weapon drawing (displayweapon, animateknuckles) and weapon firing (shoot).
   Descends from Ken Silverman's Sep-94 Build demo GAME.C getinput/processinput (sync arrays; NOTE our svel/vel names are swapped vs Ken's vel/svel) and is the direct ancestor of Duke Nukem 3D 1.5 PLAYER.C (1996):
   same sync-bit layout (jump 0, crouch 1, fire 2, run 5, look 6/7, weapons 8+, look up/down 13/14, center 18, pause 21, Esc 31) and same player_struct field order (fta/ftq ... somethingonplayer, on_crane, one_parallax_sectnum; toggle_key_flag, knuckle_incs ... hard_landing, max_secret_rooms).
   BINARY_DERIVED; semantics from DEFS.CON/GAME.CON, raynorpat rebuild, Ken K94s GAME.C and Duke 1.5 PLAYER.C. */

#include "player.h"
#include "ld_render_effects.h"
#include "ld_con_ref.h"
#include "ld_compat.h"

/* The tile IDs used by the prototype and its DEFS.CON. */
#define SHOTSPARK1 191
#define LASERSITE 214
#define APLAYER 283
#define BULLET 389
#define RPG 563
#define HEAVYHBOMB 721
#define HANDREMOTE 1140
#define OTHERSHOTSPARK 1210
#define CLUB 1230
extern struct user_defs ud;         /* the 21-byte USERDEFS.TMP block defined by GLOBAL */

namespace
{
// DOS player state stores whole Build angles and horizons. Carry the fractions
// between live commands so repeated small mouse movements still move the view.
MouseViewInput mouseViewRemainder[LD_MAXPLAYERS];
uint8_t mouseReturnToCenter[LD_MAXPLAYERS];
bool mousePitchActive[LD_MAXPLAYERS];
}

void ld_reset_mouse_view()
{
    memset(mouseViewRemainder, 0, sizeof(mouseViewRemainder));
    memset(mouseReturnToCenter, 0, sizeof(mouseReturnToCenter));
}

fix16_t ld_player_mouse_yaw_remainder(short player)
{
    return mouseViewRemainder[player].q16avel;
}

fix16_t ld_player_preview_pitch(short player, fix16_t pitchDelta)
{
    float const horiz = ps[player].horiz + fix16_to_float(mouseViewRemainder[player].q16horz);
    float const pitch = atan2f(horiz - 100.f, 128.f) + fix16_to_float(pitchDelta) * (fPI / 512.f);
    float const boundedPitch = clamp(pitch, atan2f(-100.f, 128.f), atan2f(99.f, 128.f));
    return fix16_clamp(fix16_from_float(100.f + 128.f * tanf(boundedPitch)), 0, F16(199));
}

/* dataown: one object, one name. Code uses the fields of GLOBAL's settings block ud directly; the unused
   externs user_visibility, mouse_sensitivity, sound_volume and disable_armor in player.h only keep this
   unit's symbol slots (docs/BSS_LAYOUT.md). */

/* Kick player snum's view (horiz +-4, look_ang = +-2*damage) away from the side sprite i hit from. */
void kickview(short snum, short i)
{
    short angle;

    if (sprite[ps[snum].i].extra / 20 >= ps[snum].health) {
        angle = getincangle(sprite[i].ang,
            getangle(sprite[i].x - ps[snum].posx, sprite[i].y - ps[snum].posy), 0);
        if (angle < -512 || angle >= 512)
            ps[snum].horiz -= 4;
        else
            ps[snum].horiz += 4;
        if (angle < 0)
            ps[snum].look_ang = -(sprite[i].extra << 1);
        else if (angle >= 0)
            ps[snum].look_ang = sprite[i].extra << 1;
    }
}

/* COMPILER_STEERED: expand the gun's angle adjustment at each use. */
#define TRACER_AIM_ANGLE(base, pos) ((base) + ((6 - (pos)) << 4))

/* Pistol laser sight: hitscan along the gun's aim and place a one-frame LASERSITE dot at the hit point. */
void spawn_pistol_tracer(short snum)
{
    /* COMPILER_STEERED: local order for the hitscan argument homes. */
    unsigned char weapon_pos;
    int32_t sx;
    short hitspr;
    short hitwall;
    int32_t sy;
    short i;
    int32_t hitx;
    short hitsect;
    int32_t sz;
    int32_t sa;
    int32_t hity;
    int32_t hitz;
    short ray_sect;
    short ordinary_miss;

    weapon_pos = ps[snum].weapon_pos & 127;
    sa = ps[snum].ang - 16;
    sx = ps[snum].posx;
    sy = ps[snum].posy;
    sz = (ps[snum].posz + 5376) - (weapon_pos << 10);
    ray_sect = ps[snum].cursectnum;
    /* hitscan leaves all outputs undefined for an invalid start sector. The
       old tracer then used stack residue as its LASERSITE sector/position,
       corrupting sprite lists; omit this cosmetic marker deterministically. */
    if (ray_sect < 0 || ray_sect >= numsectors)
        return;
    hitscan(sx + (engineGetSineTable()[(TRACER_AIM_ANGLE(sa, weapon_pos) + 512) & 2047] >> 8),
        sy + (engineGetSineTable()[TRACER_AIM_ANGLE(sa, weapon_pos) & 2047] >> 8),
        sz, ray_sect,
        engineGetSineTable()[(TRACER_AIM_ANGLE(sa, weapon_pos) + (syncangvel[snum] >> 3) + 512) & 2047],
        engineGetSineTable()[(TRACER_AIM_ANGLE(sa, weapon_pos) + (syncangvel[snum] >> 3)) & 2047],
        (100 - ps[snum].horiz) << 11, &hitsect, &hitwall, &hitspr,
        &hitx, &hity, &hitz);

    /* A valid-sector miss has a defined -1 hitsect but unwritten hit XYZ.
       Keep the normal hidden LASERSITE allocation while making only those
       cosmetic coordinates deterministic. */
    ordinary_miss = (ray_sect >= 0 && ray_sect < numsectors && hitsect == -1);
    if (ordinary_miss) {
        hitx = sx;
        hity = sy;
        hitz = sz;
    }

    sa = TRACER_AIM_ANGLE(sa, weapon_pos) + 1024;
    i = EGS(hitsect, hitx + (engineGetSineTable()[(sa + 512) & 2047] >> 8),
        hity + (engineGetSineTable()[sa & 2047] >> 8),
        hitz + 1024 + (engineGetSineTable()[ps[snum].bobcounter & 2047] >> 8),
        0, LASERSITE, -16, 12, 12, sa, 0, 0, ps[snum].i, 5);
    /* COMPILER_STEERED: reuse the finished aim local for the sprite size. */
    sa = (ksqrt((ps[screenpeek].posx - sprite[i].x) * (ps[screenpeek].posx - sprite[i].x)
        + (ps[screenpeek].posy - sprite[i].y) * (ps[screenpeek].posy - sprite[i].y)) >> 8) + 1;
    if (sa > 32)
        sa = 32;
    sprite[i].xrepeat = sprite[i].yrepeat = sa;
    /* The miss's -1 sector is a hidden pseudo-sector; do not read
       sector[-1].floorz (an out-of-bounds old-machine adjacency). */
    if (!ordinary_miss && sector[sprite[i].sectnum].floorz - 768 < sprite[i].z)
        sprite[i].z -= 768;
}

#undef TRACER_AIM_ANGLE

/* Fire weapon tile atwith from sprite i (player or actor); with impact != 0, move projectile i onto what it hits. */
void shoot(short i, short atwith, unsigned char impact)
{
    /* COMPILER_STEERED: declaring p here gives the two inlined
       findplayer results separate stack homes in processinput. */
    short hitspr;
    short p;
    short hitwall;
    int32_t sx;
    int32_t sy;
    int32_t sz;
    int32_t distance;
    short sect;
    if (impact) {
        short startsect = sprite[i].sectnum;

        if (startsect < 0 || startsect >= numsectors)
            return;
        sect = -1;
        hitwall = -1;
        hitscan(sprite[i].x, sprite[i].y, sprite[i].z, sprite[i].sectnum,
            engineGetSineTable()[(sprite[i].ang + 512) & 2047], engineGetSineTable()[sprite[i].ang & 2047], 0,
            &sect, &hitwall, &hitspr, &sx, &sy, &sz);
        if (sect < 0)
            return;
        if (ksqrt((sprite[i].x - sx) * (sprite[i].x - sx)
            + (sprite[i].y - sy) * (sprite[i].y - sy)) > 512)
            return;
        if (sector[sprite[i].sectnum].ceilingz + 2560 <= sprite[i].z
            || ld_legacy_checkhitceiling(sprite[i].sectnum) == 0) {
            setsprite(i, sx, sy, sz);
            if (hitwall >= 0) {
                checkhitswitch(hitwall);
                checkhitwall(hitwall, sx, sy, sz, atwith);
            }
        }
        return;
    }

    /* COMPILER_STEERED: scope and order for the firing locals. */
    {
        int32_t zvel;
        short sa;

        if (sprite[i].picnum == APLAYER) {
            sx = ps[sprite[i].yvel].posx + (syncangvel[sprite[i].yvel] >> 4);
            sy = ps[sprite[i].yvel].posy + (syncangvel[sprite[i].yvel] >> 4);
            sz = ps[sprite[i].yvel].posz + 3584;
            sa = ps[sprite[i].yvel].ang - 8;
            if (atwith == RPG)
                sa += ps[sprite[i].yvel].look_ang;
            sect = ps[sprite[i].yvel].cursectnum;
            ps[sprite[i].yvel].fire_flag = 1;
            switch (atwith) {
            case SHOTSPARK1:
                zvel = (100 - ps[sprite[i].yvel].horiz) * 31;
                break;
            case RPG:
                zvel = (100 - ps[sprite[i].yvel].horiz) * 15;
                sz -= 1536;
                break;
            default:
                zvel = (100 - ps[sprite[i].yvel].horiz) * 22;
                break;
            }
            {
                /* COMPILER_STEERED: cache the owner for the condition. */
                int32_t owner = sprite[i].yvel;
                int16_t const decoy = ps[owner].holoduke_on;
                // The negative disabled sentinel is outside the shared world.
                if (decoy > 0 && decoy < LD_MAXSPRITES)
                    sprite[decoy].shade = 0;
            }
        } else {
            sx = sprite[i].x;
            sy = sprite[i].y;
            sz = sprite[i].z - 8192;
            sa = sprite[i].ang;
            p = findplayer(i, &distance);
            zvel = ((ps[p].posz - sprite[i].z) << 7)
                / (klabs(sprite[ps[p].i].x - sprite[i].x) + klabs(sprite[ps[p].i].y - sprite[i].y));
            sect = sprite[i].sectnum;
        }

        switch (atwith & 0xffff) {
        case CLUB: {
            int32_t old_sz;

            sx += engineGetSineTable()[(sa + 544) & 2047] >> 7;
            sy += engineGetSineTable()[(sa + 32) & 2047] >> 7;
            /* EGS receives the height before this decrement. */
            old_sz = sz;
            sz -= 2048;
            EGS(sect, sx, sy, old_sz, 0, 46, -16, 0, 0, sa, 32, 0, i, 4);
            const int32_t *actor_header = ld_con_actor_header(CLUB);
            if (actor_header)
                sprite[i].extra = actor_header[0];
            break;
        }
        case SHOTSPARK1: {
            short startsect;

            sa -= 8;
            startsect = sect;
            if (startsect < 0 || startsect >= numsectors) {
                spritesound(31, i);
                break;
            }
            /* Seed deterministic no-result outputs because the DOS
               prototype left these locals as stack residue on a miss. */
            sect = -1;
            /* No wall is the deterministic sentinel; a wall hit overwrites it. */
            hitwall = -1;
            hitscan(sx, sy, sz, startsect, engineGetSineTable()[(sa + 512) & 2047],
                engineGetSineTable()[sa & 2047], zvel << 6, &sect, &hitwall, &hitspr, &sx, &sy, &sz);
            spritesound(31, i);
            /* A valid-start miss keeps the initialized muzzle coordinates and
               the prototype's sect=-1 pseudo-sprite/CON behavior. Avoid the
               invalid sector[-1] data-array adjacency lookup. */
            if (sect >= 0 && sector[sect].ceilingz + 1024 > sz)
                sz = sector[sect].ceilingz + 2048;
            if (sprite[i].picnum == APLAYER) {
                sprite[(short)EGS(sect, sx, sy, sz - 2816, 0, OTHERSHOTSPARK, -16, 10, 10, sa, 64, zvel, i, 4)].yvel = hitwall;
            } else
                EGS(sect, sx, sy, sz - 2304, 0, SHOTSPARK1, -16, 16, 16, sa, 64, zvel, i, 4);
            break;
        }
        case BULLET:
            spritesound(1, i);
            spritesound(24, i);
            EGS(sect, sx + (engineGetSineTable()[(sa + 512) & 2047] >> 6),
                sy + (engineGetSineTable()[sa & 2047] >> 6), sz - 2048,
                1, BULLET, -127, 12, 12, sa, 0, zvel, i, 4);
            break;
        case RPG:
            spritesound(38, i);
            EGS(sect, sx + (engineGetSineTable()[(sa + 640) & 2047] >> 5),
                sy + (engineGetSineTable()[(sa + 128) & 2047] >> 5), sz - 2304,
                65, RPG, -16, 16, 16, sa, 0, zvel, i, 4);
            break;
        }
    }
}

/* Draw the knuckle-crack animation (CRACKKNUCKLES) for player snum; return 1 if it was drawn. */
unsigned char animateknuckles(short gs, short snum)
{
    short knuckle_frames[11] = { 0, 1, 2, 2, 3, 3, 3, 2, 2, 1, 0 };
    short looking_arc;

    if (!ps[snum].knuckle_incs || ps[snum].health <= 0)
        return 0;

    looking_arc = klabs(ps[snum].look_ang) / 9;
    myos((syncangvel[snum] >> 4) + 160 - (ps[snum].look_ang >> 1),
        looking_arc + 180 - (ps[snum].horiz >> 4), knuckle_frames[ps[snum].knuckle_incs - 1] + 681, gs, 3);
    if (ps[snum].knuckle_incs == 5)
        ld_render_effect_sound_request(7, ps[snum].i);
    return 1;
}
signed char clubframes[6][20] = {
    { 0, 0, 1, 2, 3, 4, 4, 3, 2, -1 },
    { 0, 0, 1, 2, 3, 4, 4, 5, 6, 7, 8, 7, 6, 5, 4, 3, 2, 1, 0, -1 },
    { 0, 0, 1, 2, 3, 4, 3, 2, -1 },
    { 0, 0, 2, 3, 4, 4, 5, 6, 7, 8, 7, 6, 5, 4, 3, 2, -1 },
    { 0, 0, 2, 4, 6, 8, 7, 5, 4, 3, 1, -1 },
    { 0, 0, 1, 2, 3, 4, 3, 1, 0, -1 }
};

/* Draw player snum's first-person weapon (after the knuckle-crack animation). */
void displayweapon(short snum)
{
    /* COMPILER_STEERED: local order for the knee table and draw argument allocation. */
    short pistol_x;
    short look;
    int32_t draw_x;
    int32_t xvel;
    unsigned short cw;
    int32_t gs;
    unsigned char weapon_pos;
    int32_t tile;
    int32_t weapon_xoffset;
    short looking_arc;
    int32_t draw_y;
    unsigned char gun_pos;

    if (ps[snum].health <= 0)
        return;
    look = ps[snum].look_ang;
    ld_render_effect_weapon_visibility(0);
    looking_arc = klabs(look) / 9;
    xvel = 0;
    if (syncbits[snum] & SB_RUN)
        xvel = syncangvel[snum] >> 3;
    gs = sector[ps[snum].cursectnum].floorshade;
    if (gs < 0)
        gs = 0;
    else if (gs > 24)
        gs = 24;
    if (animateknuckles(gs, snum))
        return;
    weapon_pos = ps[snum].weapon_pos & 127;
    if (weapon_pos < 2)
        return;
    gun_pos = (weapon_pos << 4) - 32;
    gun_pos -= engineGetSineTable()[ps[snum].bobcounter & 2047] >> 12;
    weapon_xoffset = (xvel + 12) + ((6 - weapon_pos) << 4);
    cw = ps[snum].last_weapon >= 0 ? ps[snum].last_weapon : ps[snum].current_weapon;

    switch (cw) {
    case CLUB: {
        switch ((unsigned char)clubframes[ps[snum].knee_sequence][ps[snum].kickback_pic]) {
        case 0:
        case 1: break;
        case 2: weapon_xoffset -= 10; break;
        case 3: weapon_xoffset -= 20; break;
        case 4: weapon_xoffset -= 30; break;
        case 5: weapon_xoffset -= 40; break;
        case 6: weapon_xoffset -= 40; break;
        case 7: weapon_xoffset -= 60; break;
        case 8: weapon_xoffset -= 80; break;
        case 9: weapon_xoffset -= 100; break;
        case 10: weapon_xoffset -= 130; break;
        }

        if (ps[snum].kickback_pic) {
            myos((weapon_xoffset + 180) + (syncangvel[snum] >> 4) - (ps[snum].look_ang >> 1),
                looking_arc + 280 - gun_pos - (ps[snum].horiz >> 4),
                CLUB + clubframes[ps[snum].knee_sequence][ps[snum].kickback_pic], gs, 3);
            if (clubframes[ps[snum].knee_sequence][ps[snum].kickback_pic] == 2) {
                if (ps[snum].ammo_bat_amount && (sector[ps[snum].cursectnum].lotag & 32767) != 2) {
                    draw_x = (weapon_xoffset + 229) + (syncangvel[snum] >> 4) - (ps[snum].look_ang >> 1);
                    draw_y = looking_arc + 207 - gun_pos - (ps[snum].horiz >> 4);
                    tile = 1240 + ps[snum].knee_flash % 3;
                    goto draw_overlay;
                }
                else
                    myos((weapon_xoffset + 229) + (syncangvel[snum] >> 4) - (ps[snum].look_ang >> 1),
                        looking_arc + 207 - gun_pos - (ps[snum].horiz >> 4), 1239, gs, 3);
            }
        } else
            myos((weapon_xoffset + 180) + (syncangvel[snum] >> 4) - (ps[snum].look_ang >> 1),
                looking_arc + 280 - gun_pos - (ps[snum].horiz >> 4), 1231, gs, 3);
        break;
    }
    case RPG: {
        short kick = ps[snum].kickback_pic;
        if (kick > 11) {
            unsigned char recoil[9] = { 40, 30, 22, 16, 12, 16, 22, 30, 30 };

            if (ps[snum].kickback_pic <= 13)
                gs = ps[snum].kickback_pic - 12;
            myos(weapon_xoffset + ((syncangvel[snum] >> 5) + 270) - recoil[kick - 11],
                (looking_arc << 1) + 186 - gun_pos - (ps[snum].horiz >> 4), 1252, gs, 3);
        } else {
            weapon_xoffset += engineGetSineTable()[(1024 - (kick << 7)) & 2047] >> 9;
            gun_pos += engineGetSineTable()[(1536 - (kick << 7)) & 2047] >> 10;
            if (kick < 4)
                myos((weapon_xoffset + 150) + (syncangvel[snum] >> 5),
                    (looking_arc << 1) + 224 - gun_pos - (ps[snum].horiz >> 4), 1250, gs, 3);
            else if (kick < 7)
                myos((weapon_xoffset + 184) + (syncangvel[snum] >> 5),
                    (looking_arc << 1) + 180 - gun_pos - (ps[snum].horiz >> 4), 1251, gs, 3);
            else if (kick < 12)
                myos((weapon_xoffset + 260) + (syncangvel[snum] >> 5),
                    ((looking_arc << 1) - gun_pos) + 196 - (ps[snum].horiz >> 4), 1252, gs, 3);
        }
        break;
    }
    case BULLET: {
        /* Watcom emits this initializer in the code prefix even when the
           body selects the same tiles directly. */
        short frames[5] = { 882, 883, 884, 885, 886 };

        switch (ps[snum].kickback_pic) {
        case 0:
            myos((weapon_xoffset + 160 - (ps[snum].look_ang >> 1)) + (syncangvel[snum] >> 4),
                looking_arc + 240 - gun_pos - (ps[snum].horiz >> 4), 882, gs, 3);
            break;
        case 4:
            gs = 0;
            break;
        case 5:
            ld_render_effect_weapon_visibility(1);
            break;
        }
        if (ps[snum].kickback_pic != 6 && ps[snum].kickback_pic != 0)
            myos(weapon_xoffset + 160 + (syncangvel[snum] >> 4) - (ps[snum].look_ang >> 1),
                looking_arc + 240 - gun_pos - (ps[snum].horiz >> 4), 881 + ps[snum].kickback_pic, gs, 3);
        break;
    }
    case SHOTSPARK1: {
        /* Frames 27 and above retry this test in D3D.EXE. */
pistol_frame:
        if (ps[snum].kickback_pic < 5) {
            short pistol_frames[5] = { 0, 1, 2, 0, 0 };

            pistol_x = 183 + weapon_xoffset - xvel;
            if (ps[snum].kickback_pic == 1)
                gs = 0;
            if (ps[snum].kickback_pic == 2) {
                gs = 4;
                pistol_x -= 3;
            }
            myos((syncangvel[snum] >> 3) + (short)pistol_x - (ps[snum].look_ang >> 1),
                looking_arc + 240 - gun_pos - (ps[snum].horiz >> 4), 1150 + pistol_frames[ps[snum].kickback_pic], gs, 3);
        } else if (ps[snum].kickback_pic < 10)
            myos((syncangvel[snum] >> 3) + 190 - (ps[snum].look_ang >> 1),
                looking_arc + 230 - gun_pos - (ps[snum].horiz >> 4), 1160, gs, 3);
        else if (ps[snum].kickback_pic < 15) {
            if (ps[snum].kickback_pic == 10)
                ld_render_effect_sound_request(34, ps[snum].i);
            if (ps[snum].kickback_pic == 13)
                ld_render_effect_sound_request(33, ps[snum].i);
            myos((syncangvel[snum] >> 3) + 240 - 8 * ps[snum].kickback_pic - (ps[snum].look_ang >> 1),
                looking_arc + 130 - gun_pos - (ps[snum].horiz >> 4) + 16 * ps[snum].kickback_pic, 1162, gs, 3);
            myos((syncangvel[snum] >> 3) + 220 - (ps[snum].look_ang >> 1),
                looking_arc + 220 - gun_pos - (ps[snum].horiz >> 4), 1161, gs, 3);
        } else if (ps[snum].kickback_pic < 20) {
            myos((syncangvel[snum] >> 3) + 120 + 2 * ps[snum].kickback_pic - (ps[snum].look_ang >> 1),
                looking_arc + 430 - gun_pos - (ps[snum].horiz >> 4) - 8 * ps[snum].kickback_pic, 1163, gs, 3);
            myos((syncangvel[snum] >> 3) + 220 - (ps[snum].look_ang >> 1),
                looking_arc + 220 - gun_pos - (ps[snum].horiz >> 4), 1161, gs, 3);
        } else if (ps[snum].kickback_pic < 23) {
            myos((syncangvel[snum] >> 3) + 180 - (ps[snum].look_ang >> 1),
                looking_arc + 235 - gun_pos - (ps[snum].horiz >> 4), 1164, gs, 3);
            myos((syncangvel[snum] >> 3) + 220 - (ps[snum].look_ang >> 1),
                looking_arc + 210 - gun_pos - (ps[snum].horiz >> 4), 1161, gs, 3);
        } else if (ps[snum].kickback_pic < 25) {
            draw_y = looking_arc + 245 - gun_pos - (ps[snum].horiz >> 4);
            myos((syncangvel[snum] >> 3) + 160 - (ps[snum].look_ang >> 1),
                draw_y, 1164, gs, 3);
            myos((syncangvel[snum] >> 3) + 220 - (ps[snum].look_ang >> 1),
                looking_arc + 220 - gun_pos - (ps[snum].horiz >> 4), 1161, gs, 3);
        } else if (ps[snum].kickback_pic < 27)
            myos((syncangvel[snum] >> 3) + 190 - (ps[snum].look_ang >> 1),
                looking_arc + 235 - gun_pos - (ps[snum].horiz >> 4), 1160, gs, 3);
        else
            goto pistol_frame;
        break;
    }
    case HEAVYHBOMB: {
        if (ps[snum].kickback_pic) {
            unsigned char frames[21] = {
                0, 0, 0, 0, 0, 1, 1, 1, 2, 2, 2, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3
            };

            if (ps[snum].kickback_pic < 7)
                gun_pos -= 10 * ps[snum].kickback_pic;
            else if (ps[snum].kickback_pic < 12)
                gun_pos += 20 * (ps[snum].kickback_pic - 10);
            else if (ps[snum].kickback_pic < 20)
                gun_pos -= 9 * (ps[snum].kickback_pic - 14);
            myos(weapon_xoffset + 190 + (syncangvel[snum] >> 4) - (ps[snum].look_ang >> 1),
                looking_arc + 250 - gun_pos - (ps[snum].horiz >> 4), 1143 + frames[ps[snum].kickback_pic], gs, 3);
        } else
            myos(weapon_xoffset + 190 + (syncangvel[snum] >> 4) - (ps[snum].look_ang >> 1),
                looking_arc + 260 - gun_pos - (ps[snum].horiz >> 4), 1143, gs, 3);
        break;
    }
    case HANDREMOTE: {
        signed char frames[11] = { 0, 1, 1, 2, 1, 1, 0, 0, 0, 0, 0 };

        weapon_xoffset = -32;
        if (ps[snum].kickback_pic > 4)
            gun_pos -= 12 * (ps[snum].kickback_pic - 4);
        if (ps[snum].kickback_pic != 0) {
            short kick = ps[snum].kickback_pic;

            tile = HANDREMOTE + frames[kick];
            draw_x = (weapon_xoffset + 150) + (syncangvel[snum] >> 4) - (ps[snum].look_ang >> 1);
            draw_y = (258 - gun_pos) + looking_arc - (ps[snum].horiz >> 4);
            goto draw_overlay;
        } else {
            draw_x = (weapon_xoffset + 150) + (syncangvel[snum] >> 4) - (ps[snum].look_ang >> 1);
            draw_y = (258 - gun_pos) + looking_arc - (ps[snum].horiz >> 4);
            tile = HANDREMOTE;
            goto draw_overlay;
        }
    }
    }
    return;

draw_overlay:
    myos(draw_x, draw_y, tile, gs, 3);
}

/* Sample the MACT controls at the live simulation boundary. */
void getinput(short snum)
{
    ld_input_sample(snum);
}

/* Air and scuba handling for player snum in underwater (lotag 2) sectors. */
void update_air(short snum)
{
    if ((sector[ps[snum].cursectnum].lotag & 32767) == 2) {
        if ((krand() >> 8) >= 239)
            spritesound(10, ps[snum].i);
        if (ps[snum].scuba_on == 0) {
            if (ps[snum].airleft > 0)
                ps[snum].airleft -= 32;
            else if (ud.debug == 0 && ps[snum].shield_amount > 0)
                ps[snum].shield_amount -= 4;
            else if (ps[snum].health > 0)
                ps[snum].health--;
            else
                ps[snum].health = 0;
            FX_SetVolume(ud.sound_volume);
        } else {
            FX_SetVolume(ud.sound_volume - 32);
            if (--ps[snum].airleft < 1) {
                ps[snum].scuba_on = 0;
                ps[snum].airleft = 1728;
            }
        }
    } else {
        FX_SetVolume(ud.sound_volume);
        if (ps[snum].scuba_on == 0)
            ps[snum].airleft = 1728;
    }
}

/* Run one tick of player snum from syncvel/syncsvel/syncangvel/syncbits: movement, physics, view and weapon. */
void processinput(short snum)
{
    /* COMPILER_STEERED: local order for Watcom's allocation and stack homes. */
    int32_t fz;
    int32_t yvect;
    int32_t xvect;
    int32_t doubvel;
    int32_t cz;
    short psectlotag;
    int32_t wpos;
    short i;
    int32_t hz;
    int32_t lz;
    int32_t tics2;
    int32_t eye;

    auto const mouseView = ld_input_take_mouse_view(snum);
    auto &mouseRemainder = mouseViewRemainder[snum];
    // Keep the keyboard look model until the mouse actually takes over
    // pitch. This also covers live replays of the original digital commands.
    bool &aiming = mousePitchActive[snum];
    aiming = ld_input_mouse_aiming() && (aiming || mouseView.q16horz != 0);

    if (ps[snum].health <= 0) {
        if ((sector[ps[snum].cursectnum].lotag & 0x7FFF) == 2) {
            if (klabs(ps[snum].posz - sector[ps[snum].cursectnum].floorz) > 4608)
                ps[snum].posz += 348;
            updatesector(ps[snum].posx, ps[snum].posy, &ps[snum].cursectnum);
            clipmove(&ps[snum].posx, &ps[snum].posy, &ps[snum].posz, &ps[snum].cursectnum, 0, 0, 144, 1024, 1024, 0);
            setsprite(ps[snum].i, ps[snum].posx, ps[snum].posy, ps[snum].posz);
        }
        return;
    }
    if (ps[snum].newowner >= 0) {
        i = ps[snum].newowner;
        ps[snum].posx = sprite[i].x;
        ps[snum].posy = sprite[i].y;
        ps[snum].posz = sprite[i].z;
        ps[snum].ang = sprite[i].ang;
        return;
    }
    if (ps[snum].fta[ps[snum].ftq] > 1)
        ps[snum].fta[ps[snum].ftq]--;
    doubvel = synctics;
    if (syncbits[snum] & SB_LOOK_LEFT)
        ps[snum].look_ang -= 192;
    else if (syncbits[snum] & SB_LOOK_RIGHT)
        ps[snum].look_ang += 192;
    ps[snum].look_ang -= ps[snum].look_ang / 3;
    /* COMPILER_STEERED: compute the run step early to get a stack home for it. */
    tics2 = doubvel + doubvel;
    if (ps[snum].on_crane >= 0) {
        /* Duke/RR lock player translation while carried. The original crane
           jump bypasses xvect/yvect assignments, so give clipmove the locked
           zero velocity rather than stale caller-stack values. */
        xvect = 0;
        yvect = 0;
        goto domove;
    }

    getzrange(ps[snum].posx, ps[snum].posy, ps[snum].posz, ps[snum].cursectnum, &cz, &hz, &fz, &lz, 128, 0);
    if (ps[snum].jetpack_on == 0) {
        int dx = ps[snum].oposx - ps[snum].posx, dy = ps[snum].oposy - ps[snum].posy;

        ps[snum].bobcounter += ksqrt(dx * dx + dy * dy);
    }
    ps[snum].oposx = ps[snum].posx;
    ps[snum].oposy = ps[snum].posy;
    ps[snum].oposz = ps[snum].posz;
    ps[snum].oang = ps[snum].ang;
    if (ps[snum].steroids_on)
        ps[snum].steroids_on--;

    update_air(snum);

    psectlotag = sector[ps[snum].cursectnum].lotag & 0x7FFF;
    if (psectlotag == 2) {
        if (syncvel[snum] < 0)
            syncvel[snum] >>= 2;
        ps[snum].jumping_counter = 0;
        if (syncbits[snum] & SB_JUMP) {
            if (ps[snum].poszv > -2048)
                ps[snum].poszv -= 348;
            else
                ps[snum].poszv = -2048;
        } else if (syncbits[snum] & SB_CROUCH) {
            if (ps[snum].poszv < 2048)
                ps[snum].poszv += 348;
            else
                ps[snum].poszv = 2048;
        } else {
            ps[snum].bobcounter += 32;
            ps[snum].poszv += engineGetSineTable()[(2 * ps[snum].bobcounter) & 2047] >> 8;
            ps[snum].poszv >>= 1;
        }
        ps[snum].posz += ps[snum].poszv;
        if (fz - 3840 < ps[snum].posz)
            ps[snum].posz += (fz - 3840 - ps[snum].posz) >> 1;
        {
            int32_t top = cz + 1024;

            if (top > ps[snum].posz) {
                ps[snum].posz = top;
                ps[snum].poszv = 0;
            }
        }
        goto doturn;
    }
    if (ps[snum].jetpack_on) {
        ps[snum].on_ground = 0;
        ps[snum].jumping_counter = 0;
        if (syncbits[snum] & SB_RUN)
            doubvel = tics2;
        if (ps[snum].jetpack_on < 11) {
            if (ps[snum].jetpack_on == 10)
                spritesound(19, ps[snum].i);
            ps[snum].posz -= ++ps[snum].jetpack_on << 7;
        }
        if (syncbits[snum] & SB_JUMP)
            ps[snum].posz -= 2048;
        if (syncbits[snum] & SB_CROUCH)
            ps[snum].posz += 3096;
        if (!aiming) {
            if (syncvel[snum] > 0)
                ps[snum].horiz -= 16;
            if (syncvel[snum] < 0)
                ps[snum].horiz += 16;
        }
        if (fz - 4096 < ps[snum].posz)
            ps[snum].posz += (fz - 4096 - ps[snum].posz) >> 1;
        if (cz + 4096 > ps[snum].posz)
            ps[snum].posz += (cz + 4096 - ps[snum].posz) >> 1;
        goto doturn;
    }
    if (psectlotag == 2)
        goto doturn;
    stopsound(19);
    if ((sector[ps[snum].cursectnum].lotag & 0x7FFF) == 1) {
        short s;

        ps[snum].bobcounter += 128;
        s = engineGetSineTable()[(ps[snum].bobcounter >> 1) & 2047];
        eye = 34;
        ps[snum].posz += klabs(s) >> 6;
        if (ps[snum].on_ground == 0 && (syncbits[snum] & SB_RUN))
            doubvel = tics2;
    } else {
        eye = 40;
        if (!(syncbits[snum] & SB_CROUCH) && (syncbits[snum] & SB_RUN))
            doubvel = tics2;
    }
    if (fz - (eye << 8) > ps[snum].posz) {
        ps[snum].on_ground = 0;
        if (ps[snum].poszv < 6144)
            ps[snum].poszv += 320;
        ps[snum].bobcounter = 0;
    } else {
        if (ps[snum].on_ground == 0 && ps[snum].poszv > 3072) {
            spritesound(9, ps[snum].i);
            ps[snum].hard_landing = (unsigned char)(ps[snum].poszv >> 10);
        }
        ps[snum].on_ground = 1;
        if (eye == 40) {
            ps[snum].posz += (fz - (eye << 8) - ps[snum].posz) >> 1;
            if (ps[snum].poszv > 0)
                ps[snum].poszv -= 512;
            else
                ps[snum].poszv = 0;
        } else {
            ps[snum].posz += (fz - (eye << 8) - ps[snum].posz) >> 2;
            if (ps[snum].poszv > 0)
                ps[snum].poszv -= 64;
            else
                ps[snum].poszv = 0;
        }
        if ((syncbits[snum] & SB_JUMP) && ps[snum].jumping_counter == 0 && fz - cz > 17408) {
            ps[snum].jumping_counter = 348;
            spritesound(8, ps[snum].i);
        }
        if ((syncbits[snum] & SB_CROUCH) && ps[snum].on_ground) {
            if (eye == 40)
                ps[snum].posz += 3072;
            else
                ps[snum].posz += 2048;
        }
    }
    if (ps[snum].jumping_counter) {
        short jump;

        /* COMPILER_STEERED: the oracle reloads the counter after this store. */
        ps[snum].bobcounter = 1024;
        jump = ps[snum].jumping_counter;
        if (jump < 1024) {
            ps[snum].on_ground = 0;
            ps[snum].poszv -= engineGetSineTable()[jump] >> 5;
            ps[snum].jumping_counter += 92;
        } else {
            ps[snum].jumping_counter = 0;
            ps[snum].poszv = 0;
        }
    }
    if (cz + 4096 > ps[snum].posz) {
        ps[snum].posz = cz + 4096;
        ps[snum].jumping_counter = 0;
        ps[snum].poszv = 512;
    }
    ps[snum].posz += ps[snum].poszv;

doturn:
    if (syncangvel[snum]) {
        ps[snum].ang += doubvel * syncangvel[snum] / 24;
        ps[snum].ang = (ps[snum].ang + 2048) & 2047;
    }
    if (mouseView.q16avel) {
        mouseRemainder.q16avel += mouseView.q16avel;
        ps[snum].ang = (ps[snum].ang + mouseRemainder.q16avel / fix16_one) & 2047;
        mouseRemainder.q16avel %= fix16_one;
    }
    if (klabs(cz - fz) < 7168) {
        sectortype *sec = &sector[ps[snum].cursectnum];
        psectlotag = sec->lotag & 0x7FFF;
        if (psectlotag > 2 && psectlotag != 23) {
            sec->ceilingz -= 1024;
            if (ud.debug == 0 && ps[snum].shield_amount > 0)
                ps[snum].shield_amount -= 4;
            else if (ps[snum].health > 0)
                ps[snum].health -= 5;
            else
                ps[snum].health = 0;
        }
    }
    xvect = yvect = 0;
    if (syncsvel[snum] | syncvel[snum]) {
        if (engineGetSineTable()[ps[snum].bobcounter & 2047] >> 12 == 3) {
            if (ps[snum].walking_snd_toggle == 0 && ps[snum].on_ground) {
                switch (sector[ps[snum].cursectnum].lotag & 0x7FFF) {
                case 1:
                    spritesound(28, ps[snum].i);
                    ps[snum].walking_snd_toggle = 1;
                    break;
                case 2:
                    break;
                default:
                    spritesound(2, ps[snum].i);
                    ps[snum].walking_snd_toggle = 1;
                    break;
                }
            }
        } else
            ps[snum].walking_snd_toggle = 0;
        if (ps[snum].hard_landing)
            doubvel = 0;
        if (syncvel[snum]) {
            xvect += (doubvel * syncvel[snum] * engineGetSineTable()[(ps[snum].ang + 2560) & 2047]) >> 3;
            yvect += (doubvel * syncvel[snum] * engineGetSineTable()[(ps[snum].ang + 2048) & 2047]) >> 3;
        }
        if (syncsvel[snum]) {
            xvect += (doubvel * syncsvel[snum] * engineGetSineTable()[(ps[snum].ang + 2048) & 2047]) >> 3;
            yvect += (doubvel * syncsvel[snum] * engineGetSineTable()[(ps[snum].ang + 1536) & 2047]) >> 3;
        }
        if (syncbits[snum] & SB_CROUCH) {
            xvect >>= 1;
            yvect >>= 1;
        }
        if (!aiming) {
            ps[snum].horiz += engineGetSineTable()[(ps[snum].bobcounter + 1024) & 2047] >> 13;
            if (ps[snum].horiz > 50 && ps[snum].horiz < 150)
                ps[snum].horiz += 32 - ps[snum].horiz / 3;
        }
    }

domove:
    updatesector(ps[snum].posx, ps[snum].posy, &ps[snum].cursectnum);
    clipmove(&ps[snum].posx, &ps[snum].posy, &ps[snum].posz, &ps[snum].cursectnum, xvect, yvect, 144, 1024, 1024, 0);
    setsprite(ps[snum].i, ps[snum].posx, ps[snum].posy, ps[snum].posz);
    if (aiming) {
        // As in Rednukem, Center View and a hard landing request a finite
        // return to center. Walking, jetpack use and weapon selection do not.
        auto &center = mouseReturnToCenter[snum];
        if ((syncbits[snum] & SB_CENTER_VIEW) || ps[snum].hard_landing)
            center = 9;
        else if (mouseView.q16horz)
            center = 0;
        if (syncbits[snum] & SB_LOOK_UP)
            ps[snum].horiz += 48;
        else if (syncbits[snum] & SB_LOOK_DOWN)
            ps[snum].horiz -= 48;
        else if (center) {
            --center;
            ps[snum].horiz += (100 - ps[snum].horiz) / 3;
            if (klabs(ps[snum].horiz - 100) < 5) {
                ps[snum].horiz = 100;
                center = 0;
            }
        }
    } else if ((syncbits[snum] & SB_CENTER_VIEW) || ps[snum].jetpack_on || ps[snum].current_weapon == RPG || ps[snum].hard_landing) {
        ps[snum].horiz += 32 - ps[snum].horiz / 3;
        if (ps[snum].current_weapon == RPG || ps[snum].jetpack_on) {
            if (syncbits[snum] & SB_LOOK_UP)
                ps[snum].horiz += 64;
            else if (syncbits[snum] & SB_LOOK_DOWN)
                ps[snum].horiz -= 64;
        }
    } else if (syncbits[snum] & SB_LOOK_UP) {
        ps[snum].horiz += 48;
    } else if (syncbits[snum] & SB_LOOK_DOWN) {
        ps[snum].horiz -= 48;
    }
    if (ps[snum].hard_landing > 0) {
        ps[snum].hard_landing--;
        ps[snum].horiz -= 13 * ps[snum].hard_landing;
    }
    if (syncbits[snum] & SB_CENTER_VIEW)
        mouseRemainder.q16horz = 0;
    if (mouseView.q16horz) {
        // As in Duke and Exhumed, add the mouse delta in angular space.
        fix16_t const q16horiz = ld_player_preview_pitch(snum, mouseView.q16horz);
        ps[snum].horiz = fix16_to_int(q16horiz);
        mouseRemainder.q16horz = q16horiz - fix16_from_int(ps[snum].horiz);
    }
    if (ps[snum].horiz > 199) {
        ps[snum].horiz = 199;
        mouseRemainder.q16horz = 0;
    } else if (ps[snum].horiz < 0) {
        ps[snum].horiz = 0;
        mouseRemainder.q16horz = 0;
    }

    if (ps[snum].knuckle_incs && lockclock - ps[snum].weapon_clock > 5) {
        ps[snum].weapon_clock = (unsigned char)lockclock;
        ps[snum].knuckle_incs++;
        if (ps[snum].knuckle_incs == 12 || (syncbits[snum] & SB_FIRE)) {
            ps[snum].knuckle_incs = 0;
            ps[snum].weapon_pos = 0x81;
        }
        return;
    }
    wpos = ps[snum].weapon_pos;
    if ((wpos & 0x7F) > 2 && ps[snum].current_weapon == SHOTSPARK1 && ps[snum].kickback_pic < 5) {
        spawn_pistol_tracer(snum);
    }
    if ((wpos & 0x7F) && (wpos & 0x7F) != 6) {
        if (wpos & 0x80)
            ps[snum].weapon_pos++;
        else
            ps[snum].weapon_pos--;
    } else if (ps[snum].last_weapon >= 0) {
        ps[snum].weapon_pos = 0x81;
        ps[snum].last_weapon = -1;
    }

    if ((syncbits[snum] & SB_FIRE) && ps[snum].kickback_pic == 0 && ps[snum].last_weapon == -1) {
        if ((ps[snum].weapon_pos & 0x7F) != 6)
            ps[snum].weapon_pos = 0x81;
        switch (ps[snum].current_weapon) {
        case SHOTSPARK1: {
            short ammo = ps[snum].ammo_amount;

            if (ammo > 0) {
                ps[snum].kickback_pic = 1;
                ps[snum].ammo_amount = ammo - 1;
            }
            break;
        }
        case BULLET:
            if (ps[snum].ammo_bat_amount > 0) {
                ps[snum].kickback_pic = 2;
                ps[snum].ammo_bat_amount--;
            }
            break;
        case RPG:
            ps[snum].kickback_pic = 1;
            break;
        case CLUB:
            if (ps[snum].current_weapon == CLUB) {
                if (ps[snum].ammo_bat_amount)
                    ps[snum].knee_sequence = 5;
                else
                    ps[snum].knee_sequence = krand() % 5;
            }
        case HEAVYHBOMB:
        case HANDREMOTE:
            ps[snum].kickback_pic = 1;
            break;
        }
        if (ps[snum].kickback_pic)
            ps[snum].weapon_clock = (unsigned char)lockclock;
        return;
    }
    if (ps[snum].kickback_pic == 0 || lockclock - ps[snum].weapon_clock <= 7)
        return;
    ps[snum].weapon_clock = (unsigned char)lockclock;
    switch (ps[snum].current_weapon) {
    case HEAVYHBOMB:
        if (++ps[snum].kickback_pic == 11) {
            if (ps[snum].ammo_h_amount > 0)
                ps[snum].ammo_h_amount--;
            EGS(ps[snum].cursectnum, (engineGetSineTable()[(ps[snum].ang + 512) & 2047] >> 4) + ps[snum].posx,
                (engineGetSineTable()[ps[snum].ang & 2047] >> 4) + ps[snum].posy, ps[snum].posz + 1024, 1, HEAVYHBOMB, -16, 16, 16,
                ps[snum].ang, 128, -348, ps[snum].i, 1);
            ps[snum].hbomb_on = 1;
        }
        if (ps[snum].kickback_pic > 19) {
            ps[snum].current_weapon = HANDREMOTE;
            ps[snum].kickback_pic = 0;
        }
        break;
    case HANDREMOTE:
        if (++ps[snum].kickback_pic == 2)
            ps[snum].hbomb_on = 0;
        if (ps[snum].kickback_pic == 10) {
            ps[snum].kickback_pic = 0;
            if (ps[snum].ammo_h_amount)
                ps[snum].current_weapon = HEAVYHBOMB;
            else
                addweapon(snum, SHOTSPARK1, 0);
        }
        break;
    case SHOTSPARK1:
        if (ps[snum].kickback_pic == 1) {
            shoot(ps[snum].i, SHOTSPARK1, 0);
        } else if (ps[snum].kickback_pic == 2)
            spawn(ps[snum].i, 1165);
        ps[snum].kickback_pic++;
        if (ps[snum].kickback_pic >= 5 && (ps[snum].ammo_amount % 12 != 0 || ps[snum].ammo_amount == 0))
            ps[snum].kickback_pic = 0;
        if (ps[snum].kickback_pic == 27)
            ps[snum].kickback_pic = 0;
        break;
    case BULLET:
        ps[snum].kickback_pic++;
        if (ps[snum].kickback_pic >= 6)
            ps[snum].kickback_pic = 0;
        if (ps[snum].kickback_pic == 3) {
            shoot(ps[snum].i, BULLET, 0);
        }
        break;
    case CLUB: {
        unsigned char frame;

        ps[snum].kickback_pic++;
        frame = clubframes[ps[snum].knee_sequence][ps[snum].kickback_pic];
        switch (frame) {
        case 255:
            ps[snum].kickback_pic = 0;
            break;
        case 3:
            if (ps[snum].kickback_pic == 4 && ps[snum].ammo_bat_amount && (syncbits[snum] & SB_FIRE)
                && (sector[ps[snum].cursectnum].lotag & 0x7FFF) != 2) {
                shoot(ps[snum].i, CLUB, 0);
                spritesound(24, ps[snum].i);
                ps[snum].ammo_bat_amount--;
                ps[snum].kickback_pic--;
                ps[snum].knee_flash++;
            }
            break;
        case 4:
            shoot(ps[snum].i, CLUB, 0);
            break;
        }
        break;
    }
    case RPG:
        if (ps[snum].ammo_r_amount > 0 && (syncbits[snum] & SB_FIRE) && ps[snum].kickback_pic == 10) {
            ps[snum].kickback_pic = 11;
            ps[snum].ammo_r_amount--;
            shoot(ps[snum].i, RPG, 0);
            ps[snum].horiz += 64;
        }
        if (ps[snum].kickback_pic > 10) {
            if (ps[snum].kickback_pic < 18)
                ps[snum].kickback_pic++;
            else
                ps[snum].kickback_pic = 10;
        } else if (ps[snum].kickback_pic != 0 && ps[snum].kickback_pic < 10)
            ps[snum].kickback_pic++;
        break;
    }
}

} // namespace lameduke
