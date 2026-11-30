/* Actual production list against the previous pointer implementation. The
 * separately compiled oracle owns test-only pointers; production owns none. */
#include "ld_platform.h"
#include "sector.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int ld_sound_enabled;
extern long oracle_animatecnt, oracle_animategoal[512], oracle_animatevel[512];
extern short oracle_animatesect[512];
extern long *oracle_animateptr[512];
extern int oracle_setanimation(short,long *,long,long);
extern short oracle_getanimationgoal(long *);
extern void oracle_doanimations(long);

typedef struct { int32_t kind,sound,actor,x,y,z,old_floor; } event;
static event events[2048], expected_events[2048];
static unsigned event_count;
static unsigned checks;
static void check(int ok,const char *message)
{ ++checks; if (!ok) { fprintf(stderr,"animation state: %s\n",message); exit(1); } }
void __wrap_stopsound(short sound)
{
    check(event_count<2048,"callback capacity");
    event e={0,sound,0,0,0,0,sector[0].floorz}; events[event_count++]=e;
}
void __wrap_xyzsound(short sound,short actor,long x,long y,long z)
{
    check(event_count<2048,"callback capacity");
    event e={1,sound,actor,x,y,z,sector[0].floorz}; events[event_count++]=e;
}
static ld_world_view world(void)
{ ld_world_view view={sector,MAXSECTORS,wall,MAXWALLS,sprite,MAXSPRITES}; return view; }
static long *pointer(ld_world_ref ref)
{
    uintptr_t address=0; ld_world_view view=world();
    check(ld_world_ref_legacy_address(&view,ref,&address),"oracle target projection");
    return (long *)address;
}
static void compare_list(void)
{
    uint32_t words[512]; unsigned bad=UINT32_MAX;
    unsigned first_wide=512;
    check(ld_animation_validate(&bad),"all active and inactive target identities valid");
    check(animatecnt==oracle_animatecnt,"list count");
    check(!memcmp(animategoal,oracle_animategoal,sizeof(animategoal)),"all goals including inactive");
    check(!memcmp(animatevel,oracle_animatevel,sizeof(animatevel)),"all velocities including inactive");
    check(!memcmp(animatesect,oracle_animatesect,sizeof(animatesect)),"all sectors including inactive");
    for (unsigned i=0;i<512;++i) {
        if (first_wide==512 && (uintptr_t)oracle_animateptr[i]>UINT32_MAX)
            first_wide=i;
        check(pointer(ld_animation_target(i))==oracle_animateptr[i],"target identity projects to old field");
    }
    int legacy=ld_animation_legacy_words(words,&bad);
    check(legacy==(first_wide==512),"legacy observation requires 32-bit addresses");
    check(legacy || bad==first_wide,"legacy observation reports first wide address");
    for (unsigned i=0;i<first_wide;++i)
        check(words[i]==(uintptr_t)oracle_animateptr[i],"legacy pointer word including inactive");
}
static int start(ld_world_ref ref,int32_t goal,int32_t speed)
{
    int actual=setanimation(0,ref,goal,speed);
    check(actual==oracle_setanimation(0,pointer(ref),goal,speed),"registration/retarget return");
    check(getanimationgoal(ref)==oracle_getanimationgoal(pointer(ref)),"lookup return");
    compare_list(); return actual;
}
typedef struct {
    struct sectortype sectors[MAXSECTORS];
    struct walltype walls[MAXWALLS];
    struct spritetype sprites[MAXSPRITES];
    struct player_struct players[17];
} state;
static state before, after;
static void capture(state *out)
{
    memcpy(out->sectors,sector,sizeof(out->sectors)); memcpy(out->walls,wall,sizeof(out->walls));
    memcpy(out->sprites,sprite,sizeof(out->sprites)); memcpy(out->players,ps,sizeof(out->players));
}
static void restore(const state *in)
{
    memcpy(sector,in->sectors,sizeof(in->sectors)); memcpy(wall,in->walls,sizeof(in->walls));
    memcpy(sprite,in->sprites,sizeof(in->sprites)); memcpy(ps,in->players,sizeof(in->players));
}
static void step(int32_t tics)
{
    capture(&before); event_count=0; doanimations(tics); capture(&after);
    unsigned expected_count=event_count; memcpy(expected_events,events,sizeof(events));
    restore(&before); event_count=0; oracle_doanimations(tics);
    check(!memcmp(after.sectors,sector,sizeof(sector)),"sector bytes after step");
    check(!memcmp(after.walls,wall,sizeof(wall)),"wall bytes after step");
    check(!memcmp(after.sprites,sprite,sizeof(sprite)),"sprite bytes after step");
    check(!memcmp(after.players,ps,sizeof(ps)),"player bytes after step");
    check(event_count==expected_count && !memcmp(events,expected_events,event_count*sizeof(event)),
          "callback values/order and pre-write floor value");
    compare_list();
}
static void reset(void)
{
    animatecnt=0; oracle_animatecnt=0; /* Never clear inactive list slots. */
    memset(sector,0,sizeof(sector)); memset(wall,0,sizeof(wall)); memset(sprite,0,sizeof(sprite));
    memset(ps,0,sizeof(ps)); connecthead=0; connectpoint2[0]=1; connectpoint2[1]=2; connectpoint2[2]=-1;
    ps[0].cursectnum=0; ps[0].on_ground=1; ps[1].cursectnum=0; ps[1].on_ground=0;
    ps[2].cursectnum=1; ps[2].on_ground=1; wall[0].x=123; wall[0].y=456;
    compare_list();
}
int main(void)
{
    check(sizeof(long)==4,"legacy arithmetic uses 32-bit long");
    reset();
    ld_world_ref floor=ld_sector_ref(0,LD_WORLD_FLOOR_Z), ceiling=ld_sector_ref(0,LD_WORLD_CEILING_Z);
    check(start(floor,10,6)==0,"first slot"); step(0); step(1); step(1);
    check(sector[0].floorz==10 && ps[0].posz==12,"historical rider overshoot retained");
    check(ps[1].posz==0 && ps[2].posz==0,"airborne and other-sector players excluded");
    check(event_count==2 && events[1].old_floor==6 && events[1].z==6,"stop callback before target write");
    check(!animatecnt && ld_animation_target(0).object==LD_WORLD_SECTOR,"completion retains inactive entry");
    start(floor,-10,6); step(2); check(ps[0].posz==0,"downward rider delta is unclamped");
    reset(); start(floor,100,1); start(ceiling,-100,2);
    check(start(floor,2,3)==1,"retarget returns last slot rather than matched slot");
    step(1); check(animatecnt==1 && ld_world_ref_equal(ld_animation_target(0),ceiling),"reverse step and last-slot compaction");
    check(ld_world_ref_equal(ld_animation_target(1),ceiling),"old last slot retained");
    reset(); start(ld_wall_ref(-1,LD_WORLD_X),31,7); start(ld_wall_ref(-1,LD_WORLD_Y),-27,5);
    step(2); step(9);
    reset();
    for (unsigned i=0;i<511;++i) check(start(ld_wall_ref((int32_t)i,LD_WORLD_X),1000,1)==(int)i,"capacity setup");
    check(start(ld_wall_ref(0,LD_WORLD_X),3,1)==-1,"capacity guard precedes retarget lookup");
    check(animatecnt==511,"original capacity remains 511"); step(1001);
    reset();
    uint32_t random=0x1248abcd;
    for (unsigned i=0;i<2000;++i) {
        random=random*1664525u+1013904223u;
        unsigned index=(random>>16)%32;
        ld_world_ref ref;
        switch (random%5) {
        case 0: ref=ld_sector_ref((int32_t)index,LD_WORLD_FLOOR_Z); break;
        case 1: ref=ld_sector_ref((int32_t)index,LD_WORLD_CEILING_Z); break;
        case 2: ref=ld_wall_ref((int32_t)index,LD_WORLD_X); break;
        case 3: ref=ld_wall_ref((int32_t)index,LD_WORLD_Y); break;
        default: ref=ld_sprite_ref((int32_t)index,LD_WORLD_Z); break;
        }
        start(ref,(int32_t)((random>>8)%2001)-1000,(int32_t)((random>>24)%25)-3);
        if (i%3==0) step((int32_t)((random>>12)%7));
        if (i%101==0) reset();
    }
    reset();
    check(setanimation(0,ld_sector_ref(MAXSECTORS,LD_WORLD_FLOOR_Z),1,1)==-1,"invalid target rejected");
    ld_world_ref null={0,0,0}; check(setanimation(0,null,1,1)==-1,"null target rejected");
    compare_list();
    check(start(ld_sector_ref(MAXSECTORS-1,LD_WORLD_FLOOR_Z),5,1)==0,"allocated inactive records remain valid");
    unsigned bad=0; animatecnt=513;
    check(!ld_animation_validate(&bad) && bad==UINT32_MAX,"invalid count observer rejects");
    check(getanimationgoal(floor)==-1 && setanimation(0,floor,1,1)==-1,"invalid count API rejects");
    animatecnt=-1; check(setanimation(0,floor,1,1)==-1,"negative count rejects");
    check(ld_animation_target(512).object==UINT32_MAX,"out of range observation rejects");
    puts("animation state passed: previous pointer algorithm, world/player bytes, callbacks, inactive slots, malformed boundaries");
    printf("%u assertions\n",checks); return 0;
}
