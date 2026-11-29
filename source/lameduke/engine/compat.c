/* Narrow source-layout compatibility for confirmed original out-of-bounds reads. */
#include <stddef.h>
#include "build.h"
#include "ld_compat.h"

/* In the original 32-bit image sprite[-1].ang is twenty bytes before sprite.
 * The audited original layout places extra immediately before sprite, so that
 * read aliases extra[MAXEXTRAS-2].tag[0]. Keep the relationship structural. */
typedef char ld_sprite_angle_tail_alias_width[
    sizeof(struct spritetype) - offsetof(struct spritetype, ang)
        == 2 * sizeof(struct extratype) ? 1 : -1];
typedef char ld_extra_tag_alias_offset[
    offsetof(struct extratype, tag) == 0 ? 1 : -1];

long ld_legacy_sprite_angle(short index)
{
    if (index == -1)
        return extra[MAXEXTRAS - 2].tag[0];
    return sprite[index].ang;
}
