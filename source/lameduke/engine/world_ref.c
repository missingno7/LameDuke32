#include "ld_world_ref.h"
#include "ld_v5_io.h"
#include <string.h>

ld_world_ref ld_sector_ref(int32_t index, uint32_t field)
{ ld_world_ref ref={LD_WORLD_SECTOR,(uint32_t)index,field}; return ref; }
ld_world_ref ld_wall_ref(int32_t index, uint32_t field)
{
    ld_world_ref ref={LD_WORLD_WALL,(uint32_t)index,field};
    if (index == -1) { ref.object=LD_WORLD_LEGACY_WALL_TAIL; ref.index=0; }
    return ref;
}
ld_world_ref ld_sprite_ref(int32_t index, uint32_t field)
{ ld_world_ref ref={LD_WORLD_SPRITE,(uint32_t)index,field}; return ref; }
int ld_world_ref_equal(ld_world_ref left, ld_world_ref right)
{ return left.object==right.object && left.index==right.index && left.field==right.field; }

static uint8_t *field_address(const ld_world_view *world, ld_world_ref ref)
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
static int legacy_tail(const ld_world_view *world, ld_world_ref ref)
{
    return world && world->sectors && world->sector_capacity &&
        ref.object==LD_WORLD_LEGACY_WALL_TAIL && !ref.index &&
        (ref.field==LD_WORLD_X || ref.field==LD_WORLD_Y);
}
static int null_ref(ld_world_ref ref)
{ return ref.object==LD_WORLD_NULL && !ref.index && !ref.field; }
int ld_world_ref_valid(const ld_world_view *world, ld_world_ref ref)
{ return null_ref(ref) || legacy_tail(world,ref) || field_address(world,ref)!=NULL; }

int ld_world_ref_read(const ld_world_view *world, ld_world_ref ref, int32_t *out)
{
    if (!out) return 0;
    uint8_t *address=field_address(world,ref);
    if (address) { memcpy(out,address,sizeof(*out)); return 1; }
    if (!legacy_tail(world,ref)) return 0;
    uint8_t wire[LD_V5_SECTOR_BYTES];
    ld_v5_encode_sector(wire,&world->sectors[world->sector_capacity-1]);
    *out=ld_v5_read_i32(wire+(ref.field==LD_WORLD_X ? 2 : 6));
    return 1;
}
int ld_world_ref_write(const ld_world_view *world, ld_world_ref ref, int32_t value)
{
    uint8_t *address=field_address(world,ref);
    if (address) { memcpy(address,&value,sizeof(value)); return 1; }
    if (!legacy_tail(world,ref)) return 0;
    uint8_t wire[LD_V5_SECTOR_BYTES];
    struct sectortype *tail=&world->sectors[world->sector_capacity-1];
    ld_v5_encode_sector(wire,tail);
    ld_v5_write_i32(wire+(ref.field==LD_WORLD_X ? 2 : 6),value);
    ld_v5_decode_sector(tail,wire);
    return 1;
}
int ld_world_ref_legacy_address(const ld_world_view *world, ld_world_ref ref, uintptr_t *out)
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
