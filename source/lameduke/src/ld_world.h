#ifndef LAMEDUKE_LD_WORLD_H
#define LAMEDUKE_LD_WORLD_H

/* Build Engine & Tools Copyright (c) 1993-1997 Ken Silverman.
 * Historical record declarations adapted from engine/build.h.
 * See BUILDLIC.TXT for license information. */
#include <stdint.h>

/* LameDuke's v5 world, shared by game, engine, state I/O and future editor.
 * Explicit byte widths and signedness are independent of the host's long/char.
 * Field order includes BOTH historical wall-neighbor pairs. These are not
 * modern Build v7 records. The lists also define the little-endian wire codec. */
#define LD_V5_SECTOR_FIELDS(F) \
    F(uint16_t, wallptr) F(uint16_t, wallnum) \
    F(int16_t, ceilingpicnum) F(int16_t, floorpicnum) \
    F(int16_t, ceilingheinum) F(int16_t, floorheinum) \
    F(int32_t, ceilingz) F(int32_t, floorz) \
    F(int8_t, ceilingshade) F(int8_t, floorshade) \
    F(uint8_t, ceilingxpanning) F(uint8_t, floorxpanning) \
    F(uint8_t, ceilingypanning) F(uint8_t, floorypanning) \
    F(uint8_t, ceilingstat) F(uint8_t, floorstat) \
    F(uint8_t, ceilingpal) F(uint8_t, floorpal) F(uint8_t, visibility) \
    F(int16_t, lotag) F(int16_t, hitag) F(int16_t, extra)

#define LD_V5_WALL_FIELDS(F) \
    F(int32_t, x) F(int32_t, y) F(int16_t, point2) \
    F(int16_t, picnum) F(int16_t, overpicnum) F(int8_t, shade) \
    F(int16_t, cstat) F(uint8_t, xrepeat) F(uint8_t, yrepeat) \
    F(uint8_t, xpanning) F(uint8_t, ypanning) \
    F(int16_t, nextsector1) F(int16_t, nextwall1) \
    F(int16_t, nextsector2) F(int16_t, nextwall2) \
    F(int16_t, lotag) F(int16_t, hitag) F(int16_t, extra)

#define LD_V5_SPRITE_FIELDS(F) \
    F(int32_t, x) F(int32_t, y) F(int32_t, z) \
    F(uint8_t, cstat) F(int8_t, shade) \
    F(uint8_t, xrepeat) F(uint8_t, yrepeat) \
    F(int16_t, picnum) F(int16_t, ang) F(int16_t, xvel) \
    F(int16_t, yvel) F(int16_t, zvel) F(int16_t, owner) \
    F(int16_t, sectnum) F(int16_t, statnum) \
    F(int16_t, lotag) F(int16_t, hitag) F(int16_t, extra)

enum { LD_V5_SECTOR_BYTES = 37, LD_V5_WALL_BYTES = 35,
       LD_V5_SPRITE_BYTES = 38, LD_V5_EXTRA_BYTES = 10 };

#pragma pack(push, 1)
#define LD_V5_MEMBER(type, name) type name;
struct v5_sectortype { LD_V5_SECTOR_FIELDS(LD_V5_MEMBER) };
struct v5_walltype { LD_V5_WALL_FIELDS(LD_V5_MEMBER) };
struct v5_spritetype { LD_V5_SPRITE_FIELDS(LD_V5_MEMBER) };
#undef LD_V5_MEMBER
struct extratype { int16_t tag[4]; int16_t point2; };
#pragma pack(pop)

typedef char ld_sector_v5_size[sizeof(struct v5_sectortype) == LD_V5_SECTOR_BYTES ? 1 : -1];
typedef char ld_wall_v5_size[sizeof(struct v5_walltype) == LD_V5_WALL_BYTES ? 1 : -1];
typedef char ld_sprite_v5_size[sizeof(struct v5_spritetype) == LD_V5_SPRITE_BYTES ? 1 : -1];
typedef char ld_extra_v5_size[sizeof(struct extratype) == LD_V5_EXTRA_BYTES ? 1 : -1];

#endif
