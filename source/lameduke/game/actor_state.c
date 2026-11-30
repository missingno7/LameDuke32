#include "ld_platform.h"
#include "ld_actor_state.h"

extern long hittype[LD_ACTOR_ROWS][LD_ACTOR_CELLS];
extern long script[LD_CON_SCRIPT_WORDS];

static ld_con_value cell_types[LD_ACTOR_ROWS * LD_ACTOR_CELLS];
static const ld_con_value scalar_type = {LD_CON_SCALAR, 0};

static unsigned cell_index(const long *slot)
{
    uintptr_t base = (uintptr_t)hittype, address = (uintptr_t)slot;
    uintptr_t offset = address-base;
    if (address < base || offset >= sizeof(hittype) || offset % sizeof(long))
        ld_fatal("actor-cell write is outside the historical array");
    return (unsigned)(offset/sizeof(long));
}

long *ld_actor_scalar_slot(long *slot)
{
    cell_types[cell_index(slot)] = scalar_type;
    return slot;
}

long *ld_actor_modified_slot(long *slot)
{
    unsigned index = cell_index(slot);
    cell_types[index] = ld_actor_modified_type(cell_types[index]);
    return slot;
}

long ld_actor_copy_cell(long *destination, const long *source)
{
    unsigned to = cell_index(destination), from = cell_index(source);
    long value = *source;
    cell_types[to] = cell_types[from];
    *destination = value;
    return value;
}

long ld_actor_from_script(long *destination, const long *source)
{
    unsigned index = cell_index(destination);
    uintptr_t base = (uintptr_t)script, address = (uintptr_t)source;
    uintptr_t offset = address-base;
    if (address < base || offset >= sizeof(script) || offset % sizeof(long))
        ld_fatal("actor-cell source is outside the CON word array");
    unsigned word = (unsigned)(offset/sizeof(long));
    ld_con_value observation;
    if (ld_con_observe_script_word(word, &observation) == LD_CON_OBSERVATION_INVALID)
        ld_fatal("actor-cell source has inconsistent CON metadata");
    long value = *source;
    cell_types[index] = ld_con_compiled_metadata()->words[word];
    *destination = value;
    return value;
}

void ld_actor_legacy_read_result(int bytes_read)
{
    if (bytes_read <= 0) return;
    if ((unsigned)bytes_read > sizeof(hittype)) ld_fatal("legacy actor read exceeds its buffer");
    unsigned cells = ((unsigned)bytes_read+sizeof(long)-1)/sizeof(long);
    ld_con_value unknown = {LD_ACTOR_UNCLASSIFIED, 0};
    for (unsigned i=0; i<cells; ++i) cell_types[i] = unknown;
}

const ld_con_value *ld_actor_cell_type(unsigned row, unsigned cell)
{
    return row < LD_ACTOR_ROWS && cell < LD_ACTOR_CELLS ? &cell_types[row*LD_ACTOR_CELLS+cell] : NULL;
}

int ld_actor_observe_cell(unsigned row, unsigned cell, ld_con_value *out)
{
    const ld_con_value *type = ld_actor_cell_type(row, cell);
    if (!type) return LD_CON_OBSERVATION_INVALID;
    return ld_actor_observe_value(*type, (uint32_t)hittype[row][cell],
                                  (uintptr_t)script, sizeof(long), out);
}

int ld_actor_validate(unsigned *flat_index)
{
    int first_result = LD_CON_OBSERVATION_OK;
    unsigned first = 0;
    for (unsigned i=0; i<LD_ACTOR_ROWS*LD_ACTOR_CELLS; ++i) {
        /* Every native long cell is exactly 32 bits in this binding. Scalar
         * bits need no relocation check; retain strict checks for every tag. */
        if (cell_types[i].kind == LD_CON_SCALAR && !cell_types[i].value) continue;
        ld_con_value observation;
        int result = ld_actor_observe_cell(i/LD_ACTOR_CELLS, i%LD_ACTOR_CELLS, &observation);
        if (result == LD_CON_OBSERVATION_INVALID) {
            if (flat_index) *flat_index = i;
            return result;
        }
        if (result != LD_CON_OBSERVATION_OK && first_result == LD_CON_OBSERVATION_OK) {
            first_result = result;
            first = i;
        }
    }
    if (flat_index) *flat_index = first;
    return first_result;
}
