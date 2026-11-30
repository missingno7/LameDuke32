/* Portable replacements for the 32-bit Watcom inline x86 in PRAGMAS.H.
   Keep arithmetic explicitly modulo 2^32 and use 64-bit intermediates so
   GCC's optimizer cannot change the historical IMUL/SHRD results. */
#ifndef LAMEDUKE_PRAGMAS_H
#define LAMEDUKE_PRAGMAS_H

#include "ld_host.h"
#include <stdint.h>
#include <limits.h>
#include <stdlib.h>

static inline int32_t ld_i32(uint32_t v)
{
    int32_t s;
    __builtin_memcpy(&s, &v, sizeof s);
    return (int32_t)s;
}

static inline uint32_t ld_u32(int32_t v) { return (uint32_t)(uint32_t)v; }
static inline int32_t ld_add32(int32_t a, int32_t b) { return ld_i32(ld_u32(a) + ld_u32(b)); }
static inline int32_t ld_sub32(int32_t a, int32_t b) { return ld_i32(ld_u32(a) - ld_u32(b)); }
static inline int32_t ld_mul32(int32_t a, int32_t b) { return ld_i32((uint32_t)((uint64_t)ld_u32(a) * (uint64_t)ld_u32(b))); }

static inline int32_t ld_scale(int32_t a, int32_t b, unsigned shift)
{
    int64_t p = (int64_t)(int32_t)a * (int64_t)(int32_t)b;
    uint64_t bits = (uint64_t)p;
    if (shift >= 64) return 0;
    if (shift == 0) return ld_i32((uint32_t)bits);
    /* x86 SHRD shifts the signed IMUL high:low pair as one 64-bit quantity. */
    return ld_i32((uint32_t)(bits >> shift));
}

static inline int32_t ld_doublemulscale(int32_t a, int32_t b, int32_t c, int32_t d, unsigned shift)
{
    int64_t p = (int64_t)(int32_t)a * (int64_t)(int32_t)b;
    int64_t q = (int64_t)(int32_t)c * (int64_t)(int32_t)d;
    uint64_t bits = (uint64_t)p + (uint64_t)q;
    return ld_i32(shift < 64 ? (uint32_t)(bits >> shift) : 0);
}

/* x86 IDIV EDX:EAX,r/m32 faults when the quotient is not representable in
   EAX. Compute the 64-bit quotient only after excluding its sole C overflow
   case, then check the architectural 32-bit result range. */
static inline int ld_idiv32_overflows(int64_t numerator,int32_t denominator)
{
    if(denominator==0 || (numerator==INT64_MIN && denominator==-1)) return 1;
    int64_t quotient=numerator/denominator;
    return quotient<INT32_MIN || quotient>INT32_MAX;
}

static inline int32_t ld_idiv32_checked(int64_t numerator,int32_t denominator)
{
    if(ld_idiv32_overflows(numerator,denominator)) __builtin_trap();
    return ld_i32((uint32_t)(numerator/denominator));
}

static inline int32_t ld_divscale(int32_t a, int32_t b, unsigned shift)
{
    /* SHLD/SAL construct sign-extended (a << shift), then IDIV truncates
       toward zero. The observable return value is EAX's low 32 bits. */
    int64_t n = (int64_t)(int32_t)a * (INT64_C(1) << (shift & 63));
    return ld_idiv32_checked(n,(int32_t)b);
}

#define scale(a,b,c) ld_scale((a),(b),0) /* replaced below by true signed division */
static inline int32_t ld_scale_div(int32_t a, int32_t b, int32_t c)
{
    int64_t n=(int64_t)(int32_t)a*(int32_t)b;
    return ld_idiv32_checked(n,(int32_t)c);
}
#undef scale
#define scale(a,b,c) ld_scale_div((a),(b),(c))
#define mulscale(a,b,c) ld_scale((a),(b),((unsigned)(c)&31u))
#define doublemulscale(a,b,c,d,e) ld_doublemulscale((a),(b),(c),(d),((unsigned)(e)&31u))
#define divscale(a,b,c) ld_divscale((a),(b),((unsigned)(c)&31u))
#define optimul(a,b) ld_mul32((a),(b))

#define mul80(a) ld_mul32((a),80)
#define mul640(a) ld_mul32((a),640)

