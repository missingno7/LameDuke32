#pragma once

#include "ld_v5_wire.h"

namespace lameduke
{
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


/* Exactly the indicated number of wire bytes; callers own length validation.
 * Encode/decode every field, including reserved bits and unused neighbor pairs.
 * No runtime pointers, native long widths or host byte order enter this codec. */
#define LD_V5_CODEC(record, tag) \
    void ld_v5_decode_##record(struct tag *out, const uint8_t *wire); \
    void ld_v5_encode_##record(uint8_t *wire, const struct tag *value);
LD_V5_CODEC(sector, v5_sectortype)
LD_V5_CODEC(wall, v5_walltype)
LD_V5_CODEC(sprite, v5_spritetype)
LD_V5_CODEC(extra, extratype)
#undef LD_V5_CODEC
uint16_t ld_v5_read_u16(const uint8_t *wire);
int32_t ld_v5_read_i32(const uint8_t *wire);
void ld_v5_write_u16(uint8_t *wire, uint16_t value);
void ld_v5_write_i32(uint8_t *wire, int32_t value);
} // namespace lameduke
