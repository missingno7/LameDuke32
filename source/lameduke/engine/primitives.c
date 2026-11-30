/* Portable C replacement for the original 32-bit Watcom/MASM primitives.
   Raster coordinates and ALU results retain their original 32-bit width. */
#include "pragmas.h"
#include <string.h>

static unsigned char ld_vga_memory[0x40000];
static unsigned char ld_vga_ports[65536];
static unsigned char ld_vga_pixel = 15;
static unsigned char ld_vga_seq_index, ld_vga_gc_index;
static unsigned char ld_vga_mapmask = 15, ld_vga_readmap;
static unsigned char ld_vga_gc[9], ld_vga_latch[4];
static uint32_t ld_hlogx, ld_hlogy, ld_hchainlogx, ld_hchainlogy;
static uintptr_t ld_hbuf, ld_hchainbuf;
static long ld_vstride = LD_CLASSIC_PITCH;
static uint32_t ld_vshift = 26;
static uintptr_t ld_transluc;
static uint32_t ld_mlogx = 26, ld_mlogy = 6, ld_tlogx = 26, ld_tlogy = 6;
static uintptr_t ld_palette1, ld_palette2;
extern char gotpic[];

#ifndef NDEBUG
static const ld_render_target *ld_destination;

static void ld_check_span(uintptr_t address, uint32_t count, long step, unsigned width)
{
    if (!ld_destination || !ld_destination->pixels || !count ||
        (address >= 0xA0000u && address < 0xB0000u)) return;
    uintptr_t start = address - (uintptr_t)ld_destination->pixels;
    uintptr_t end = start + (int64_t)(count - 1) * step;
    uintptr_t pitch = ld_destination->pitch;
    size_t extent = pitch * ld_destination->height;
    if (start >= extent || end >= extent ||
        start % pitch + width > (size_t)ld_destination->width ||
        end % pitch + width > (size_t)ld_destination->width ||
        (step == 1 && start / pitch != end / pitch)) {
        fprintf(stderr, "Raster span outside %ldx%ld target (offset %lld, count %u, step %ld, width %u)\n",
                ld_destination->width, ld_destination->height,
                (long long)(intptr_t)start, count, step, width);
        exit(3);
    }
}
#else
#define ld_check_span(address, count, step, width) ((void)0)
#endif

void ld_raster_bind_target(const ld_render_target *target)
{
#ifndef NDEBUG
    ld_destination = target;
#else
    (void)target;
#endif
}

static uintptr_t ld_tile_base, ld_art_arena;
static size_t ld_tile_extent, ld_art_extent;
static uint32_t ld_tile_height;

void ld_raster_bind_tile(intptr_t base, long extent, long height, intptr_t arena, size_t arena_extent)
{
    ld_tile_base = base;
    ld_tile_extent = extent;
    ld_tile_height = height;
    ld_art_arena = arena;
    ld_art_extent = arena_extent;
}

static unsigned char *ld_address(uintptr_t address, size_t size)
{
    if (address >= 0xA0000u && address < 0xB0000u && size <= 0xB0000u - address)
        return &ld_vga_memory[(uint32_t)ld_vga_readmap * 0x10000u + address - 0xA0000u];
    return (unsigned char *)address;
}

static inline unsigned char ld_texel(uintptr_t address)
{
    if (!ld_tile_extent || address - ld_tile_base < ld_tile_extent)
        return *ld_address(address, 1);
    /* The classic native renderer rounded non-power-of-two tile heights
     * up for vline. Preserve its neighboring-byte samples inside the ART
     * allocation, while bounding any sample of a detached proof tile. */
    if (ld_art_extent && address - ld_art_arena < ld_art_extent)
        return *ld_address(address, 1);
    return 255;
}

static inline unsigned char ld_column_texel(uintptr_t column, uint32_t row)
{
    if (!ld_art_extent && ld_tile_height && row >= ld_tile_height)
        row %= ld_tile_height;
    return ld_texel(column + row);
}

static int ld_vga_offset(uintptr_t address, uint32_t *offset)
{
    if(address>=0xA0000u && address<0xB0000u) {
        *offset=(uint32_t)(address-0xA0000u);
        return 1;
    }
    return 0;
}

