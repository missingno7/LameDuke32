/* Narrow source-layout compatibility for confirmed original out-of-bounds reads. */
#include <stddef.h>
#include <stdint.h>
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

/* In the historical packed image, sector[-1] spans bytes 1..37 of the last
 * sprite record. Keep this exact adjacent-record alias for observed reads. */
struct sectortype *ld_legacy_sector(short index)
{
    if (index == -1)
        return (struct sectortype *)((unsigned char *)&sprite[MAXSPRITES - 1] + 1);
    return &sector[index];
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
