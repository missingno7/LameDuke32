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

/* Current historical long-cell binding. It changes identity alongside the
 * original lvalue operation; it never classifies raw integers by range.
 * Retire this binding when actor storage becomes typed/fixed-width. */
long *ld_actor_scalar_slot(long *slot);
long *ld_actor_modified_slot(long *slot);
long ld_actor_copy_cell(long *destination, const long *source);
long ld_actor_from_script(long *destination, const long *source);
void ld_actor_legacy_read_result(int bytes_read);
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
