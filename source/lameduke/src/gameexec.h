#pragma once

#include <cstdint>

namespace lameduke
{
/* Version 2 projects reference and address-expression words in the original
 * DOS address space, independently of the host process. */
enum { LD_CON_SCRIPT_WORDS = 6144, LD_CON_LABELS = 512,
       LD_CON_SEMANTIC_VERSION = 2 };
/* Linear address of script[] in the original D3D.EXE under its calibrated
 * DOS/4GW layout (object 2 base 0x254000). Deterministic numeric projection
 * for reference words; never used to classify an integer as a reference. */
#define LD_CON_HISTORICAL_SCRIPT_BASE UINT32_C(0x0026B6C8)
enum ld_con_kind {
    LD_CON_SCALAR = 0,
    LD_CON_SCRIPT_REFERENCE = 1,
    /* Original address arithmetic with a distinct tag and exact 32-bit bits. */
    LD_CON_ADDRESS_EXPRESSION = 2
};
typedef struct ld_con_value {
    uint32_t kind;
    uint32_t value; /* Reference: script-word index. Other metadata: zero.
                    * Scalar/expression observation: the exact 32 value bits. */
} ld_con_value;
typedef struct ld_con_metadata {
    ld_con_value words[LD_CON_SCRIPT_WORDS];
    ld_con_value labels[LD_CON_LABELS];
} ld_con_metadata;
enum ld_con_observation_result {
    LD_CON_OBSERVATION_OK = 0,
    LD_CON_OBSERVATION_ADDRESS_EXPRESSION = 1,
    LD_CON_OBSERVATION_INVALID = 2
};

/* Symbolic OR propagation. Scalar zero and OR with the same reference
 * preserve provenance. Other mixed operations produce an address expression. */
ld_con_value ld_con_or(ld_con_value left, uint32_t left_bits,
                      ld_con_value right, uint32_t right_bits);
/* Pure semantic observation. A valid address expression returns
 * LD_CON_OBSERVATION_ADDRESS_EXPRESSION and writes the kind and bits to out.
 * Wide raw/base arguments also support checking legacy images. */
int ld_con_observe(ld_con_value metadata, uint64_t raw, uint64_t script_base,
                   uint32_t word_bytes, ld_con_value *out);

/* Read-only compiled image. Compiler scratch labels are not saved game state.
 * The backing metadata persists after loadefs releases the label/text cache. */
const ld_con_metadata *ld_con_compiled_metadata(void);
int ld_con_observe_script_word(uint32_t index, ld_con_value *out);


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
} // namespace lameduke
