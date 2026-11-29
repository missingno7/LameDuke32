/* Portable C replacement for the original 32-bit Watcom/MASM primitives.
   This build intentionally targets Win32 so `long` and pointers remain 32 bit. */
#include "pragmas.h"
#include <string.h>

static unsigned char ld_vga_memory[0x40000];
static unsigned char ld_vga_ports[65536];
static unsigned char ld_vga_pixel = 15;
static unsigned char ld_vga_seq_index, ld_vga_gc_index;
static unsigned char ld_vga_mapmask = 15, ld_vga_readmap;
static unsigned char ld_vga_gc[9], ld_vga_latch[4];
static uint32_t ld_hlogx, ld_hlogy, ld_hchainlogx, ld_hchainlogy;
static uint32_t ld_hbuf, ld_hchainbuf;
static uint32_t ld_vstride = 320, ld_vshift = 26, ld_transluc;
static uint32_t ld_mlogx = 26, ld_mlogy = 6, ld_tlogx = 26, ld_tlogy = 6;
static uint32_t ld_palette1, ld_palette2;
extern char gotpic[];

static unsigned char *ld_address(long address, size_t size)
{
    uint32_t a = ld_u32(address);
    if (a >= 0xA0000u && a + size <= 0xB0000u)
        return &ld_vga_memory[(uint32_t)ld_vga_readmap * 0x10000u + a - 0xA0000u];
    return (unsigned char *)(uintptr_t)a;
}

static int ld_vga_offset(uint32_t address, uint32_t *offset)
{
    if(address>=0xA0000u && address<0xB0000u) {
        *offset=address-0xA0000u;
        return 1;
    }
    return 0;
}

static unsigned char ld_vga_read_byte(uint32_t address)
{
    uint32_t offset;
    if(ld_vga_offset(address,&offset)) {
        for(uint32_t plane=0;plane<4;plane++)
            ld_vga_latch[plane]=ld_vga_memory[plane*0x10000u+offset];
        return ld_vga_latch[ld_vga_readmap&3u];
    }
    return *(unsigned char *)ld_address(ld_i32(address),1);
}

static unsigned char ld_vga_logic(unsigned char source,unsigned char latch,unsigned op)
{
    switch(op&3u) {
        case 1: return (unsigned char)(source&latch);
        case 2: return (unsigned char)(source|latch);
        case 3: return (unsigned char)(source^latch);
        default: return source;
    }
}

static void ld_vga_write_byte(uint32_t address,unsigned char value)
{
    uint32_t offset;
    if(!ld_vga_offset(address,&offset)) {
        *(unsigned char *)ld_address(ld_i32(address),1)=value;
        return;
    }

    unsigned mode=ld_vga_gc[5]&3u;
    unsigned rotate=ld_vga_gc[3]&7u;
    unsigned op=(ld_vga_gc[3]>>3)&3u;
    unsigned char rotated=(unsigned char)((value>>rotate)|(value<<((8u-rotate)&7u)));
    unsigned char bitmask=ld_vga_gc[8];
    for(unsigned plane=0;plane<4;plane++) {
        if(!(ld_vga_mapmask&(1u<<plane))) continue;
        unsigned char source,mask=bitmask;
        switch(mode) {
            case 1:
                ld_vga_memory[plane*0x10000u+offset]=ld_vga_latch[plane];
                continue;
            case 2:
                source=(value&(1u<<plane))?255:0;
                break;
            case 3:
                source=(ld_vga_gc[0]&(1u<<plane))?255:0;
                mask=(unsigned char)(rotated&bitmask);
                break;
            default:
                source=(ld_vga_gc[1]&(1u<<plane))?
                    ((ld_vga_gc[0]&(1u<<plane))?255:0):rotated;
                break;
        }
        source=ld_vga_logic(source,ld_vga_latch[plane],op);
        ld_vga_memory[plane*0x10000u+offset]=
            (unsigned char)((source&mask)|(ld_vga_latch[plane]&~mask));
    }
}

long klabs(long value) { return value < 0 ? ld_i32(0u-ld_u32(value)) : value; }
long ksgn(long value)
{ return value < 0 ? -1 : (value > 0 ? 1 : 0); }
void fill_dwords(void *dest,unsigned long value,unsigned long count)
{ uint32_t *p=(uint32_t *)dest,v=(uint32_t)value; while(count--) *p++=v; }

