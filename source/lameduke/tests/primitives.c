/* Standalone Windows check for the portable replacements. */
#include "pragmas.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

char gotpic[4096 >> 3];
intptr_t asm1, asm2, asm3, asm4;
void ld_mouse_read(short *x,short *y,short *buttons) { *x=0; *y=0; *buttons=0; }
int ld_save_screenshot(const char *path) { (void)path; return 0; }

static void fail(const char *what, int index, long actual, long expected)
{
    fprintf(stderr,"%s[%d]: got %ld expected %ld\n",what,index,actual,expected);
    exit(1);
}
static void check(const char *what,int index,long actual,long expected)
{ if(actual!=expected) fail(what,index,actual,expected); }

static void set_gc(unsigned index,unsigned value)
{ koutp(0x3ce,index); koutp(0x3cf,value); }

static int32_t asm_mulscale(int32_t a,int32_t b,unsigned shift)
{
    int32_t result;
    __asm__ volatile("movl %1, %%eax\n\timull %2\n\tshrdl %%cl, %%edx, %%eax"
        : "=&a"(result) : "rm"(a), "rm"(b), "c"(shift&31u) : "edx", "cc");
    return result;
}

static int32_t asm_divscale(int32_t a,int32_t b,unsigned shift)
{
    int32_t result;
    __asm__ volatile("movl %1, %%eax\n\tmovl %%eax, %%edx\n\tsarl $31, %%edx\n"
        "shldl %%cl, %%eax, %%edx\n\tsall %%cl, %%eax\n\tidivl %2"
        : "=&a"(result) : "rm"(a), "rm"(b), "c"(shift&31u) : "edx", "cc");
    return result;
}

static void arithmetic(void)
{
    static const int32_t values[] = {0,1,-1,INT32_MIN,INT32_MAX,0x12345678,-123456789};
    static const unsigned shifts[] = {0,1,2,6,14,16,24,31};
    for(unsigned i=0;i<sizeof(values)/sizeof(values[0]);++i)
        for(unsigned j=0;j<sizeof(values)/sizeof(values[0]);++j)
            for(unsigned k=0;k<sizeof(shifts)/sizeof(shifts[0]);++k) {
                int32_t expected=asm_mulscale(values[i],values[j],shifts[k]);
                check("mulscale",(int)(i*100+j*10+k),mulscale(values[i],values[j],shifts[k]),expected);
            }
    check("fixed mulscale32",0,mulscale32(INT32_MIN,INT32_MIN),0x40000000L);
    check("dynamic count mask",0,mulscale(0x12345678,0x10203040,32),
          asm_mulscale(0x12345678,0x10203040,0));
    for(unsigned s=0;s<32;s++) {
        int32_t a=(s&1)?-1234567:1234567, b=(s&2)?-INT32_MAX:INT32_MAX;
        check("divscale",(int)s,divscale(a,b,s),asm_divscale(a,b,s));
    }
    check("doublemulscale sum",0,doublemulscale32(INT32_MAX,INT32_MAX,INT32_MAX,INT32_MAX),2147483646L);
    check("scale idiv",0,scale(-7,3,2),-10);
    check("IDIV overflow predicate scale",0,
          ld_idiv32_overflows((int64_t)INT32_MAX*INT32_MAX,1),1);
    check("IDIV overflow predicate divscale",0,
          ld_idiv32_overflows((int64_t)INT32_MAX*2,1),1);
    check("IDIV valid edge predicate",0,
          ld_idiv32_overflows((int64_t)INT32_MIN,1),0);
    check("klabs wrap",0,klabs(INT32_MIN),INT32_MIN);
    check("ksgn negative",0,ksgn(INT32_MIN),-1);
    check("unsigned minimum",0,umin(-1,1),1);
    check("unsigned maximum",0,umax(-1,1),-1);
}

