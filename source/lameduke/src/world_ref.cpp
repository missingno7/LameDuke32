#include "world_ref.h"
#include "engine_1994.h"

namespace lameduke
{

WorldRef World_SectorRef(int32_t index, uint32_t field)
{ WorldRef ref={LD_WORLD_SECTOR,(uint32_t)index,field}; return ref; }
WorldRef World_WallRef(int32_t index, uint32_t field)
{
    WorldRef ref={LD_WORLD_WALL,(uint32_t)index,field};
    if (index == -1) { ref.object=LD_WORLD_LEGACY_WALL_TAIL; ref.index=0; }
    return ref;
}
WorldRef World_SpriteRef(int32_t index, uint32_t field)
{ WorldRef ref={LD_WORLD_SPRITE,(uint32_t)index,field}; return ref; }
int World_RefEqual(WorldRef left, WorldRef right)
{ return left.object==right.object && left.index==right.index && left.field==right.field; }

static uint8_t *field_address(const WorldView *world, WorldRef ref)
{
    if (!world) return NULL;
    switch (ref.object) {
    case LD_WORLD_SECTOR:
        if (!world->sectors || ref.index>=world->sector_capacity) return NULL;
        if (ref.field==LD_WORLD_CEILING_Z) return (uint8_t *)&world->sectors[ref.index].ceilingz;
        if (ref.field==LD_WORLD_FLOOR_Z) return (uint8_t *)&world->sectors[ref.index].floorz;
        break;
    case LD_WORLD_WALL:
        if (!world->walls || ref.index>=world->wall_capacity) return NULL;
        if (ref.field==LD_WORLD_X) return (uint8_t *)&world->walls[ref.index].x;
        if (ref.field==LD_WORLD_Y) return (uint8_t *)&world->walls[ref.index].y;
        break;
    case LD_WORLD_SPRITE:
        if (!world->sprites || ref.index>=world->sprite_capacity) return NULL;
        if (ref.field==LD_WORLD_X) return (uint8_t *)&world->sprites[ref.index].x;
        if (ref.field==LD_WORLD_Y) return (uint8_t *)&world->sprites[ref.index].y;
        if (ref.field==LD_WORLD_Z) return (uint8_t *)&world->sprites[ref.index].z;
        break;
    }
    return NULL;
}
static int legacy_tail(const WorldView *world, WorldRef ref)
{
    return world && world->sectors && world->sector_capacity &&
        ref.object==LD_WORLD_LEGACY_WALL_TAIL && !ref.index &&
        (ref.field==LD_WORLD_X || ref.field==LD_WORLD_Y);
}
static int null_ref(WorldRef ref)
{ return ref.object==LD_WORLD_NULL && !ref.index && !ref.field; }
int World_RefValid(const WorldView *world, WorldRef ref)
{ return null_ref(ref) || legacy_tail(world,ref) || field_address(world,ref)!=NULL; }

int World_ReadField(const WorldView *world, WorldRef ref, int32_t *out)
{
    if (!out) return 0;
    uint8_t *address=field_address(world,ref);
    if (address) { memcpy(out,address,sizeof(*out)); return 1; }
    if (!legacy_tail(world,ref)) return 0;
    *out = legacyWallTailRead(ref.field);
    return 1;
}
int World_WriteField(const WorldView *world, WorldRef ref, int32_t value)
{
    uint8_t *address=field_address(world,ref);
    if (address) { memcpy(address,&value,sizeof(value)); return 1; }
    if (!legacy_tail(world,ref)) return 0;
    legacyWallTailWrite(ref.field, value);
    return 1;
}
int World_LegacyAddress(const WorldView *world, WorldRef ref, uintptr_t *out)
{
    if (!out) return 0;
    if (null_ref(ref)) { *out=0; return 1; }
    uint8_t *address=field_address(world,ref);
    if (!address && legacy_tail(world,ref))
        address=(uint8_t *)&world->sectors[world->sector_capacity-1]+(ref.field==LD_WORLD_X ? 2 : 6);
    if (!address) return 0;
    *out=(uintptr_t)address;
    return 1;
}

} // namespace lameduke
