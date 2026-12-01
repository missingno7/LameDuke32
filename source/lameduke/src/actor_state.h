#pragma once

#include "gameexec.h"

namespace lameduke
{
enum { LD_ACTOR_ROWS = 4096, LD_ACTOR_CELLS = 5,
       LD_ACTOR_SEMANTIC_VERSION = 1 };

/* Cells share the CON scalar, reference and address-expression kinds. */
ConValue A_ModifiedType(ConValue previous);
int A_ObserveValue(ConValue type, uint32_t bits, ConValue *out);

// Actor cells store 32-bit DOS values. Their separate CON tags distinguish
// numbers, script references and arithmetic results even when the bits match.
extern int32_t hittype[LD_ACTOR_ROWS][LD_ACTOR_CELLS];
enum { LD_ACTOR_ACTION_WORDS = 5, LD_ACTOR_MOVE_WORDS = 2 };
void A_SetScalar(int32_t &slot, int32_t value);
// Arithmetic on a reference changes its tag to an address expression.
int32_t &A_ModifiedSlot(int32_t &slot);
// Copy both the value and the tag, including when a slot is reused.
void A_CopyCell(int32_t &destination, const int32_t &source);
void A_InitFromScript(int32_t &destination, uint32_t word_index);
/* Dereference an action/move cell. Returns the script words for a tagged
 * reference whose full span fits, else NULL. Scalar zero is the historical
 * null. Any other value (address-like scalar, expression,
 * reference without the span) behaves as null. The first unresolved read
 * emits a diagnostic, and the count includes subsequent unresolved reads. */
const int32_t *A_ScriptSpan(unsigned row, unsigned cell, uint32_t words);
unsigned A_UnresolvedCount(void);
/* Native save boundary. Export returns the stored bits and provenance.
 * Import accepts scalar/expression tags with zero payload and reference tags
 * with an in-buffer index and matching projected bits. It returns zero for
 * invalid coordinates, malformed tags or mismatched bits, leaving the
 * destination untouched. */
void A_ExportCell(unsigned row, unsigned cell, ConValue *type, int32_t *bits);
int A_ImportCell(unsigned row, unsigned cell, ConValue type, int32_t bits);
const ConValue *A_GetCellType(unsigned row, unsigned cell);
int A_ObserveCell(unsigned row, unsigned cell, ConValue *out);
/* Invalid metadata takes priority over address-expression observations.
 * flat_index identifies the first offending row*5+cell. */
int A_ValidateCells(unsigned *flat_index);
} // namespace lameduke