static unsigned char ld_vga_read_byte(uintptr_t address)
{
    uint32_t offset;
    if(ld_vga_offset(address,&offset)) {
        for(uint32_t plane=0;plane<4;plane++)
            ld_vga_latch[plane]=ld_vga_memory[plane*0x10000u+offset];
        return ld_vga_latch[ld_vga_readmap&3u];
    }
    return *(unsigned char *)ld_address(address,1);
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

static void ld_vga_write_byte(uintptr_t address,unsigned char value)
{
    uint32_t offset;
    if(!ld_vga_offset(address,&offset)) {
        *(unsigned char *)ld_address(address,1)=value;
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

void clearbuf(intptr_t dst, long dword_count, long value)
{
    uint32_t n = ld_u32(dword_count);
    uint32_t *p = (uint32_t *)ld_address(dst, (size_t)n * 4);
    uint32_t v = ld_u32(value);
    while (n--) *p++ = v;
}

void clearbufbyte(intptr_t dst, long byte_count, long value)
{
    uint32_t n = ld_u32(byte_count);
    uint32_t v=ld_u32(value);
    unsigned char *p=ld_address(dst,n);
    if(n&1u) { *p++=(unsigned char)v; --n; }
    if(n&2u) { uint16_t w=(uint16_t)v; memcpy(p,&w,2); p+=2; n-=2; }
    while(n) { memcpy(p,&v,4); p+=4; n-=4; }
}

void copybuf(intptr_t src, intptr_t dst, long dword_count)
{
    uint32_t n = ld_u32(dword_count);
    uint32_t *in=(uint32_t *)ld_address(src,(size_t)n*4),*out=(uint32_t *)ld_address(dst,(size_t)n*4);
    while(n--) *out++=*in++;
}

void copybufbyte(intptr_t src, intptr_t dst, long byte_count)
{
    uint32_t n = ld_u32(byte_count);
    unsigned char *in=ld_address(src,n),*out=ld_address(dst,n);
    while(n--) *out++=*in++;
}

long readpixel(intptr_t address) { return ld_vga_read_byte(address); }
void drawpixel(intptr_t address, long value)
{
    ld_check_span(address, 1, 1, 1);
    ld_vga_write_byte(address, (unsigned char)value);
}
void drawpixels(intptr_t address,long value)
{
    uint16_t v=(uint16_t)value;
    for(unsigned i=0;i<2;i++) ld_vga_write_byte(address+i,(unsigned char)(v>>(8*i)));
}
void drawpixeles(intptr_t address,long value)
{
    uint32_t v=ld_u32(value);
    for(unsigned i=0;i<4;i++) ld_vga_write_byte(address+i,(unsigned char)(v>>(8*i)));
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

long groudat(long x, long y, intptr_t base)
{
    uint32_t offset = (ld_u32(x) << 6) | (ld_u32(y) & 63u);
    return (long)(*(unsigned char *)ld_address((uintptr_t)base + ld_i32(offset), 1));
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

intptr_t hlin16(intptr_t address,long count)
{
    uintptr_t p=address;
    uint32_t n=ld_u32(count), original=n;
    uint32_t dwords=n>>2;
    while(dwords--) { for(unsigned i=0;i<4;i++) ld_vga_write_byte(p++,(unsigned char)original); }
    n=original&3u;
    while(n--) ld_vga_write_byte(p++,(unsigned char)original);
    return (intptr_t)p;
}

void vlin16first(intptr_t address,long count)
{
    uintptr_t p=address;
    uint32_t n=ld_u32(count);
    (void)ld_vga_read_byte(p); /* MOV AL,[EDI] loads the VGA latches. */
    unsigned char c=(unsigned char)n; /* MOV EAX,ECX overwrites the sampled AL. */
    while(n>=4) {
        for(unsigned i=0;i<4;i++) ld_vga_write_byte(p+80u*i,c);
        p+=4*80u; n-=4;
    }
    while(n--) { ld_vga_write_byte(p,c); p+=80u; }
}
void vlin16(intptr_t address,long count)
{
    uintptr_t p=address;
    uint32_t n=ld_u32(count);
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

intptr_t drawslab(intptr_t dst, long count, long color, long stride)
{
    uint32_t n = ld_u32(count);
    uintptr_t p = dst;
    int32_t step = ld_i32(ld_u32(stride));
    unsigned char c = (unsigned char)color;
    ld_check_span(p, n, -step, 1);
    while (n--) {
        *(unsigned char *)ld_address(p, 1) = c;
        p -= step;
    }
    return (intptr_t)p;
}

void qinterpolate(intptr_t dst, long count, long value, long increment)
{
    uint32_t n = ld_u32(count) + 1u, v = ld_u32(value), inc = ld_u32(increment);
    uint32_t *out = (uint32_t *)ld_address(dst, (size_t)n * 4);
    while (n--) { *out++ = v; v += inc; }
}

void qinterpolatedown16(intptr_t dst, long count, long value, long increment)
{
    uint32_t n = ld_u32(count) + 1u, v = ld_u32(value), inc = ld_u32(increment);
    int32_t *out = (int32_t *)ld_address(dst, (size_t)n * 4);
    while (n--) { *out++ = (int32_t)v >> 16; v += inc; }
}

void qinterpolatedown16short(intptr_t dst, long count, long value, long increment)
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

void sethlinesizes(long logx,long logy,intptr_t tile)
{ ld_hlogx=(uint32_t)logx; ld_hlogy=(uint32_t)logy; ld_hbuf=tile; }
void sethlinechainsizes(long logx,long logy,intptr_t tile)
{ ld_hchainlogx=(uint32_t)logx; ld_hchainlogy=(uint32_t)logy; ld_hchainbuf=tile; }
void setpalookupaddress(intptr_t palette) { ld_palette1=palette; }
void chainsetpalookupaddress(intptr_t palette) { ld_palette2=palette; }
long setvlinebpl(long stride) { ld_vstride=stride; return stride; }
intptr_t fixtransluscence(intptr_t table) { ld_transluc=table; return table; }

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

intptr_t hlineasm64(long unused1,long unused2,long shade,long y,long x,intptr_t dst)
{
    uint32_t count=ld_u32(asm3), xx=ld_u32(x), yy=ld_u32(y);
    uintptr_t p=dst;
    uint32_t xi=ld_u32(asm1), yi;
    const unsigned char *pal=ld_address(ld_palette1+ld_i32(ld_u32(shade)<<8),256);
    (void)unused1; (void)unused2;
    asm2=ld_i32(ld_u32(asm2)&0xffffff00u);
    yi=ld_u32(asm2);
    asm3=ld_i32(count>>2);
    ld_check_span(p, count, 1, 1);
    while (count--) {
        uint32_t t=ld_texel(ld_hbuf+ld_texindex(xx,yy,ld_hlogx,ld_hlogy));
        *(unsigned char *)ld_address(p,1)=pal[t];
        xx+=xi; yy+=yi; ++p;
    }
    return (intptr_t)p;
}

intptr_t hchainasm64(long plane,long y,long shade,long unused,long x,intptr_t dst)
{
    uint32_t count=ld_u32(asm3), xx=ld_u32(x), yy=ld_u32(y);
    uintptr_t p=dst;
    uint32_t xi=ld_u32(asm1), yi=ld_u32(asm2);
    const unsigned char *pal=ld_address(ld_palette2+shade,256);
    (void)plane; (void)unused;
    while (count--) {
        uint32_t t=ld_texel(ld_hchainbuf+ld_texindex(xx,yy,ld_hchainlogx,ld_hchainlogy));
        *(unsigned char *)ld_address(p,1)=pal[t];
        xx+=xi; yy+=yi; ++p;
    }
    return (intptr_t)p;
}

long setupvlineasm(long shift) { ld_vshift=32u-(uint32_t)shift; return shift; }
long setupmvlineasm(long shift,long saturate) { (void)saturate; return setupvlineasm(shift); }
long setuptvlineasm(long shift,long saturate) { (void)saturate; return setupvlineasm(shift); }

static long ld_vline(long vinc,intptr_t paloffs,long cnt,long vplc,intptr_t buf,intptr_t dst,int masked,int translucent)
{
    uint32_t n=(ld_u32(cnt)>>8)+1u, v=ld_u32(vplc), inc=ld_u32(vinc);
    uintptr_t p=dst;
    uint32_t shift=ld_u32(cnt)&255u;
    const unsigned char *pal=ld_address(paloffs,256);
    const unsigned char *tr=translucent ? ld_address(ld_transluc,65536) : 0;
    ld_check_span(p, n, ld_vstride, 1);
    while(n--) {
        unsigned char s=ld_column_texel((uintptr_t)buf, v>>(shift&31u));
        if (!masked || s!=255) {
            unsigned char c=pal[s];
            if (translucent) c=tr[((uint32_t)c<<8)|*(unsigned char *)ld_address(p,1)];
            *(unsigned char *)ld_address(p,1)=c;
        }
        v+=inc; p+=ld_vstride;
    }
    return ld_i32(v);
}
long vlineasm1(long a,intptr_t b,long c,long d,intptr_t e,intptr_t f) { return ld_vline(a,b,c,d,e,f,0,0); }
long mvlineasm1(long a,intptr_t b,long c,long d,intptr_t e,intptr_t f) { return ld_vline(a,b,c,d,e,f,1,0); }
long tvlineasm1(long a,intptr_t b,long c,long d,intptr_t e,intptr_t f) { return ld_vline(a,b,c,d,e,f,1,1); }

long setuptvlineasm2(long shift,intptr_t p1,intptr_t p2)
{ setupvlineasm(shift); ld_palette1=p1; ld_palette2=p2; return shift; }
intptr_t tvlineasm2(long a,long b,long c,long d,long e,intptr_t f)
{
    uint32_t count=(ld_u32(c)>>8)+1u, v1=ld_u32(d), v2=ld_u32(e);
    uint32_t inc1=ld_u32(a), inc2=ld_u32(b);
    uintptr_t p=f;
    uint32_t shift=ld_u32(c)&255u;
    const unsigned char *tr=ld_address(ld_transluc,65536);
    ld_check_span(p, count, ld_vstride, 2);
    while(count--) {
        unsigned char s1=ld_column_texel((uintptr_t)asm1, v1>>(shift&31u));
        unsigned char s2=ld_column_texel((uintptr_t)asm2, v2>>(shift&31u));
        if(s1!=255) *(unsigned char *)ld_address(p,1)=tr[((uint32_t)ld_address(ld_palette1,256)[s1]<<8)|*(unsigned char *)ld_address(p,1)];
        if(s2!=255) *(unsigned char *)ld_address(p+1,1)=tr[((uint32_t)ld_address(ld_palette2,256)[s2]<<8)|*(unsigned char *)ld_address(p+1,1)];
        v1+=inc1; v2+=inc2; p+=ld_vstride;
    }
    return (intptr_t)p;
}
static intptr_t ld_vline4(long *coords, const long *increments, long count,
                          const intptr_t *tiles, const intptr_t *palettes,
                          intptr_t dst, int masked)
{
    uint32_t n=(ld_u32(count)>>8)+1u;
    uint32_t shift=ld_u32(count)&31u;
    uintptr_t p=dst;
    ld_check_span(p, n, ld_vstride, 4);
    while(n--) {
        for(unsigned j=0;j<4;j++) {
            uint32_t v=ld_u32(coords[j]);
            unsigned char s=ld_column_texel((uintptr_t)tiles[j], v>>shift);
            if (!masked || s!=255) *ld_address(p+j,1)=ld_address(palettes[j],256)[s];
            coords[j]=ld_i32(v+ld_u32(increments[j]));
        }
        p+=ld_vstride;
    }
    asm2=(intptr_t)coords;
    return (intptr_t)p;
}

intptr_t vlineasm4(long *coords, const long *increments, long count,
                  const intptr_t *tiles, const intptr_t *palettes, intptr_t dst)
{ return ld_vline4(coords,increments,count,tiles,palettes,dst,0); }

intptr_t mvlineasm4(long *coords, const long *increments, long count,
                   const intptr_t *tiles, const intptr_t *palettes, intptr_t dst)
{ return ld_vline4(coords,increments,count,tiles,palettes,dst,1); }

void setupspritevline(intptr_t a,long b,long c,long d,long e,long f)
{ (void)b;(void)c;(void)e;(void)f; ld_palette1=a; ld_vshift=32u-(uint32_t)d; }
void spritevline(long a,long b,long c,long d,intptr_t e,intptr_t f)
{
    uint32_t xfrac=ld_u32(b)<<16, yfrac=ld_u32(d), n=ld_u32(c)+1u;
    uintptr_t p=f;
    uint32_t step=ld_u32(asm2), wrap=ld_u32(asm4), yinc=ld_u32(asm3);
    uintptr_t ptr=(uintptr_t)e+(ld_i32(step)>>16);
    uint32_t xinc=ld_u32(a)<<16, xwhole=(uint32_t)((int32_t)a>>16);
    ld_check_span(p, n, ld_i32(ld_u32(asm1)), 1);
    while(n--) {
        unsigned char s=ld_texel(ptr);
        uint32_t oldy=yfrac;
        yfrac+=yinc;
        uint32_t wrapped=(yfrac<oldy)?wrap:0;
        uint32_t oldx=xfrac;
        xfrac+=xinc;
        ptr+=ld_i32(xwhole+(xfrac<oldx));
        if(s!=255) *(unsigned char *)ld_address(p,1)=s;
        ptr+=ld_i32(step+wrapped);
        p+=ld_i32(ld_u32(asm1));
    }
}

void msethlineshift(long logx,long logy) { ld_mlogx=32u-(uint32_t)logx; ld_mlogy=(uint32_t)logy; }
void tsethlineshift(long logx,long logy) { ld_tlogx=32u-(uint32_t)logx; ld_tlogy=(uint32_t)logy; }
static intptr_t ld_masked_hline(intptr_t tileptr,long bx,long count,long by,intptr_t dst,uint32_t xs,uint32_t ys,uint32_t logx,uint32_t logy,int trans)
{
    uint32_t n=(ld_u32(count)>>16)+1u, x=ld_u32(bx), y=ld_u32(by);
    uintptr_t p=dst;
    uint32_t xi=ld_u32(asm1), yi=ld_u32(asm2);
    const unsigned char *pal=ld_address(asm3,256);
    const unsigned char *tr=trans?ld_address(ld_transluc,65536):0;
    ld_check_span(p, n, 1, 1);
    while(n--) {
        unsigned char s=ld_texel((uintptr_t)tileptr+ld_masked_texindex(x,y,xs,ys));
        if (s!=255) {
            unsigned char c=pal[s];
            if(trans) c=tr[((uint32_t)c<<8)|*(unsigned char *)ld_address(p,1)];
            *(unsigned char *)ld_address(p,1)=c;
        }
        ++p; x+=xi; y+=yi;
    }
    (void)logx;(void)logy;
    return (intptr_t)p;
}
intptr_t mhline(intptr_t tile,long bx,long count,long unused,long by,intptr_t dst)
{ (void)unused; return ld_masked_hline(tile,bx,count,by,dst,ld_mlogx,ld_mlogy,0,0,0); }
intptr_t mhlineskipmodify(intptr_t tile,long bx,long count,long unused,long by,intptr_t dst)
{ return mhline(tile,bx,count,unused,by,dst); }
intptr_t thline(intptr_t tile,long bx,long count,long unused,long by,intptr_t dst)
{ (void)unused; return ld_masked_hline(tile,bx,count,by,dst,ld_tlogx,ld_tlogy,0,0,1); }
intptr_t thlineskipmodify(intptr_t tile,long bx,long count,long unused,long by,intptr_t dst)
{ return thline(tile,bx,count,unused,by,dst); }

void setupmouse(void) { /* The Win32 backend owns mouse capture and event setup. */ }
void readmousexy(short *x,short *y) { short buttons; ld_mouse_read(x,y,&buttons); }
void readmousebstatus(short *buttons) { short x,y; ld_mouse_read(&x,&y,buttons); }
void int5(void) { (void)ld_save_screenshot("printscr.ppm"); }
