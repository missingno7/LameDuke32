#ifndef LAMEDUKE_LD_WORLD_H
#define LAMEDUKE_LD_WORLD_H

#include "ld_v5_wire.h"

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