void clearbuf(long dst, long dword_count, long value)
{
    uint32_t n = ld_u32(dword_count);
    uint32_t *p = (uint32_t *)ld_address(dst, (size_t)n * 4);
    uint32_t v = ld_u32(value);
    while (n--) *p++ = v;
}

void clearbufbyte(long dst, long byte_count, long value)
{
    uint32_t n = ld_u32(byte_count);
    uint32_t v=ld_u32(value);
    unsigned char *p=ld_address(dst,n);
    if(n&1u) { *p++=(unsigned char)v; --n; }
    if(n&2u) { uint16_t w=(uint16_t)v; memcpy(p,&w,2); p+=2; n-=2; }
    while(n) { memcpy(p,&v,4); p+=4; n-=4; }
}

void copybuf(long src, long dst, long dword_count)
{
    uint32_t n = ld_u32(dword_count);
    uint32_t *in=(uint32_t *)ld_address(src,(size_t)n*4),*out=(uint32_t *)ld_address(dst,(size_t)n*4);
    while(n--) *out++=*in++;
}

void copybufbyte(long src, long dst, long byte_count)
{
    uint32_t n = ld_u32(byte_count);
    unsigned char *in=ld_address(src,n),*out=ld_address(dst,n);
    while(n--) *out++=*in++;
}

long readpixel(long address) { return ld_vga_read_byte(ld_u32(address)); }
void drawpixel(long address, long value) { ld_vga_write_byte(ld_u32(address),(unsigned char)value); }
void drawpixels(long address,long value)
{
    uint16_t v=(uint16_t)value; uint32_t a=ld_u32(address);
    for(unsigned i=0;i<2;i++) ld_vga_write_byte(a+i,(unsigned char)(v>>(8*i)));
}
void drawpixeles(long address,long value)
{
    uint32_t v=ld_u32(value),a=ld_u32(address);
    for(unsigned i=0;i<4;i++) ld_vga_write_byte(a+i,(unsigned char)(v>>(8*i)));
}
void setcolor16(long value)
{ ld_vga_pixel=(unsigned char)value; (void)outp(0x3ce,0); (void)outp(0x3cf,ld_vga_pixel); }

unsigned outp(unsigned port, unsigned value)
{
    port &= 65535u; value &= 255u; ld_vga_ports[port]=(unsigned char)value;
    if(port==0x3c4) ld_vga_seq_index=(unsigned char)value;
    else if(port==0x3ce) ld_vga_gc_index=(unsigned char)value;
    else if(port==0x3c5 && ld_vga_seq_index==2) ld_vga_mapmask=(unsigned char)value;
    else if(port==0x3cf && ld_vga_gc_index<9) {
        ld_vga_gc[ld_vga_gc_index]=(unsigned char)value;
        if(ld_vga_gc_index==0) ld_vga_pixel=(unsigned char)value;
        if(ld_vga_gc_index==4) ld_vga_readmap=(unsigned char)(value&3);
    }
    return value;
}
void koutp(long port, long value) { (void)outp((unsigned)port, (unsigned)value); }
void koutpw(long port, long value) { (void)outp((unsigned)port, (unsigned)value); (void)outp((unsigned)port + 1u, (unsigned)(value >> 8)); }
unsigned kinp(long port)
{
    unsigned p=(unsigned)port&65535u;
    if(p==0x3cf && ld_vga_gc_index<9) return ld_vga_gc[ld_vga_gc_index];
    if(p==0x3c5 && ld_vga_seq_index==2) return ld_vga_mapmask;
    return ld_vga_ports[p];
}
void limitrate(void) { /* VSync is supplied by the native presentation loop. */ }

long groudat(long x, long y, long base)
{
    uint32_t offset = (ld_u32(x) << 6) | (ld_u32(y) & 63u);
    return (long)(*(unsigned char *)ld_address(ld_i32(ld_u32(base) + offset), 1));
}

