/* Narrow source-layout compatibility for confirmed original out-of-bounds reads. */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "build.h"
#include "ld_compat.h"

/* Keep the callee's actual narrow declaration; PLAYER historically used a
 * separate conflicting long declaration at its callsite. */
extern char checkhitceiling(short sect);

/* In the original 32-bit image sprite[-1].ang is twenty bytes before sprite.
 * The audited original layout places extra immediately before sprite, so that
 * read aliases extra[MAXEXTRAS-2].tag[0]. Keep the relationship structural. */
typedef char ld_sprite_angle_tail_alias_width[
    sizeof(struct spritetype) - offsetof(struct spritetype, ang)
        == 2 * sizeof(struct extratype) ? 1 : -1];
typedef char ld_extra_tag_alias_offset[
    offsetof(struct extratype, tag) == 0 ? 1 : -1];
typedef char ld_sector_ceiling_legacy_stride[
    sizeof(struct sectortype) == 37 ? 1 : -1];
typedef char ld_legacy_wall_adjacent_extent[
    sizeof(sector) == MAXSECTORS * sizeof(struct sectortype) &&
    sizeof(struct walltype) == 35 ? 1 : -1];
typedef char ld_legacy_sector_sprite_tail_extent[
    sizeof(struct spritetype) == 38 && sizeof(struct sectortype) == 37 ? 1 : -1];

long ld_legacy_sprite_angle(short index)
{
    if (index == -1)
        return extra[MAXEXTRAS - 2].tag[0];
    return sprite[index].ang;
}

/* In the original image wall immediately followed sector. The sliding-door
 * path can form wall[-1], which therefore aliases the final 35 bytes of the
 * sector array. Recreate only that observed one-record boundary alias. */
struct walltype *ld_legacy_wall(short index)
{
    if (index == -1)
        return (struct walltype *)((unsigned char *)sector + sizeof(sector) - sizeof(struct walltype));
    return &wall[index];
}

/* Numeric regions of the accepted original image. Invalid sector indices can
 * address these arrays: their contents must remain the live game data, not a
 * snapshot or a native-linker adjacency. Keep this map deliberately bounded;
 * pointer-bearing DOS storage needs a separate representation before use. */
static unsigned char *legacy_numeric_view(uint32_t address, size_t width)
{
    struct region { uint32_t address; unsigned char *data; size_t size; };
    const struct region regions[] = {
        { UINT32_C(0x37ab90), (unsigned char *)nextspritesect, sizeof(nextspritesect) },
        { UINT32_C(0x37cb90), (unsigned char *)prevspritesect, sizeof(prevspritesect) },
        { UINT32_C(0x37eb90), (unsigned char *)tilesizx, sizeof(tilesizx) },
        { UINT32_C(0x380b90), (unsigned char *)tilesizy, sizeof(tilesizy) },
        { UINT32_C(0x390f10), (unsigned char *)extra, sizeof(extra) },
        { UINT32_C(0x39af10), (unsigned char *)sprite, sizeof(sprite) },
        { UINT32_C(0x3c0f10), (unsigned char *)sector, sizeof(sector) },
        { UINT32_C(0x3ca310), (unsigned char *)wall, sizeof(wall) },
    };
    size_t i;

    for (i = 0; i < sizeof(regions) / sizeof(regions[0]); ++i) {
        uint32_t offset = address - regions[i].address;
        if (width <= regions[i].size && offset <= regions[i].size - width)
            return regions[i].data + offset;
    }
    fprintf(stderr, "Unmodeled original LameDuke numeric view: 0x%08lx (%lu bytes)\n",
            (unsigned long)address, (unsigned long)width);
    abort();
}

/* sector[-1] spans bytes 1..37 of the last sprite record. More negative
 * indices left in unwritten hitscan outputs reach sprite-list/tile arrays.
 * All aliases are calculated from record stride and the original addresses. */
struct sectortype *ld_legacy_sector(short index)
{
    if (index >= 0 && index < MAXSECTORS)
        return &sector[index];
    return (struct sectortype *)legacy_numeric_view(
        UINT32_C(0x3c0f10) + (uint32_t)(int32_t)index * sizeof(struct sectortype),
        sizeof(struct sectortype));
}

/* headspritesect[-1] is the saved keyboard vector's selector. Other negative
 * heads reach packed wall-tail words, sometimes across field boundaries.
 * memcpy preserves those exact two bytes without unaligned short accesses. */
static short legacy_keyboard_selector = 128;

short ld_legacy_sector_head(short index)
{
    short value;
    if (index >= 0 && index <= MAXSECTORS)
        return headspritesect[index];
    if (index == -1)
        return legacy_keyboard_selector;
    memcpy(&value, legacy_numeric_view(UINT32_C(0x410e3c) + (uint32_t)(int32_t)index * 2,
                                      sizeof(value)), sizeof(value));
    return value;
}

void ld_legacy_set_sector_head(short index, short value)
{
    if (index >= 0 && index <= MAXSECTORS)
        headspritesect[index] = value;
    else if (index == -1)
        legacy_keyboard_selector = value;
    else
        memcpy(legacy_numeric_view(UINT32_C(0x410e3c) + (uint32_t)(int32_t)index * 2,
                                   sizeof(value)), &value, sizeof(value));
}

/* PLAYER's original header declared this as long, but the callee returned
 * char. Watcom wrote AL only. For false returns, the caller's full-EAX test
 * therefore observed the upper bytes left by the callee's early branch. */
long ld_legacy_checkhitceiling(short sect)
{
    uint32_t returned;

    if (checkhitceiling(sect) != 0)
        return 1;

    if (sector[sect].hitag == 0) {
        /* Original 0x20318b..0x20319e computes EAX = signext(sect)*37;
         * the JE at 0x2031a8 reaches XOR AL at 0x2034cc. */
        returned = (uint32_t)(int32_t)sect * (uint32_t)sizeof(struct sectortype);
    } else {
        /* Unsupported ceiling pictures reach the same XOR after MOV AX,
         * ceilingpicnum. MOV AX preserves the upper word of the sector-offset
         * EAX, including its sign/high bits for nonstandard indices. */
        returned = ((uint32_t)(int32_t)sect * (uint32_t)sizeof(struct sectortype)
                    & UINT32_C(0xffff0000))
            | (uint16_t)sector[sect].ceilingpicnum;
    }

    return (long)(returned & UINT32_C(0xffffff00));
}
