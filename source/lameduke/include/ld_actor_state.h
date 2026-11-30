#ifndef LAMEDUKE_LD_ACTOR_STATE_H
#define LAMEDUKE_LD_ACTOR_STATE_H
#include "ld_con_metadata.h"

enum { LD_ACTOR_ROWS = 4096, LD_ACTOR_CELLS = 5,
       LD_ACTOR_SEMANTIC_VERSION = 1,
       LD_ACTOR_UNCLASSIFIED = 3, LD_ACTOR_OBSERVATION_UNCLASSIFIED = 3 };

#ifdef __cplusplus
extern "C" {
#endif
/* Shared value kinds 0..2 describe scalars, CON references and address
 * expressions. Kind 3 records an external write without type provenance. */
ld_con_value ld_actor_modified_type(ld_con_value previous);
int ld_actor_observe_value(ld_con_value type, uint64_t raw, uint64_t script_base,
                          uint32_t word_bytes, ld_con_value *out);

/* Fixed-width actor cells. A reference cell holds the same 32 bits as the CON
 * word it was copied from; its identity is the provenance tag below. The
 * lvalue helpers change identity alongside the original operation and never
 * classify raw integers by range. */
extern int32_t hittype[LD_ACTOR_ROWS][LD_ACTOR_CELLS];
enum { LD_ACTOR_ACTION_WORDS = 5, LD_ACTOR_MOVE_WORDS = 2 };
int32_t *ld_actor_scalar_slot(int32_t *slot);
int32_t *ld_actor_modified_slot(int32_t *slot);
int32_t ld_actor_copy_cell(int32_t *destination, const int32_t *source);
/* Copy script word `word_index` (bits and compiler identity) into a cell. */
int32_t ld_actor_from_script(int32_t *destination, uint32_t word_index);
/* Dereference an action/move cell. Returns the script words for a tagged
 * reference whose full span fits, else NULL. Scalar zero is the historical
 * null. Any other value (address-like scalar, expression, unclassified,
 * reference without the span) is reported once and behaves as null. */
const int32_t *ld_actor_script_span(unsigned row, unsigned cell, uint32_t words);
unsigned ld_actor_unresolved_count(void);
void ld_actor_legacy_read_result(int bytes_read);
/* Native save boundary: exact bits and provenance for each cell. Import
 * validates a reference against the compiled image and fails otherwise. */
void ld_actor_export_cell(unsigned row, unsigned cell, ld_con_value *type, int32_t *bits);
int ld_actor_import_cell(unsigned row, unsigned cell, ld_con_value type, int32_t bits);
const ld_con_value *ld_actor_cell_type(unsigned row, unsigned cell);
int ld_actor_observe_cell(unsigned row, unsigned cell, ld_con_value *out);
/* Invalid references take priority over unknown/expression observations.
 * flat_index identifies the first offending row*5+cell. */
int ld_actor_validate(unsigned *flat_index);
#ifdef __cplusplus
}
#endif

#define LD_ACTOR_SCALAR(cell) (*ld_actor_scalar_slot(&(cell)))
#define LD_ACTOR_MODIFY(cell) (*ld_actor_modified_slot(&(cell)))
#define LD_ACTOR_COPY(destination, source) ld_actor_copy_cell(&(destination), &(source))
#define LD_ACTOR_SCRIPT(destination, source) ld_actor_from_script(&(destination), (source))
#endif
