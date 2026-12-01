#pragma once

#include <stdint.h>
#include <limits.h>
#include <stdlib.h>

namespace lameduke
{
/* Portable replacements for the 32-bit Watcom inline x86 in PRAGMAS.H.
   Keep arithmetic explicitly modulo 2^32 and use 64-bit intermediates so
   GCC's optimizer cannot change the historical IMUL/SHRD results. */


static inline int32_t ld_i32(uint32_t v)
{
    int32_t s;
    __builtin_memcpy(&s, &v, sizeof s);
    return (int32_t)s;
}

static inline uint32_t ld_u32(int32_t v) { return (uint32_t)(uint32_t)v; }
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

static inline int32_t ld_scale_div(int32_t a, int32_t b, int32_t c)
{
    int64_t n=(int64_t)(int32_t)a*(int32_t)b;
    return ld_idiv32_checked(n,(int32_t)c);
}
#define scale(a,b,c) ld_scale_div((a),(b),(c))
#define doublemulscale(a,b,c,d,e) ld_doublemulscale((a),(b),(c),(d),((unsigned)(e)&31u))
#define divscale(a,b,c) ld_divscale((a),(b),((unsigned)(c)&31u))
#define optimul(a,b) ld_mul32((a),(b))

#define mul80(a) ld_mul32((a),80)
#define mul640(a) ld_mul32((a),640)

#define LD_DOUBLEMULSCALE_FIXED(n) static inline int32_t doublemulscale##n(int32_t a,int32_t b,int32_t c,int32_t d) { return ld_doublemulscale(a,b,c,d,n); }
#define LD_DIVSCALE_FIXED(n) static inline int32_t divscale##n(int32_t a,int32_t b) { return ld_divscale(a,b,n); }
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
#undef LD_DOUBLEMULSCALE_FIXED
#undef LD_DIVSCALE_FIXED
} // namespace lameduke