long drawpixel16(long address)
{
    uint32_t pixel=ld_u32(address), mask=1u<<(7u-(pixel&7u));
    uint32_t aperture=0xA0000u+((pixel>>3)&0xffffu);
    (void)outp(0x3ce,8); (void)outp(0x3cf,mask);
    unsigned char value=ld_vga_read_byte(aperture);
    ld_vga_write_byte(aperture,value);
    return address;
}

unsigned char ld_planar_pixel(unsigned long pixel_index)
{
    uint32_t index=(uint32_t)pixel_index;
    uint32_t offset=(index>>3)&0xffffu;
    unsigned char mask=(unsigned char)(1u<<(7u-(index&7u)));
    unsigned char color=0;
    for(uint32_t plane=0;plane<4;plane++)
        if(ld_vga_memory[plane*0x10000u+offset]&mask)
            color|=(unsigned char)(1u<<plane);
    return color;
}

long hlin16(long address,long count)
{
    uint32_t p=ld_u32(address),n=ld_u32(count), original=n;
    uint32_t dwords=n>>2;
    while(dwords--) { for(unsigned i=0;i<4;i++) ld_vga_write_byte(p++,(unsigned char)original); }
    n=original&3u;
    while(n--) ld_vga_write_byte(p++,(unsigned char)original);
    return ld_i32(p);
}

void vlin16first(long address,long count)
{
    uint32_t p=ld_u32(address),n=ld_u32(count);
    (void)ld_vga_read_byte(p); /* MOV AL,[EDI] loads the VGA latches. */
    unsigned char c=(unsigned char)n; /* MOV EAX,ECX overwrites the sampled AL. */
    while(n>=4) {
        for(unsigned i=0;i<4;i++) ld_vga_write_byte(p+80u*i,c);
        p+=320u; n-=4;
    }
    while(n--) { ld_vga_write_byte(p,c); p+=80u; }
}
void vlin16(long address,long count)
{
    uint32_t p=ld_u32(address),n=ld_u32(count);
    while(n--) { unsigned char c=ld_vga_read_byte(p); ld_vga_write_byte(p,c); p+=80; }
}
void fillscreen16(long address,long color,long count)
{
    uint32_t p=0xA0000u+ld_u32(address),n=(ld_u32(count)>>5)<<2;
    uint32_t cpu=(ld_u32(color)&0xffff0000u)|0x0000ff08u;
    (void)outp(0x3ce,0); (void)outp(0x3cf,(unsigned)color);
    (void)outp(0x3ce,8); (void)outp(0x3cf,255);
    while(n>=4) {
        for(unsigned i=0;i<4;i++) ld_vga_write_byte(p+i,(unsigned char)(cpu>>(8*i)));
        p+=4; n-=4;
    }
}

long drawslab(long dst, long count, long color, long stride)
{
    uint32_t n = ld_u32(count);
    uint32_t p = ld_u32(dst);
    uint32_t step = ld_u32(stride);
    unsigned char c = (unsigned char)color;
    while (n--) {
        *(unsigned char *)ld_address(ld_i32(p), 1) = c;
        p -= step;
    }
    return ld_i32(p);
}

void qinterpolate(long dst, long count, long value, long increment)
{
    uint32_t n = ld_u32(count) + 1u, p = ld_u32(dst), v = ld_u32(value), inc = ld_u32(increment);
    uint32_t *out = (uint32_t *)ld_address(dst, (size_t)n * 4);
    (void)p;
    while (n--) { *out++ = v; v += inc; }
}

void qinterpolatedown16(long dst, long count, long value, long increment)
{
    uint32_t n = ld_u32(count) + 1u, v = ld_u32(value), inc = ld_u32(increment);
    int32_t *out = (int32_t *)ld_address(dst, (size_t)n * 4);
    while (n--) { *out++ = (int32_t)v >> 16; v += inc; }
}

void qinterpolatedown16short(long dst, long count, long value, long increment)
{
    uint32_t n = ld_u32(count) + 1u, v = ld_u32(value), inc = ld_u32(increment);
    int16_t *out = (int16_t *)ld_address(dst, (size_t)n * 2);
    while (n--) { *out++ = (int16_t)((int32_t)v >> 16); v += inc; }
}

void setgotpic(long tile)
{
    uint32_t t = ld_u32(tile);
    gotpic[t >> 3] = (char)((unsigned char)gotpic[t >> 3] | (1u << (t & 7)));
}

