#include "v5_io.h"

#include <climits>

namespace lameduke
{

static uint8_t decode_uint8_t(const uint8_t *p) { return p[0]; }
static int8_t decode_int8_t(const uint8_t *p)
{ return p[0] <= INT8_MAX ? (int8_t)p[0] : (int8_t)(-1-(int)(UINT8_MAX-p[0])); }
uint16_t V5_ReadU16(const uint8_t *p) { return (uint16_t)(p[0] | (uint16_t)p[1]<<8); }
static uint16_t decode_uint16_t(const uint8_t *p) { return V5_ReadU16(p); }
static int16_t decode_int16_t(const uint8_t *p)
{
    uint16_t v = V5_ReadU16(p);
    return v <= INT16_MAX ? (int16_t)v : (int16_t)(-1-(int32_t)(UINT16_MAX-v));
}
int32_t V5_ReadI32(const uint8_t *p)
{
    uint32_t v = (uint32_t)p[0] | (uint32_t)p[1]<<8 | (uint32_t)p[2]<<16 | (uint32_t)p[3]<<24;
    return v <= INT32_MAX ? (int32_t)v : -1-(int32_t)(UINT32_MAX-v);
}
static int32_t decode_int32_t(const uint8_t *p) { return V5_ReadI32(p); }
static void encode_uint8_t(uint8_t *p, uint8_t v) { p[0] = v; }
static void encode_int8_t(uint8_t *p, int8_t v) { p[0] = (uint8_t)v; }
void V5_WriteU16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v>>8); }
static void encode_uint16_t(uint8_t *p, uint16_t v) { V5_WriteU16(p, v); }
static void encode_int16_t(uint8_t *p, int16_t v) { V5_WriteU16(p, (uint16_t)v); }
void V5_WriteI32(uint8_t *p, int32_t value)
{
    uint32_t v = (uint32_t)value;
    for (unsigned i=0; i<4; ++i) p[i] = (uint8_t)(v>>(i*8));
}
static void encode_int32_t(uint8_t *p, int32_t v) { V5_WriteI32(p, v); }

#define LD_V5_DECODE(type, name) out->name = decode_##type(wire); wire += sizeof(type);
#define LD_V5_ENCODE(type, name) encode_##type(wire, value->name); wire += sizeof(type);
#define LD_V5_IMPL(record, tag, fields) \
    void V5_Decode##record(struct tag *out, const uint8_t *wire) { fields(LD_V5_DECODE) } \
    void V5_Encode##record(uint8_t *wire, const struct tag *value) { fields(LD_V5_ENCODE) }
LD_V5_IMPL(Sector, v5_sectortype, LD_V5_SECTOR_FIELDS)
LD_V5_IMPL(Wall, v5_walltype, LD_V5_WALL_FIELDS)
LD_V5_IMPL(Sprite, v5_spritetype, LD_V5_SPRITE_FIELDS)
#undef LD_V5_IMPL
#undef LD_V5_DECODE
#undef LD_V5_ENCODE

void V5_DecodeExtra(struct extratype *out, const uint8_t *wire)
{
    for (unsigned i=0; i<4; ++i) out->tag[i] = decode_int16_t(wire+2*i);
    out->point2 = decode_int16_t(wire+8);
}
void V5_EncodeExtra(uint8_t *wire, const struct extratype *value)
{
    for (unsigned i=0; i<4; ++i) encode_int16_t(wire+2*i, value->tag[i]);
    encode_int16_t(wire+8, value->point2);
}

} // namespace lameduke
