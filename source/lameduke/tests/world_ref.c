/* Portable field identity, rebinding, malformed references and historical alias. */
#include "ld_world_ref.h"
#include "ld_v5_io.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void check(int ok, const char *message)
{ if (!ok) { fprintf(stderr,"world reference: %s\n",message); exit(1); } }

int main(void)
{
    struct sectortype sectors[3]={0}, other[3]={0};
    struct walltype walls[3]={0};
    struct spritetype sprites[3]={0};
    ld_world_view world={sectors,3,walls,3,sprites,3}, rebound={other,3,walls,3,sprites,3};
    ld_world_ref refs[]={ld_sector_ref(1,LD_WORLD_CEILING_Z),ld_sector_ref(2,LD_WORLD_FLOOR_Z),
        ld_wall_ref(1,LD_WORLD_X),ld_wall_ref(2,LD_WORLD_Y),ld_sprite_ref(1,LD_WORLD_X),
        ld_sprite_ref(2,LD_WORLD_Y),ld_sprite_ref(1,LD_WORLD_Z)};
    void *addresses[]={&sectors[1].ceilingz,&sectors[2].floorz,&walls[1].x,&walls[2].y,
                      &sprites[1].x,&sprites[2].y,&sprites[1].z};
    for (unsigned i=0;i<sizeof(refs)/sizeof(refs[0]);++i) {
        int32_t value=(i&1) ? INT32_MIN+(int32_t)i : INT32_MAX-(int32_t)i, got=0;
        uintptr_t address=0;
        check(ld_world_ref_valid(&world,refs[i]),"regular field validity");
        check(ld_world_ref_write(&world,refs[i],value),"regular field write");
        check(ld_world_ref_read(&world,refs[i],&got) && got==value,"regular field read");
        check(!memcmp(addresses[i],&value,4),"actual world field changed");
        check(ld_world_ref_legacy_address(&world,refs[i],&address) && address==(uintptr_t)addresses[i],
              "legacy projection retains full uintptr width");
    }
    check(ld_world_ref_write(&rebound,refs[0],123),"rebind write");
    check(other[1].ceilingz==123 && sectors[1].ceilingz==INT32_MAX,"identity survives backing replacement");
    check(ld_world_ref_equal(refs[0],ld_sector_ref(1,LD_WORLD_CEILING_Z)),"stable tuple identity");
    check(!ld_world_ref_equal(refs[0],refs[1]),"different field identity");

    ld_world_ref invalid[]={ld_sector_ref(-1,LD_WORLD_FLOOR_Z),ld_sector_ref(3,LD_WORLD_FLOOR_Z),
        ld_sector_ref(0,LD_WORLD_X),ld_wall_ref(-2,LD_WORLD_X),ld_wall_ref(3,LD_WORLD_Y),
        ld_wall_ref(0,LD_WORLD_Z),ld_sprite_ref(3,LD_WORLD_Z),ld_sprite_ref(0,LD_WORLD_FLOOR_Z),
        {99,0,LD_WORLD_X},{LD_WORLD_NULL,1,0},{LD_WORLD_NULL,0,1},
        {LD_WORLD_LEGACY_WALL_TAIL,1,LD_WORLD_X},{LD_WORLD_LEGACY_WALL_TAIL,0,LD_WORLD_Z}};
    for (unsigned i=0;i<sizeof(invalid)/sizeof(invalid[0]);++i) {
        int32_t value=456; uintptr_t address=789;
        struct sectortype before[3]; memcpy(before,sectors,sizeof(before));
        check(!ld_world_ref_valid(&world,invalid[i]),"malformed identity rejected");
        check(!ld_world_ref_read(&world,invalid[i],&value) && value==456,"failed read leaves output alone");
        check(!ld_world_ref_write(&world,invalid[i],123),"failed write rejected");
        check(!memcmp(before,sectors,sizeof(before)),"failed write leaves world alone");
        check(!ld_world_ref_legacy_address(&world,invalid[i],&address) && address==789,"failed projection untouched");
    }
    ld_world_ref null={0,0,0}; int32_t value=123; uintptr_t address=789;
    check(ld_world_ref_valid(NULL,null),"explicit null identity");
    check(!ld_world_ref_read(&world,null,&value) && !ld_world_ref_write(&world,null,1),"null cannot be dereferenced");
    check(ld_world_ref_legacy_address(&world,null,&address) && !address,"null legacy word");
    check(!ld_world_ref_valid(NULL,refs[0]),"missing backing");
    check(!ld_world_ref_read(&world,refs[0],NULL),"missing output");
    check(!ld_world_ref_legacy_address(&world,refs[0],NULL),"missing address output");

    for (unsigned field=LD_WORLD_X;field<=LD_WORLD_Y;++field) {
        uint8_t wire[LD_V5_SECTOR_BYTES], got[LD_V5_SECTOR_BYTES];
        for (unsigned i=0;i<sizeof(wire);++i) wire[i]=(uint8_t)(13*i+7);
        ld_v5_decode_sector(&sectors[2],wire);
        ld_world_ref ref=ld_wall_ref(-1,field); unsigned offset=field==LD_WORLD_X ? 2 : 6;
        check(ld_world_ref_read(&world,ref,&value) && value==ld_v5_read_i32(wire+offset),"legacy wall tail read");
        check(ld_world_ref_legacy_address(&world,ref,&address) && address==(uintptr_t)((uint8_t *)&sectors[2]+offset),"legacy alias address");
        check(ld_world_ref_write(&world,ref,INT32_MIN+17),"legacy wall tail write");
        ld_v5_write_i32(wire+offset,INT32_MIN+17); ld_v5_encode_sector(got,&sectors[2]);
        check(!memcmp(wire,got,sizeof(wire)),"legacy write preserves exact surrounding bytes");
        ld_world_view empty=world; empty.sector_capacity=0;
        check(!ld_world_ref_valid(&empty,ref),"legacy alias requires allocated sector tail");
    }
    printf("world references passed (pointer=%u, long=%u)\n",(unsigned)sizeof(void *),(unsigned)sizeof(long));
    return 0;
}