static void raster(void)
{
    unsigned char tile[16], palette[512], screen[64], trans[65536];
    long vplc4[4], vinc4[4];
    intptr_t buf4[4], pal4[4];

    /* The four planes are independent and use VGA's MSB-first bit order. */
    set_gc(1,15); set_gc(8,255);
    setcolor16(0x0a); drawpixel16(0); drawpixel16(7); drawpixel16(8);
    check("planar first pixel",0,ld_planar_pixel(0),0x0a);
    check("planar last bit",0,ld_planar_pixel(7),0x0a);
    check("planar next byte",0,ld_planar_pixel(8),0x0a);
    setcolor16(0x05); drawpixel16(0);
    check("planar overwrite",0,ld_planar_pixel(0),0x05);

    /* Absolute A0000 aperture addresses, map latches, and byte bitmasks. */
    const unsigned base=(3000u<<3);
    set_gc(8,255); setcolor16(3); drawpixel16(base); drawpixel16(base+80u*8u);
    setcolor16(5); drawpixel16(base+1); drawpixel16(base+80u*8u+1);
    set_gc(8,0x80); setcolor16(8); vlin16(0xA0000L+3000,2);
    check("vlin16 absolute address first",0,ld_planar_pixel(base),8);
    check("vlin16 absolute address second",1,ld_planar_pixel(base+80u*8u),8);
    check("vlin16 bitmask preserves neighbor",0,ld_planar_pixel(base+1),5);
    check("vlin16 second row preserves neighbor",1,ld_planar_pixel(base+80u*8u+1),5);

    /* `mov eax,ecx` in vlin16first overwrites the sampled AL after loading latches. */
    set_gc(1,0); set_gc(8,255);
    vlin16first(0xA0000L+4000,1);
    check("vlin16first count byte",0,ld_planar_pixel(4000u*8u+7u),15);
    set_gc(1,15);

    for(unsigned i=0;i<16;i++) tile[i]=(unsigned char)i;
    for(unsigned i=0;i<512;i++) palette[i]=(unsigned char)((i>>8)*40u+(i&255u)+10u);
    for(unsigned i=0;i<65536;i++) trans[i]=(unsigned char)((i>>8)^(i&255));

    sethlinesizes(2,2,(intptr_t)tile); setpalookupaddress((intptr_t)palette);
    asm1=1L<<30; asm2=0; asm3=4;
    hlineasm64(0,0,0,0,0,(intptr_t)screen);
    check("hline tex column 0",0,screen[0],10);
    check("hline tex column 1",1,screen[1],14);
    check("hline tex column 2",2,screen[2],18);
    check("hline tex column 3",3,screen[3],22);
    memset(screen,0,sizeof screen); asm3=4; hlineasm64(0,0,1,0,0,(intptr_t)screen);
    check("hline shade row",0,screen[0],50);

    memset(screen,0,sizeof screen); msethlineshift(2,2);
    asm1=1L<<30; asm2=0; asm3=(intptr_t)palette;
    mhline((intptr_t)tile,0,3L<<16,0,0,(intptr_t)screen);
    check("masked hline column 0",0,screen[0],10);
    check("masked hline column 1",1,screen[1],14);
    check("masked hline column 2",2,screen[2],18);
    check("masked hline column 3",3,screen[3],22);
    memset(screen,0,sizeof screen); asm1=1L<<30;
    mhline((intptr_t)tile,(long)0xc0000000u,3L<<16,0,0,(intptr_t)screen);
    check("masked negative x start",0,screen[0],22);
    check("masked negative x wrap",1,screen[1],10);
    memset(screen,0,sizeof screen); asm1=0; asm2=1L<<30;
    mhline((intptr_t)tile,0,3L<<16,0,(long)0xc0000000u,(intptr_t)screen);
    check("masked negative y start",0,screen[0],13);
    check("masked negative y wrap",1,screen[1],10);

    memset(screen,0,sizeof screen); setvlinebpl(4);
    check("vline final coordinate",0,vlineasm1(1L<<30,(intptr_t)palette,(2<<8)+30,0,(intptr_t)tile,(intptr_t)screen),3L<<30);
    check("vline row 0",0,screen[0],10);
    check("vline row 1",1,screen[4],11);
    check("vline row 2",2,screen[8],12);
    memset(screen,0,sizeof screen);
    vlineasm1(-(1L<<30),(intptr_t)palette,(2<<8)+30,3L<<30,(intptr_t)tile,(intptr_t)screen);
    check("vline negative row 0",0,screen[0],13);
    check("vline negative row 1",1,screen[4],12);
    for(unsigned i=0;i<4;i++) { vplc4[i]=i<<30; vinc4[i]=1u<<30; buf4[i]=(intptr_t)tile; pal4[i]=(intptr_t)palette; }
    memset(screen,0,sizeof screen);
    intptr_t end = vlineasm4(vplc4,vinc4,(2<<8)+30,buf4,pal4,(intptr_t)screen);
    if (end != (intptr_t)(screen+12) || asm2 != (intptr_t)vplc4)
        fail("vline4 preserves full destination and coordinate addresses",0,0,1);
    check("vline4 first column",0,screen[0],10);
    check("vline4 fourth column",1,screen[3],13);
    check("vline4 second row",2,screen[4],11);
    check("vline4 updates coordinate lane 0",3,vplc4[0],3u<<30);
    check("vline4 updates coordinate lane 3",4,vplc4[3],6u<<30);

    tile[0]=255; tile[1]=7; tile[2]=255;
    memset(screen,99,sizeof screen); asm1=0; asm2=1L<<30; asm3=(intptr_t)palette;
    mvlineasm1(1L<<30,(intptr_t)palette,(2<<8)+30,0,(intptr_t)tile,(intptr_t)screen);
    check("masked transparent first",0,screen[0],99);
    check("masked opaque",1,screen[4],17);
    check("masked transparent last",2,screen[8],99);

    fixtransluscence((intptr_t)trans); tile[0]=1; memset(screen,2,sizeof screen);
    tvlineasm1(1L<<30,(intptr_t)palette,0,0,(intptr_t)tile,(intptr_t)screen);
    check("translucent lookup",0,screen[0],(11^2));

    memset(screen,99,sizeof screen); tile[0]=3; tile[1]=255; tile[2]=5;
    asm1=4; asm2=0; asm3=0; asm4=4;
    spritevline(1L<<16,0,2,0,(intptr_t)tile,(intptr_t)screen);
    check("sprite line first",0,screen[0],3);
    check("sprite line transparent",1,screen[4],99);
    check("sprite line advances through transparent",2,screen[8],5);
    setgotpic(17);
    check("gotpic bit",0,(unsigned char)gotpic[2]&2,2);
}

