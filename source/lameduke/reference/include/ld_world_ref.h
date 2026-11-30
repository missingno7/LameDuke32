#ifndef LAMEDUKE_LD_WORLD_REF_H
#define LAMEDUKE_LD_WORLD_REF_H
#include "ld_world.h"

/* Stable semantic identifiers, never native struct offsets or addresses. */
enum ld_world_object { LD_WORLD_NULL=0, LD_WORLD_SECTOR=1, LD_WORLD_WALL=2,
                       LD_WORLD_SPRITE=3, LD_WORLD_LEGACY_WALL_TAIL=4 };
enum ld_world_field { LD_WORLD_NO_FIELD=0, LD_WORLD_X=1, LD_WORLD_Y=2,
                      LD_WORLD_Z=3, LD_WORLD_CEILING_Z=4, LD_WORLD_FLOOR_Z=5 };
enum { LD_WORLD_REF_VERSION=1 };
typedef struct ld_world_ref { uint32_t object, index, field; } ld_world_ref;
typedef struct ld_world_view {
    struct sectortype *sectors;
    uint32_t sector_capacity;
    struct walltype *walls;
    uint32_t wall_capacity;
    struct spritetype *sprites;
    uint32_t sprite_capacity;
} ld_world_view;

#ifdef __cplusplus
extern "C" {
#endif
ld_world_ref ld_sector_ref(int32_t index, uint32_t field);
ld_world_ref ld_wall_ref(int32_t index, uint32_t field);
ld_world_ref ld_sprite_ref(int32_t index, uint32_t field);
int ld_world_ref_equal(ld_world_ref left, ld_world_ref right);
/* Bounds are allocated backing, including inactive records retained by the
 * historical state. Active-map topology is a separate content/load policy. */
int ld_world_ref_valid(const ld_world_view *world, ld_world_ref ref);
int ld_world_ref_read(const ld_world_view *world, ld_world_ref ref, int32_t *out);
int ld_world_ref_write(const ld_world_view *world, ld_world_ref ref, int32_t value);
/* Validation-only projection. Invalid identities fail; they never become null.
 * Production animation access uses read/write above, not this address. */
int ld_world_ref_legacy_address(const ld_world_view *world, ld_world_ref ref, uintptr_t *out);
#ifdef __cplusplus
}
#endif
#endif