void sethlinesizes(long logx,long logy,long tile)
{ ld_hlogx=(uint32_t)logx; ld_hlogy=(uint32_t)logy; ld_hbuf=ld_u32(tile); }
void sethlinechainsizes(long logx,long logy,long tile)
{ ld_hchainlogx=(uint32_t)logx; ld_hchainlogy=(uint32_t)logy; ld_hchainbuf=ld_u32(tile); }
void setpalookupaddress(long palette) { ld_palette1=ld_u32(palette); }
void chainsetpalookupaddress(long palette) { ld_palette2=ld_u32(palette); }
long setvlinebpl(long stride) { ld_vstride=ld_u32(stride); return stride; }
long fixtransluscence(long table) { ld_transluc=ld_u32(table); return table; }

static uint32_t ld_texindex(uint32_t x,uint32_t y,uint32_t logx,uint32_t logy)
{
    uint32_t xo = logx < 32 ? x >> (32-logx) : x;
    uint32_t yo = logy == 0 ? 0 : (logy < 32 ? y >> (32-logy) : y);
    return (xo << logy) | yo;
}

/* The hline mask kernels patch SHR's immediate to 32-logx and SHLD's
   immediate to logy. Keep those encoded shift counts distinct from the
   ordinary hline's width/height logarithms. */
static uint32_t ld_masked_texindex(uint32_t x,uint32_t y,uint32_t xshift,uint32_t yshift)
{
    uint32_t xo = x >> (xshift & 31u);
    uint32_t yo = yshift == 0 ? 0 : y >> (32u-yshift);
    return (xo << (yshift & 31u)) | yo;
}

long hlineasm64(long unused1,long unused2,long shade,long y,long x,long dst)
{
    uint32_t count=ld_u32(asm3), xx=ld_u32(x), yy=ld_u32(y), p=ld_u32(dst);
    uint32_t xi=ld_u32(asm1), yi, tile=ld_hbuf;
    const unsigned char *pal=ld_address(ld_i32(ld_palette1+(ld_u32(shade)<<8)),256);
    (void)unused1; (void)unused2;
    asm2=ld_i32(ld_u32(asm2)&0xffffff00u);
    yi=ld_u32(asm2);
    asm3=ld_i32(count>>2);
    while (count--) {
        uint32_t t=*(unsigned char *)ld_address(ld_i32(tile+ld_texindex(xx,yy,ld_hlogx,ld_hlogy)),1);
        *(unsigned char *)ld_address(ld_i32(p),1)=pal[t];
        xx+=xi; yy+=yi; ++p;
    }
    return ld_i32(p);
}

long hchainasm64(long plane,long y,long shade,long unused,long x,long dst)
{
    uint32_t count=ld_u32(asm3), xx=ld_u32(x), yy=ld_u32(y), p=ld_u32(dst);
    uint32_t xi=ld_u32(asm1), yi=ld_u32(asm2), tile=ld_hchainbuf;
    const unsigned char *pal=ld_address(ld_i32(ld_palette2+ld_u32(shade)),256);
    (void)plane; (void)unused;
    while (count--) {
        uint32_t t=*(unsigned char *)ld_address(ld_i32(tile+ld_texindex(xx,yy,ld_hchainlogx,ld_hchainlogy)),1);
        *(unsigned char *)ld_address(ld_i32(p),1)=pal[t];
        xx+=xi; yy+=yi; ++p;
    }
    return ld_i32(p);
}

long setupvlineasm(long shift) { ld_vshift=32u-(uint32_t)shift; return shift; }
long setupmvlineasm(long shift,long saturate) { (void)saturate; return setupvlineasm(shift); }
long setuptvlineasm(long shift,long saturate) { (void)saturate; return setupvlineasm(shift); }

