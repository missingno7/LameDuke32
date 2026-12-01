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

static_assert(sizeof(v5_sectortype) == LD_V5_SECTOR_BYTES, "Invalid v5 sector size");
static_assert(sizeof(v5_walltype) == LD_V5_WALL_BYTES, "Invalid v5 wall size");
static_assert(sizeof(v5_spritetype) == LD_V5_SPRITE_BYTES, "Invalid v5 sprite size");
static_assert(sizeof(extratype) == LD_V5_EXTRA_BYTES, "Invalid v5 extension size");

/* Exactly the indicated number of wire bytes; callers own length validation.
 * Encode/decode every field, including reserved bits and unused neighbor pairs.
 * No runtime pointers, native long widths or host byte order enter this codec. */
#define LD_V5_CODEC(record, tag) \
    void V5_Decode##record(struct tag *out, const uint8_t *wire); \
    void V5_Encode##record(uint8_t *wire, const struct tag *value);
LD_V5_CODEC(Sector, v5_sectortype)
LD_V5_CODEC(Wall, v5_walltype)
LD_V5_CODEC(Sprite, v5_spritetype)
LD_V5_CODEC(Extra, extratype)
#undef LD_V5_CODEC
uint16_t V5_ReadU16(const uint8_t *wire);
int32_t V5_ReadI32(const uint8_t *wire);
void V5_WriteU16(uint8_t *wire, uint16_t value);
void V5_WriteI32(uint8_t *wire, int32_t value);
} // namespace lameduke