static void memory_primitives(void)
{
    unsigned char bytes[16]={0}, overlap[8]={1,2,3,4,5,6,7,8};
    uint32_t dwords[5]={1,2,3,4,5};
    clearbufbyte((intptr_t)bytes,7,0x11223344L);
    check("clear byte 0",0,bytes[0],0x44);
    check("clear byte 1",1,bytes[1],0x44);
    check("clear word tail",2,bytes[2],0x33);
    check("clear dword byte",3,bytes[3],0x44);
    check("clear dword high byte",6,bytes[6],0x11);
    copybuf((intptr_t)dwords,(intptr_t)(dwords+1),3);
    check("rep movsd forward overlap",0,dwords[1],1);
    check("rep movsd propagated overlap",1,dwords[3],1);
    overlap[0]=1; overlap[1]=2; overlap[2]=3; overlap[3]=4;
    copybufbyte((intptr_t)overlap,(intptr_t)(overlap+1),3);
    check("rep movsb forward overlap",0,overlap[3],1);
}

int main(int argc,char **argv)
{
    if(argc==2) {
        SetErrorMode(SEM_FAILCRITICALERRORS|SEM_NOGPFAULTERRORBOX);
        if(strcmp(argv[1],"--trap-scale-overflow")==0)
            (void)scale(INT32_MAX,INT32_MAX,1);
        else if(strcmp(argv[1],"--trap-divscale-overflow")==0)
            (void)divscale(INT32_MAX,1,1);
        else return 2;
        return 0; /* Reaching this point means the IDIV overflow was missed. */
    }
    arithmetic(); raster(); memory_primitives();
    puts("LameDuke primitive checks passed");
    return 0;
}
