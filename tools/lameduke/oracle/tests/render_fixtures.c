/* Scripted render states. Linked only by tools/lameduke/render_coverage.py.
 * No historical operation is replaced. Each case exports pre/post LDC0001,
 * a raw classic framebuffer and a palette-bearing PPM through the host.
 */
#include "ld_platform.h"
#include "../engine/build.h"
#include "records.h"
#include "game.h"
#include "ld_actor_state.h"
#include "ld_con_ref.h"
#include "ld_game.h"
#include "ld_runtime.h"
#include "ld_validation.h"
#include "ld_host.h"
#ifdef LD_FIXTURE_RENDER_EFFECTS
#include "ld_render_effects.h"
#endif
#ifdef LD_RENDER_COUNTERS
#include "render_counter.h"
#endif

int ld_sound_enabled;
extern struct player_struct ps[17];
extern struct user_defs ud;
extern struct animwalltype animwall[256];
extern short numanimwalls, camsprite;
extern intptr_t frameplace;
extern char palette[768];
extern short user_quote_time;
extern struct sound_voice sound_voices[39];
extern void animatewalls(void), animatecamsprite(short), animatesprites(short);
extern void displayrooms(short), draw_water_distortion(void), draw_pause_sign(void);
extern void operatefta(short), displayweapon(short), render_camera_tile(long,long,long,short,short,short);
extern void spawn(long,short), vscrn(short);
extern void ld_audio_shutdown(void);
extern unsigned char animateknuckles(short,short);
extern void TestCallBack(long);

