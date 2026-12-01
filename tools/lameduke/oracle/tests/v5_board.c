/* Real production loader/saver and real historical sprite lists/updatesector. */
#include "ld_platform.h"
#include "ld_runtime.h"
#include "build.h"

extern int loadboard(char *, int32_t *, int32_t *, int32_t *, short *, short *);
extern int saveboard(char *, long *, long *, long *, short *, short *);
int ld_sound_enabled;

static const char *maps[] = {"L1","L2","L3","L4","L5","L6","L7","L8",
    "M1","M2","M3","M4","M5","M6","M7","N1","N2","N3","N4","N5","N6","N7","N8",
    "O1","O2","O3","O4","WAR1","WAR2"};
static struct sectortype saved_sectors[MAXSECTORS];
static struct walltype saved_walls[MAXWALLS];
static struct spritetype saved_sprites[MAXSPRITES], sorted_sprites[MAXSPRITES];
static struct extratype saved_extras[MAXEXTRAS];
static void check(int condition, const char *message)
{
    if (!condition) { fprintf(stderr,"v5 board: %s\n",message); exit(1); }
}
static int compare_sprite(const void *a, const void *b) { return memcmp(a,b,sizeof(struct spritetype)); }
static unsigned collect(struct spritetype *values)
{
    unsigned count=0;
    for (int status=0; status<MAXSTATUS; ++status)
        for (int i=headspritestat[status]; i!=-1; i=nextspritestat[i]) {
            check(i>=0 && i<MAXSPRITES && count<MAXSPRITES,"valid finite status lists");
            values[count++]=sprite[i];
        }
    qsort(values,count,sizeof(*values),compare_sprite);
    return count;
}
static void write_fixture(const uint8_t *bytes, unsigned count)
{
    FILE *f=ld_fopen("invalid-v5.map","wb");
    check(f && fwrite(bytes,1,count,f)==count,"write malformed fixture");
    check(fclose(f)==0,"close fixture");
}
int main(int argc, char **argv)
{
    check(argc==3,"assets and writable test directory required");
    ld_runtime_init();
    check(ld_platform_init(argv[1],argv[2],1)==0,"platform setup");
    for (unsigned n=0; n<sizeof(maps)/sizeof(*maps); ++n) {
        char input[32],output[64];
        snprintf(input,sizeof(input),"%s.MAP",maps[n]);
        snprintf(output,sizeof(output),"roundtrip-%s.MAP",maps[n]);
        int32_t x,y,z; short angle,sect;
        check(loadboard(input,&x,&y,&z,&angle,&sect)==0,input);
        short sectors=numsectors,walls=numwalls,extras=numextras;
        memcpy(saved_sectors,sector,sizeof(saved_sectors));
        memcpy(saved_walls,wall,sizeof(saved_walls));
        memcpy(saved_extras,extra,sizeof(saved_extras));
        unsigned sprites=collect(saved_sprites);
        long save_x=x, save_y=y, save_z=z;
        check(saveboard(output,&save_x,&save_y,&save_z,&angle,&sect)==0,"save original world");
        int32_t ax,ay,az; short aa,as;
        /* Explicit read of the test's output overlay; source assets stay read-only. */
        char path[4096]; snprintf(path,sizeof(path),"%s/%s",argv[2],output);
        check(loadboard(path,&ax,&ay,&az,&aa,&as)==0,"reload saved world");
        check(ax==x && ay==y && az==z && aa==angle && as==sect,"start position");
        check(numsectors==sectors && numwalls==walls && numextras==extras,"world counts");
        check(!memcmp(sector,saved_sectors,sectors*sizeof(*sector)),"all sector bytes");
        check(!memcmp(wall,saved_walls,walls*sizeof(*wall)),"all wall bytes and both neighbors");
        check(!memcmp(extra,saved_extras,extras*sizeof(*extra)),"all extra bytes");
        check(collect(sorted_sprites)==sprites && !memcmp(saved_sprites,sorted_sprites,sprites*sizeof(*sprite)),
              "all sprite records (historical save orders by status)");
    }
    uint8_t bad[66]={5};
    int32_t x,y,z; short a,s;
    char bad_path[4096]; snprintf(bad_path,sizeof(bad_path),"%s/invalid-v5.map",argv[2]);
    for (unsigned length=0; length<26; ++length) {
        write_fixture(bad,length);
        check(loadboard(bad_path,&x,&y,&z,&a,&s)==-1,"truncated file rejection");
    }
    bad[20]=0xff; bad[21]=0xff;
    write_fixture(bad,sizeof(bad));
    check(loadboard(bad_path,&x,&y,&z,&a,&s)==-1,"oversized sector count rejection");
    bad[20]=bad[21]=0; bad[22]=0xff; bad[23]=0xff;
    write_fixture(bad,sizeof(bad));
    check(loadboard(bad_path,&x,&y,&z,&a,&s)==-1,"oversized wall count rejection");
    bad[22]=bad[23]=0; bad[24]=0xff; bad[25]=0xff;
    write_fixture(bad,sizeof(bad));
    check(loadboard(bad_path,&x,&y,&z,&a,&s)==-1,"oversized sprite count rejection");
    bad[24]=bad[25]=0; bad[26]=bad[27]=0xff;
    write_fixture(bad,28);
    check(loadboard(bad_path,&x,&y,&z,&a,&s)==-1,"oversized extra count rejection");
    memset(bad,0,sizeof(bad)); bad[0]=5; bad[20]=1;
    write_fixture(bad,30);
    check(loadboard(bad_path,&x,&y,&z,&a,&s)==-1,"truncated sector record rejection");
    memset(bad,0,sizeof(bad)); bad[0]=5; bad[24]=1; bad[54]=0xfe; bad[55]=0xff;
    write_fixture(bad,sizeof(bad));
    check(loadboard(bad_path,&x,&y,&z,&a,&s)==-1,"invalid negative sector head rejection");
    bad[54]=bad[55]=0; bad[56]=0xff; bad[57]=0xff;
    write_fixture(bad,sizeof(bad));
    check(loadboard(bad_path,&x,&y,&z,&a,&s)==-1,"invalid negative status head rejection");
    bad[0]=4;
    write_fixture(bad,sizeof(bad));
    /* More opens than the CRT descriptor table: failed version probes must close. */
    for (unsigned i=0; i<3000; ++i)
        check(loadboard(bad_path,&x,&y,&z,&a,&s)==-1,"wrong version rejection");
    FILE *f=ld_fopen("descriptor-proof.tmp","wb");
    check(f!=NULL,"invalid maps leaked file descriptors"); fclose(f);
    ld_platform_shutdown(); ld_runtime_shutdown();
    puts("v5 production I/O passed: 29 complete worlds, truncation/count rejection and descriptor ownership");
    return 0;
}
