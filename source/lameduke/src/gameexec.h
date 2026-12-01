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
enum ConValueKind {
    LD_CON_SCALAR = 0,
    LD_CON_SCRIPT_REFERENCE = 1,
    /* Original address arithmetic with a distinct tag and exact 32-bit bits. */
    LD_CON_ADDRESS_EXPRESSION = 2
};
typedef struct ConValue {
    uint32_t kind;
    uint32_t value; /* Reference: script-word index. Other metadata: zero.
                    * Scalar/expression observation: the exact 32 value bits. */
} ConValue;
typedef struct ConMetadata {
    ConValue words[LD_CON_SCRIPT_WORDS];
    ConValue labels[LD_CON_LABELS];
} ConMetadata;
enum ConObservationResult {
    LD_CON_OBSERVATION_OK = 0,
    LD_CON_OBSERVATION_ADDRESS_EXPRESSION = 1,
    LD_CON_OBSERVATION_INVALID = 2
};

/* Symbolic OR propagation. Scalar zero and OR with the same reference
 * preserve provenance. Other mixed operations produce an address expression. */
ConValue CON_MergeValueBits(ConValue left, uint32_t left_bits,
                      ConValue right, uint32_t right_bits);
/* Pure semantic observation. A valid address expression returns
 * LD_CON_OBSERVATION_ADDRESS_EXPRESSION and writes the kind and bits to out.
 * Wide raw/base arguments also support checking legacy images. */
int CON_ObserveValue(ConValue metadata, uint64_t raw, uint64_t script_base,
                   uint32_t word_bytes, ConValue *out);

/* Read-only compiled image. Compiler scratch labels are not saved game state.
 * The backing metadata persists after loadefs releases the label/text cache. */
const ConMetadata *CON_GetCompiledMetadata(void);
int CON_ObserveScriptWord(uint32_t index, ConValue *out);


/* A nonzero reference stores script word index + 1. Zero is null. A cursor
 * can refer to the end with an empty span; instruction reads need words. */
typedef uint32_t ConRef;
enum { LD_CON_NULL = 0, LD_CON_ACTOR_TILES = 4096 };

static inline int CON_ReferenceFits(ConRef ref, uint32_t words)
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
extern ConRef conActorRoots[LD_CON_ACTOR_TILES];
extern ConRef conCompilingActor, conInstruction, conEmission;

/* A transient view for historical consumers of the four-word actor header. */
const int32_t *CON_ActorHeader(unsigned tile);

/* Numeric projection of a script reference. Every consumer that needs the
 * historical 32-bit value of a reference (compiler emission, raw observers,
 * consistency checks) uses this pair; nothing else derives it. */
uint32_t CON_ReferenceBase(void);
uint32_t CON_ReferenceBits(uint32_t index);
} // namespace lameduke
