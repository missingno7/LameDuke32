#ifndef LAMEDUKE_LD_CON_REF_H
#define LAMEDUKE_LD_CON_REF_H

#include "ld_con_metadata.h"

/* A nonzero reference stores script word index + 1. Zero is null. A cursor
 * can refer to the end with an empty span; instruction reads need words. */
typedef uint32_t ld_con_ref;
enum { LD_CON_NULL = 0, LD_CON_ACTOR_TILES = 4096 };

static inline int ld_con_ref_fits(ld_con_ref ref, uint32_t words)
{
    return ref != LD_CON_NULL && ref - 1 <= LD_CON_SCRIPT_WORDS &&
           words <= LD_CON_SCRIPT_WORDS - (ref - 1);
}

/* Fixed-width bytecode words hold the original 32-bit values. Scalars hold
 * their exact bits, references hold LD_CON_HISTORICAL_SCRIPT_BASE + 4*index,
 * and address expressions hold the result of arithmetic on those bits.
 * Numeric operands read those values directly, including a reference used
 * as a number. Control flow and dereferences use the compiler/actor tags
 * for identity. Word zero holds the tagged end of emission. */
extern int32_t script[LD_CON_SCRIPT_WORDS];
extern ld_con_ref ld_con_actor_roots[LD_CON_ACTOR_TILES];
extern ld_con_ref ld_con_compiling_actor, ld_con_instruction, ld_con_emission;

/* A transient view for historical consumers of the four-word actor header. */
const int32_t *ld_con_actor_header(unsigned tile);

/* Numeric projection of a script reference. Every consumer that needs the
 * historical 32-bit value of a reference (compiler emission, raw observers,
 * consistency checks) uses this pair; nothing else derives it. */
uint32_t ld_con_reference_base(void);
uint32_t ld_con_reference_bits(uint32_t index);

#endif