#define LD_MULSCALE_FIXED(n) static inline int32_t mulscale##n(int32_t a,int32_t b) { return ld_scale(a,b,n); }
#define LD_DOUBLEMULSCALE_FIXED(n) static inline int32_t doublemulscale##n(int32_t a,int32_t b,int32_t c,int32_t d) { return ld_doublemulscale(a,b,c,d,n); }
#define LD_DIVSCALE_FIXED(n) static inline int32_t divscale##n(int32_t a,int32_t b) { return ld_divscale(a,b,n); }
LD_MULSCALE_FIXED(1) LD_MULSCALE_FIXED(2) LD_MULSCALE_FIXED(3) LD_MULSCALE_FIXED(4)
LD_MULSCALE_FIXED(5) LD_MULSCALE_FIXED(6) LD_MULSCALE_FIXED(7) LD_MULSCALE_FIXED(8)
LD_MULSCALE_FIXED(9) LD_MULSCALE_FIXED(10) LD_MULSCALE_FIXED(11) LD_MULSCALE_FIXED(12)
LD_MULSCALE_FIXED(13) LD_MULSCALE_FIXED(14) LD_MULSCALE_FIXED(15) LD_MULSCALE_FIXED(16)
LD_MULSCALE_FIXED(17) LD_MULSCALE_FIXED(18) LD_MULSCALE_FIXED(19) LD_MULSCALE_FIXED(20)
LD_MULSCALE_FIXED(21) LD_MULSCALE_FIXED(22) LD_MULSCALE_FIXED(23) LD_MULSCALE_FIXED(24)
LD_MULSCALE_FIXED(25) LD_MULSCALE_FIXED(26) LD_MULSCALE_FIXED(27) LD_MULSCALE_FIXED(28)
LD_MULSCALE_FIXED(29) LD_MULSCALE_FIXED(30) LD_MULSCALE_FIXED(31) LD_MULSCALE_FIXED(32)
LD_DOUBLEMULSCALE_FIXED(1) LD_DOUBLEMULSCALE_FIXED(2) LD_DOUBLEMULSCALE_FIXED(3) LD_DOUBLEMULSCALE_FIXED(4)
LD_DOUBLEMULSCALE_FIXED(5) LD_DOUBLEMULSCALE_FIXED(6) LD_DOUBLEMULSCALE_FIXED(7) LD_DOUBLEMULSCALE_FIXED(8)
LD_DOUBLEMULSCALE_FIXED(9) LD_DOUBLEMULSCALE_FIXED(10) LD_DOUBLEMULSCALE_FIXED(11) LD_DOUBLEMULSCALE_FIXED(12)
LD_DOUBLEMULSCALE_FIXED(13) LD_DOUBLEMULSCALE_FIXED(14) LD_DOUBLEMULSCALE_FIXED(15) LD_DOUBLEMULSCALE_FIXED(16)
LD_DOUBLEMULSCALE_FIXED(17) LD_DOUBLEMULSCALE_FIXED(18) LD_DOUBLEMULSCALE_FIXED(19) LD_DOUBLEMULSCALE_FIXED(20)
LD_DOUBLEMULSCALE_FIXED(21) LD_DOUBLEMULSCALE_FIXED(22) LD_DOUBLEMULSCALE_FIXED(23) LD_DOUBLEMULSCALE_FIXED(24)
LD_DOUBLEMULSCALE_FIXED(25) LD_DOUBLEMULSCALE_FIXED(26) LD_DOUBLEMULSCALE_FIXED(27) LD_DOUBLEMULSCALE_FIXED(28)
LD_DOUBLEMULSCALE_FIXED(29) LD_DOUBLEMULSCALE_FIXED(30) LD_DOUBLEMULSCALE_FIXED(31) LD_DOUBLEMULSCALE_FIXED(32)
LD_DIVSCALE_FIXED(1) LD_DIVSCALE_FIXED(2) LD_DIVSCALE_FIXED(3) LD_DIVSCALE_FIXED(4)
LD_DIVSCALE_FIXED(5) LD_DIVSCALE_FIXED(6) LD_DIVSCALE_FIXED(7) LD_DIVSCALE_FIXED(8)
LD_DIVSCALE_FIXED(9) LD_DIVSCALE_FIXED(10) LD_DIVSCALE_FIXED(11) LD_DIVSCALE_FIXED(12)
LD_DIVSCALE_FIXED(13) LD_DIVSCALE_FIXED(14) LD_DIVSCALE_FIXED(15) LD_DIVSCALE_FIXED(16)
LD_DIVSCALE_FIXED(17) LD_DIVSCALE_FIXED(18) LD_DIVSCALE_FIXED(19) LD_DIVSCALE_FIXED(20)
LD_DIVSCALE_FIXED(21) LD_DIVSCALE_FIXED(22) LD_DIVSCALE_FIXED(23) LD_DIVSCALE_FIXED(24)
LD_DIVSCALE_FIXED(25) LD_DIVSCALE_FIXED(26) LD_DIVSCALE_FIXED(27) LD_DIVSCALE_FIXED(28)
LD_DIVSCALE_FIXED(29) LD_DIVSCALE_FIXED(30) LD_DIVSCALE_FIXED(31) LD_DIVSCALE_FIXED(32)
#undef LD_MULSCALE_FIXED
#undef LD_DOUBLEMULSCALE_FIXED
#undef LD_DIVSCALE_FIXED

static inline int32_t umin(int32_t a,int32_t b) { return ld_u32(a) < ld_u32(b) ? a : b; }
static inline int32_t umax(int32_t a,int32_t b) { return ld_u32(a) > ld_u32(b) ? a : b; }