static long ld_vline(long vinc,long paloffs,long cnt,long vplc,long buf,long dst,int masked,int translucent)
{
    uint32_t n=(ld_u32(cnt)>>8)+1u, v=ld_u32(vplc), inc=ld_u32(vinc), p=ld_u32(dst);
    uint32_t shift=ld_u32(cnt)&255u;
    const unsigned char *tex=ld_address(buf,1), *pal=ld_address(paloffs,65536);
    const unsigned char *tr=translucent ? ld_address(ld_transluc,65536) : 0;
    while(n--) {
        unsigned char s=tex[v>>(shift&31u)];
        if (!masked || s!=255) {
            unsigned char c=pal[s];
            if (translucent) c=tr[((uint32_t)c<<8)|*(unsigned char *)ld_address(ld_i32(p),1)];
            *(unsigned char *)ld_address(ld_i32(p),1)=c;
        }
        v+=inc; p+=ld_vstride;
    }
    return ld_i32(v);
}
long vlineasm1(long a,long b,long c,long d,long e,long f) { return ld_vline(a,b,c,d,e,f,0,0); }
long mvlineasm1(long a,long b,long c,long d,long e,long f) { return ld_vline(a,b,c,d,e,f,1,0); }
long tvlineasm1(long a,long b,long c,long d,long e,long f) { return ld_vline(a,b,c,d,e,f,1,1); }

long setuptvlineasm2(long shift,long p1,long p2)
{ setupvlineasm(shift); ld_palette1=ld_u32(p1); ld_palette2=ld_u32(p2); return shift; }
long tvlineasm2(long a,long b,long c,long d,long e,long f)
{
    uint32_t count=(ld_u32(c)>>8)+1u, v1=ld_u32(d), v2=ld_u32(e);
    uint32_t inc1=ld_u32(a), inc2=ld_u32(b), p=ld_u32(f);
    uint32_t shift=ld_u32(c)&255u;
    const unsigned char *t1=ld_address(ld_i32(ld_u32(asm1)),1);
    const unsigned char *t2=ld_address(ld_i32(ld_u32(asm2)),1);
    const unsigned char *tr=ld_address(ld_transluc,65536);
    while(count--) {
        unsigned char s1=t1[v1>>(shift&31u)], s2=t2[v2>>(shift&31u)];
        if(s1!=255) *(unsigned char *)ld_address(ld_i32(p),1)=tr[((uint32_t)ld_address(ld_i32(ld_palette1),256)[s1]<<8)|*(unsigned char *)ld_address(ld_i32(p),1)];
        if(s2!=255) *(unsigned char *)ld_address(ld_i32(p+1),1)=tr[((uint32_t)ld_address(ld_i32(ld_palette2),256)[s2]<<8)|*(unsigned char *)ld_address(ld_i32(p+1),1)];
        v1+=inc1; v2+=inc2; p+=ld_vstride;
    }
    return ld_i32(p);
}
long vlineasm4(long a,long b,long c,long d,long e,long f)
{
    uint32_t n=(ld_u32(c)>>8)+1u,p=ld_u32(f);
    uint32_t shift=ld_u32(c)&255u;
    uint32_t *v=(uint32_t *)ld_address(a,16),*inc=(uint32_t *)ld_address(b,16);
    uint32_t *buf=(uint32_t *)ld_address(d,16),*pal=(uint32_t *)ld_address(e,16);
    while(n--) {
        for(uint32_t j=0;j<4;j++) {
            unsigned char s=*(unsigned char *)ld_address(ld_i32(buf[j]+(v[j]>>(shift&31u))),1);
            *(unsigned char *)ld_address(ld_i32(p+j),1)=ld_address(ld_i32(pal[j]),256)[s];
            v[j]+=inc[j];
        }
        p+=ld_vstride;
    }
    memcpy(ld_address(a,16),v,16);
    asm2=ld_i32(ld_u32(a));
    return ld_i32(p);
}
long mvlineasm4(long a,long b,long c,long d,long e,long f)
{
    uint32_t n=(ld_u32(c)>>8)+1u,p=ld_u32(f);
    uint32_t shift=ld_u32(c)&255u;
    uint32_t *v=(uint32_t *)ld_address(a,16),*inc=(uint32_t *)ld_address(b,16);
    uint32_t *buf=(uint32_t *)ld_address(d,16),*pal=(uint32_t *)ld_address(e,16);
    while(n--) {
        for(uint32_t j=0;j<4;j++) {
            unsigned char s=*(unsigned char *)ld_address(ld_i32(buf[j]+(v[j]>>(shift&31u))),1);
            if(s!=255) *(unsigned char *)ld_address(ld_i32(p+j),1)=ld_address(ld_i32(pal[j]),256)[s];
            v[j]+=inc[j];
        }
        p+=ld_vstride;
    }
    memcpy(ld_address(a,16),v,16);
    asm2=ld_i32(ld_u32(a));
    return ld_i32(p);
}
void setupspritevline(long a,long b,long c,long d,long e,long f)
{ (void)b;(void)c;(void)e;(void)f; ld_palette1=ld_u32(a); ld_vshift=32u-(uint32_t)d; }
void spritevline(long a,long b,long c,long d,long e,long f)
{
    uint32_t xfrac=ld_u32(b)<<16, yfrac=ld_u32(d), n=ld_u32(c)+1u, p=ld_u32(f);
    uint32_t step=ld_u32(asm2), wrap=ld_u32(asm4), yinc=ld_u32(asm3);
    uint32_t ptr=ld_u32(e)+(uint32_t)((int32_t)step>>16);
    uint32_t xinc=ld_u32(a)<<16, xwhole=(uint32_t)((int32_t)a>>16);
    while(n--) {
        unsigned char s=*(unsigned char *)ld_address(ld_i32(ptr),1);
        uint32_t oldy=yfrac;
        yfrac+=yinc;
        uint32_t wrapped=(yfrac<oldy)?wrap:0;
        uint32_t oldx=xfrac;
        xfrac+=xinc;
        ptr+=xwhole+(xfrac<oldx);
        if(s!=255) *(unsigned char *)ld_address(ld_i32(p),1)=s;
        ptr+=step+wrapped;
        p+=ld_u32(asm1);
    }
}

