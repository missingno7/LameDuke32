#ifndef LAMEDUKE_LD_V5_IO_H
#define LAMEDUKE_LD_V5_IO_H
#include "ld_world.h"

#ifdef __cplusplus
extern "C" {
#endif
/* Exactly the indicated number of wire bytes; callers own length validation.
 * Encode/decode every field, including reserved bits and unused neighbor pairs.
 * No runtime pointers, native long widths or host byte order enter this codec. */
#define LD_V5_CODEC(record, tag) \
    void ld_v5_decode_##record(struct tag *out, const uint8_t *wire); \
    void ld_v5_encode_##record(uint8_t *wire, const struct tag *value);
LD_V5_CODEC(sector, sectortype)
LD_V5_CODEC(wall, walltype)
LD_V5_CODEC(sprite, spritetype)
LD_V5_CODEC(extra, extratype)
#undef LD_V5_CODEC
uint16_t ld_v5_read_u16(const uint8_t *wire);
int32_t ld_v5_read_i32(const uint8_t *wire);
void ld_v5_write_u16(uint8_t *wire, uint16_t value);
void ld_v5_write_i32(uint8_t *wire, int32_t value);
#ifdef __cplusplus
}
#endif
#endif