static const char *profile, *demo;
static void check(int good, const char *why) {
    if(!good) { fprintf(stderr,"render fixture: %s\n",why); exit(2); }
}
static void path(char *out,const char *label,const char *suffix) {
    snprintf(out,4096,"%s/%s.%s",profile,label,suffix);
}
static void state(const char *label) {
    char file[4096]; const uint8_t input[8]={0,0,0,4,0,0,0,0};
    path(file,label,"ldc");
    check(ldv_open(NULL,file,NULL,demo),"open canonical snapshot");
    check(ldv_step(0,input),"export canonical snapshot");
    check(ldv_close(),"close canonical snapshot");
    path(file,label,"gotpic");
    FILE *feed=fopen(file,"wb"); check(feed!=NULL,"open tile feed");
    check(fwrite(gotpic,1,512,feed)==512,"write tile feed"); check(!fclose(feed),"close tile feed");
}
static void pixels(const char *label) {
    char file[4096]; path(file,label,"idx");
    FILE *f=fopen(file,"wb"); check(f!=NULL,"open framebuffer");
    check(fwrite((void *)frameplace,1,64000,f)==64000,"write framebuffer");
    check(!fclose(f),"close framebuffer");
    path(file,label,"pal6"); f=fopen(file,"wb"); check(f!=NULL,"open base palette");
    check(fwrite(palette,1,768,f)==768,"write base palette"); check(!fclose(f),"close base palette");
    ld_video_present((const unsigned char *)frameplace);
    path(file,label,"ppm"); check(!ld_save_screenshot(file),"write palette screenshot");
}
static short add(short tile) {
    short i=insertsprite(0,0); check(i>=0,"allocate sprite");
    sprite[i].x=1024; sprite[i].y=0; sprite[i].z=-4096;
    sprite[i].picnum=tile; sprite[i].xrepeat=sprite[i].yrepeat=32;
    sprite[i].owner=-1; sprite[i].extra=100; sprite[i].sectnum=0;
    spawn(-1,i);
    sprite[i].xrepeat=sprite[i].yrepeat=32;
    return i;
}
static void visible(short i) {
    spritesortcnt=1; thesprite[0]=i; spritepicnum[0]=sprite[i].picnum;
#ifdef LD_FIXTURE_RENDER_EFFECTS
    /* The synthetic candidate replaces traversal's first sprite. Retain the
     * historical palette slot and seed the new per-view flag copy from the
     * same world flags the old drawmasks consumed. */
    ld_render_sprites view=ld_render_current_sprites();
    view.flags[0]=sprite[i].cstat;
#endif
}
static void before(const char *label) {
    char name[160]; snprintf(name,sizeof name,"%s-pre",label); state(name);
}
static void after(const char *label) {
    char name[160]; snprintf(name,sizeof name,"%s-post",label); state(name); pixels(label);
}
static void rotations(void) {
    const int counts[]={-5,0,1,2,3,5,7,8};
    short i=add(2010);
    const int32_t *action=ld_actor_script_span(i,4,5);
    check(action!=NULL,"fixture CON action reference");
    /* Change the scalar action operand, preserving compiler provenance. */
    unsigned word=(unsigned)(action-script)+2;
    for(unsigned n=0;n<sizeof counts/sizeof counts[0];n++)
        for(unsigned angle=0;angle<2048;angle+=128) {
            char label[80]; snprintf(label,sizeof label,"rotation-%d-%u",counts[n],angle);
            script[word]=counts[n]; sprite[i].ang=angle;
            drawrooms(ps[0].posx,ps[0].posy,ps[0].posz,0,100,0); visible(i);
            before(label); animatesprites(0); drawmasks(); after(label);
        }
}
static void special_sprites(void) {
    const short tiles[]={1165,1280,263,264,930,931,283};
    for(unsigned n=0;n<sizeof tiles/sizeof tiles[0];n++) {
        short i=add(tiles[n]);
        for(int tick=0;tick<4;tick++) for(int angle=0;angle<2048;angle+=256) {
            char label[80]; snprintf(label,sizeof label,"sprite-%d-%d-%d",tiles[n],tick,angle);
            LD_ACTOR_SCALAR(hittype[i][0])=tick;
            LD_ACTOR_SCALAR(hittype[i][1])=tick&1;
            LD_ACTOR_SCALAR(hittype[i][4])=tiles[n]==283?0:tick&1;
            if(tiles[n]==283) {
                sector[0].floorpal=tick<2?2:0;
                sprite[i].owner=tick&1?ps[0].i:-1; sprite[i].yvel=0;
            }
            sprite[i].ang=angle; sprite[i].zvel=tick&1?-1:0;
            drawrooms(ps[0].posx,ps[0].posy,ps[0].posz,0,100,0); visible(i);
            before(label); animatesprites(0); drawmasks(); after(label);
        }
    }
}
static void cameras(void) {
    short camera=add(1), screen=add(1408);
    sprite[camera].x=0; sprite[camera].z=ps[0].posz;
    ud.camerasprite=camera;
    const short horizons[]={-32768,-1,0,100,199,200,32767};
    camsprite=-1;
    for(unsigned j=0;j<sizeof horizons/sizeof horizons[0];j++) {
        char label[80]; snprintf(label,sizeof label,"camera-clamp-%d",horizons[j]);
        sprite[camera].yvel=horizons[j];
        before(label); displayrooms(0); after(label);
        check(sprite[camera].yvel==(horizons[j]<0?0:horizons[j]>199?199:horizons[j]),"historical clamp");
    }
    ud.camerasprite=-1; camsprite=screen;
    for(int counter=10;counter<=12;counter++) for(int owned=0;owned<3;owned++) for(int distant=0;distant<2;distant++) {
        char label[80]; snprintf(label,sizeof label,"camera-counter-%d-owner-%d-far-%d",counter,owned,distant);
        LD_ACTOR_SCALAR(hittype[screen][0])=counter;
        sprite[screen].owner=owned==0?-1:camera;
        ps[0].newowner=owned==2?camera:-1;
        sprite[screen].x=sprite[ps[0].i].x+(distant?4096:0); sprite[screen].y=sprite[ps[0].i].y;
        before(label); animatecamsprite(0); after(label);
    }
}
static void walls(void) {
    const short tiles[]={819,820,821,822,823,824,825,826,860,861,862,863,864,865,866,867,761,762,763,764,765,766,767};
    numanimwalls=1; animwall[0].wallnum=0;
    for(unsigned n=0;n<sizeof tiles/sizeof tiles[0];n++) {
        char label[80]; snprintf(label,sizeof label,"wall-%d",tiles[n]);
        wall[0].picnum=tiles[n]; animwall[0].tag=764;
        before(label); animatewalls(); after(label);
    }
    wall[0].picnum=0;
    for(int active=0;active<2;active++) for(int frame=0;frame<3;frame++) {
        char label[80]; snprintf(label,sizeof label,"forcefield-%d-%d",active,frame);
        wall[0].overpicnum=1184+frame; wall[0].cstat=active?254:0;
        animwall[0].tag=32760;
        before(label); animatewalls(); after(label);
    }
    wall[0].overpicnum=1184; wall[0].cstat=254; animwall[0].tag=INT32_MAX-63;
    before("forcefield-tag-wrap"); animatewalls(); after("forcefield-tag-wrap");
}
static void mirrors(void) {
    short shell=add(1165); (void)shell;
    numanimwalls=2;
    for(int n=0;n<2;n++) {
        animwall[n].wallnum=n; wall[n].picnum=570; wall[n].nextsector1=0; wall[n].cstat=32;
    }
    loadtile(570); gotpic[570>>3]|=4;
#ifdef LD_FIXTURE_RENDER_EFFECTS
    ld_render_mark_logical_art(570);
#endif
    before("two-mirrors"); displayrooms(0); after("two-mirrors");
}
static void heightmap(void) {
    /* Avoid exact axis/grid alignment: grouvline leaves an increment
     * uninitialized when its corresponding ray component is zero. */
    ps[0].ang=173; ps[0].posx=73; ps[0].posy=151;
    sector[0].floorstat|=2;
    /* TILE 3990 is supplied as a 64x64 height tile by the fixture ART overlay. */
    sector[0].floorheinum=3990; loadtile(3990);
    before("heightmap"); displayrooms(0); after("heightmap");
}
static void marker(void) {
    /* The fixture models the original row-99, cross-column compositor. */
    extern int ld_water_original;
    ld_water_original = 1;
    unsigned char *fb=(unsigned char *)frameplace;
    const unsigned lengths[]={0,1,63,64,80,98};
    for(unsigned n=0;n<sizeof lengths/sizeof lengths[0];n++) {
        char label[80]; snprintf(label,sizeof label,"marker-%u",lengths[n]);
        /* Row 101 starts sampling at 100; 98 loads end at row 3. No padding,
         * skipped load or behavior correction: every original read is valid. */
        memset(fb,17,64000);
        for(unsigned y=101;y<101+lengths[n];y++) fb[y*320+40]=255;
        before(label); draw_water_distortion(); after(label);
    }
    memset(fb,17,64000);
    for(unsigned y=100;y<200;y++) fb[y*320+40]=255;
    before("marker-100-row100"); draw_water_distortion(); after("marker-100-row100");
    memset(fb,17,64000);
    /* Cross-column continuity: x=0 ends in a marker, x=1 starts in one.
     * Source remains within the preceding column's valid rows. */
    for(unsigned y=180;y<200;y++) fb[y*320]=255;
    for(unsigned y=99;y<119;y++) fb[y*320+1]=255;
    before("marker-cross-column"); draw_water_distortion(); after("marker-cross-column");
}
static void ui(void) {
    extern ld_quote_source user_quote_source;
    user_quote_time=2; ps[0].ftq=0; ps[0].fta[0]=2;
    for(int n=0;n<3;n++) { char label[32]; snprintf(label,sizeof label,"quote-%d",n);
        user_quote_source=n?LD_QUOTE_TYPED_MESSAGE:LD_QUOTE_NONE; ps[0].screen_size=n?0:-1;
        before(label); operatefta(0); after(label); }
    before("pulse"); next_text_shade(); after("pulse");
    const short pauses[]={1,7843,7844,8192};
    for(unsigned n=0;n<4;n++) { char label[32]; snprintf(label,sizeof label,"pause-%d",pauses[n]);
        ud.gamepaused=pauses[n]; before(label); draw_pause_sign(); after(label); }
}
static void audio_visibility(void) {
    /* Requests still execute with the device disabled. Allocation and real
     * completion timing require a separate enabled-audio oracle. */
    ps[0].knuckle_incs=5;
    before("knuckle-request-7"); animateknuckles(0,0); after("knuckle-request-7");
    ps[0].knuckle_incs=0; ps[0].weapon_pos=6; ps[0].last_weapon=-1;
    ps[0].current_weapon=191; /* SHOTSPARK1, player.c's historical pistol ID. */
    const short stages[]={10,13};
    for(unsigned n=0;n<2;n++) { char label[80]; snprintf(label,sizeof label,"pistol-request-%d",stages[n]);
        ps[0].kickback_pic=stages[n]; before(label); displayweapon(0); after(label); }
    ps[0].current_weapon=389; /* BULLET */ ps[0].kickback_pic=5;
    before("bullet-visibility"); displayweapon(0); after("bullet-visibility");
    for(unsigned n=0;n<2;n++) { char label[80]; snprintf(label,sizeof label,"completion-%u",n);
        sound_voices[32].num=n; before(label); TestCallBack(32); after(label); }
}
static void feeds(void) {
    add(263);
    automapping=0; before("automap-off"); displayrooms(0); after("automap-off");
    automapping=1; before("automap-on"); displayrooms(0); after("automap-on");
    numanimwalls=0;
    /* A feed without residency must not allocate RNG. Then exercise drops,
     * removal and frame progression with the real resident tile. */
    intptr_t old=waloff[49]; waloff[49]=-1; gotpic[49>>3]|=2;
    before("lava-no-resident"); animatewalls(); after("lava-no-resident"); waloff[49]=old;
    loadtile(49);
    for(int n=0;n<16;n++) { char label[80]; snprintf(label,sizeof label,"lava-%d",n);
        gotpic[49>>3]|=2; before(label); animatewalls(); after(label); }
}
int main(int argc,char **argv) {
    check(argc==5,"usage: render-fixtures assets profile snapshot.dmo case");
    profile=argv[2]; demo=argv[3];
    ld_runtime_init(); check(!ld_platform_init(argv[1],profile,1),"paths");
    check(!ld_game_init(),"game init"); ud.debug=1; ld_timer_stop();
    ld_game_start_demo(0,0,1,2); ps[0].dimensionmode=3; vscrn(0);
#ifdef LD_RENDER_COUNTERS
    rc_render(1);
#endif
    if(!strcmp(argv[4],"rotations")) rotations();
    else if(!strcmp(argv[4],"sprites")) special_sprites();
    else if(!strcmp(argv[4],"cameras")) cameras();
    else if(!strcmp(argv[4],"walls")) walls();
    else if(!strcmp(argv[4],"mirrors")) mirrors();
    else if(!strcmp(argv[4],"heightmap")) heightmap();
    else if(!strcmp(argv[4],"marker")) marker();
    else if(!strcmp(argv[4],"ui")) ui();
    else if(!strcmp(argv[4],"audio")) audio_visibility();
    else if(!strcmp(argv[4],"feeds")) feeds();
    else check(0,"unknown case");
    ld_audio_shutdown(); ld_platform_shutdown(); ld_runtime_shutdown();
    return 0;
}