void msethlineshift(long logx,long logy) { ld_mlogx=32u-(uint32_t)logx; ld_mlogy=(uint32_t)logy; }
void tsethlineshift(long logx,long logy) { ld_tlogx=32u-(uint32_t)logx; ld_tlogy=(uint32_t)logy; }
static long ld_masked_hline(long tileptr,long bx,long count,long by,long dst,uint32_t xs,uint32_t ys,uint32_t logx,uint32_t logy,int trans)
{
    uint32_t n=(ld_u32(count)>>16)+1u, x=ld_u32(bx), y=ld_u32(by), p=ld_u32(dst);
    uint32_t tile=ld_u32(tileptr), xi=ld_u32(asm1), yi=ld_u32(asm2), paloff=ld_u32(asm3);
    const unsigned char *pal=ld_address(ld_i32(paloff),256);
    const unsigned char *tr=trans?ld_address(ld_transluc,65536):0;
    while(n--) {
        unsigned char s=*(unsigned char *)ld_address(ld_i32(tile+ld_masked_texindex(x,y,xs,ys)),1);
        if (s!=255) {
            unsigned char c=pal[s];
            if(trans) c=tr[((uint32_t)c<<8)|*(unsigned char *)ld_address(ld_i32(p),1)];
            *(unsigned char *)ld_address(ld_i32(p),1)=c;
        }
        ++p; x+=xi; y+=yi;
    }
    (void)logx;(void)logy;
    return ld_i32(p);
}
long mhline(long tile,long bx,long count,long unused,long by,long dst)
{ (void)unused; return ld_masked_hline(tile,bx,count,by,dst,ld_mlogx,ld_mlogy,0,0,0); }
long mhlineskipmodify(long tile,long bx,long count,long unused,long by,long dst)
{ return mhline(tile,bx,count,unused,by,dst); }
long thline(long tile,long bx,long count,long unused,long by,long dst)
{ (void)unused; return ld_masked_hline(tile,bx,count,by,dst,ld_tlogx,ld_tlogy,0,0,1); }
long thlineskipmodify(long tile,long bx,long count,long unused,long by,long dst)
{ return thline(tile,bx,count,unused,by,dst); }

void setupmouse(void) { /* The Win32 backend owns mouse capture and event setup. */ }
void readmousexy(short *x,short *y) { short buttons; ld_mouse_read(x,y,&buttons); }
void readmousebstatus(short *buttons) { short x,y; ld_mouse_read(&x,&y,buttons); }
void int5(void) { (void)ld_save_screenshot("printscr.ppm"); }