int32_t klabs(int32_t value);
int32_t ksgn(int32_t value);
void fill_dwords(void *dest, uint32_t value, uint32_t count);

/* Replacements for byte/dword string instructions. Counts preserve the
   original unit: clearbuf/copybuf use dwords, their byte variants use bytes. */
void clearbuf(intptr_t dst, int32_t dword_count, int32_t value);
void clearbufbyte(intptr_t dst, int32_t byte_count, int32_t value);
void copybuf(intptr_t src, intptr_t dst, int32_t dword_count);
void copybufbyte(intptr_t src, intptr_t dst, int32_t byte_count);
int32_t readpixel(intptr_t address);
void drawpixel(intptr_t address, int32_t value);
void drawpixels(intptr_t address, int32_t value);
void drawpixeles(intptr_t address, int32_t value);
void setcolor16(int32_t value);
unsigned outp(unsigned port, unsigned value);
void koutp(int32_t port, int32_t value);
void koutpw(int32_t port, int32_t value);
unsigned kinp(int32_t port);
void limitrate(void);
int32_t groudat(int32_t x, int32_t y, intptr_t base);
intptr_t drawslab(intptr_t dst, int32_t count, int32_t color, int32_t stride);
void qinterpolate(intptr_t dst, int32_t count, int32_t value, int32_t increment);
void qinterpolatedown16(intptr_t dst, int32_t count, int32_t value, int32_t increment);
void qinterpolatedown16short(intptr_t dst, int32_t count, int32_t value, int32_t increment);
void setgotpic(int32_t tile);
void sethlinesizes(int32_t logx,int32_t logy,intptr_t tile);
void sethlinechainsizes(int32_t logx,int32_t logy,intptr_t tile);
void setpalookupaddress(intptr_t palette);
void chainsetpalookupaddress(intptr_t palette);
intptr_t hlineasm64(int32_t,int32_t,int32_t,int32_t,int32_t,intptr_t);
intptr_t hchainasm64(int32_t,int32_t,int32_t,int32_t,int32_t,intptr_t);
int32_t setvlinebpl(int32_t stride);
void ld_raster_bind_target(const ld_render_target *target);
void ld_raster_bind_tile(intptr_t base, int32_t extent, int32_t height, intptr_t arena, size_t arena_extent);

intptr_t fixtransluscence(intptr_t table);
int32_t setupvlineasm(int32_t shift);
int32_t setupmvlineasm(int32_t shift,int32_t saturate);
int32_t setuptvlineasm(int32_t shift,int32_t saturate);
int32_t vlineasm1(int32_t,intptr_t,int32_t,int32_t,intptr_t,intptr_t);
int32_t mvlineasm1(int32_t,intptr_t,int32_t,int32_t,intptr_t,intptr_t);
int32_t tvlineasm1(int32_t,intptr_t,int32_t,int32_t,intptr_t,intptr_t);
int32_t setuptvlineasm2(int32_t shift,intptr_t palette1,intptr_t palette2);
intptr_t tvlineasm2(int32_t,int32_t,int32_t,int32_t,int32_t,intptr_t);
intptr_t vlineasm4(int32_t *coords, const int32_t *increments, int32_t count,
                   const intptr_t *tiles, const intptr_t *palettes, intptr_t dst);
intptr_t mvlineasm4(int32_t *coords, const int32_t *increments, int32_t count,
                   const intptr_t *tiles, const intptr_t *palettes, intptr_t dst);
void setupspritevline(intptr_t,int32_t,int32_t,int32_t,int32_t,int32_t);
void spritevline(int32_t,int32_t,int32_t,int32_t,intptr_t,intptr_t);
void msethlineshift(int32_t logx,int32_t logy);
intptr_t mhline(intptr_t,int32_t,int32_t,int32_t,int32_t,intptr_t);
intptr_t mhlineskipmodify(intptr_t,int32_t,int32_t,int32_t,int32_t,intptr_t);
void tsethlineshift(int32_t logx,int32_t logy);
intptr_t thline(intptr_t,int32_t,int32_t,int32_t,int32_t,intptr_t);
intptr_t thlineskipmodify(intptr_t,int32_t,int32_t,int32_t,int32_t,intptr_t);
void setupmouse(void);
void readmousexy(short *x,short *y);
void readmousebstatus(short *buttons);
void int5(void);
int32_t drawpixel16(int32_t address);
intptr_t hlin16(intptr_t address,int32_t count);
void vlin16first(intptr_t address,int32_t count);
void vlin16(intptr_t address,int32_t count);
void fillscreen16(int32_t address,int32_t color,int32_t count);
/* Read a logical VGA mode-16 pixel (four bitplanes, MSB-first within a byte). */
unsigned char ld_planar_pixel(uint32_t pixel_index);
/* Legacy register slots shared by raster kernels. Scalar users consume 32 bits. */
extern intptr_t asm1, asm2, asm3, asm4;

#endif
