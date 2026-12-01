#ifndef LAMEDUKE_LD_ACTOR_STATE_H
#define LAMEDUKE_LD_ACTOR_STATE_H
#include "ld_con_metadata.h"

enum { LD_ACTOR_ROWS = 4096, LD_ACTOR_CELLS = 5,
       LD_ACTOR_SEMANTIC_VERSION = 1 };

/* Cells share the CON scalar, reference and address-expression kinds. */
ld_con_value ld_actor_modified_type(ld_con_value previous);
int ld_actor_observe_value(ld_con_value type, uint32_t bits, ld_con_value *out);

// Actor cells store 32-bit DOS values. Their separate CON tags distinguish
// numbers, script references and arithmetic results even when the bits match.
extern int32_t hittype[LD_ACTOR_ROWS][LD_ACTOR_CELLS];
enum { LD_ACTOR_ACTION_WORDS = 5, LD_ACTOR_MOVE_WORDS = 2 };
void ld_actor_set_scalar(int32_t &slot, int32_t value);
// Arithmetic on a reference changes its tag to an address expression.
int32_t &ld_actor_modified_slot(int32_t &slot);
// Copy both the value and the tag, including when a slot is reused.
void ld_actor_copy_cell(int32_t &destination, const int32_t &source);
void ld_actor_from_script(int32_t &destination, uint32_t word_index);
/* Dereference an action/move cell. Returns the script words for a tagged
 * reference whose full span fits, else NULL. Scalar zero is the historical
 * null. Any other value (address-like scalar, expression,
 * reference without the span) behaves as null. The first unresolved read
 * emits a diagnostic, and the count includes subsequent unresolved reads. */
const int32_t *ld_actor_script_span(unsigned row, unsigned cell, uint32_t words);
unsigned ld_actor_unresolved_count(void);
/* Native save boundary. Export returns the stored bits and provenance.
 * Import accepts scalar/expression tags with zero payload and reference tags
 * with an in-buffer index and matching projected bits. It returns zero for
 * invalid coordinates, malformed tags or mismatched bits, leaving the
 * destination untouched. */
void ld_actor_export_cell(unsigned row, unsigned cell, ld_con_value *type, int32_t *bits);
int ld_actor_import_cell(unsigned row, unsigned cell, ld_con_value type, int32_t bits);
const ld_con_value *ld_actor_cell_type(unsigned row, unsigned cell);
int ld_actor_observe_cell(unsigned row, unsigned cell, ld_con_value *out);
/* Invalid metadata takes priority over address-expression observations.
 * flat_index identifies the first offending row*5+cell. */
int ld_actor_validate(unsigned *flat_index);

#endif
