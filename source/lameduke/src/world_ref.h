#pragma once

#include "build.h"

namespace lameduke
{
/* Stable semantic identifiers, never native struct offsets or addresses. */
enum WorldObject { LD_WORLD_NULL=0, LD_WORLD_SECTOR=1, LD_WORLD_WALL=2,
                       LD_WORLD_SPRITE=3, LD_WORLD_LEGACY_WALL_TAIL=4 };
enum WorldField { LD_WORLD_NO_FIELD=0, LD_WORLD_X=1, LD_WORLD_Y=2,
                      LD_WORLD_Z=3, LD_WORLD_CEILING_Z=4, LD_WORLD_FLOOR_Z=5 };
enum { LD_WORLD_REF_VERSION=1 };
typedef struct WorldRef { uint32_t object, index, field; } WorldRef;
typedef struct WorldView {
    sectortype *sectors;
    uint32_t sector_capacity;
    walltype *walls;
    uint32_t wall_capacity;
    spritetype *sprites;
    uint32_t sprite_capacity;
} WorldView;

WorldRef World_SectorRef(int32_t index, uint32_t field);
WorldRef World_WallRef(int32_t index, uint32_t field);
WorldRef World_SpriteRef(int32_t index, uint32_t field);
int World_RefEqual(WorldRef left, WorldRef right);
/* Bounds are allocated backing, including inactive records retained by the
 * historical state. Active-map topology is a separate content/load policy. */
int World_RefValid(const WorldView *world, WorldRef ref);
int World_ReadField(const WorldView *world, WorldRef ref, int32_t *out);
int World_WriteField(const WorldView *world, WorldRef ref, int32_t value);
/* Validation-only projection. Invalid identities fail; they never become null.
 * Production animation access uses read/write above, not this address. */
int World_LegacyAddress(const WorldView *world, WorldRef ref, uintptr_t *out);
} // namespace lameduke
