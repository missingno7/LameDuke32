#include "engine_1994.h"

#include "actor_state.h"
#include "gameexec.h"
#include "paths.h"

namespace lameduke
{

static ld_con_value cell_types[LD_ACTOR_ROWS * LD_ACTOR_CELLS];
static const ld_con_value scalar_type = {LD_CON_SCALAR, 0};
static unsigned unresolved_count;

static unsigned cell_index(const int32_t *slot)
{
    /* Check the slot address before using its offset to index the tag table. */
    uintptr_t base = (uintptr_t)hittype, address = (uintptr_t)slot;
    uintptr_t offset = address-base;
    if (address < base || offset >= sizeof(hittype) || offset % sizeof(int32_t))
        ld_fatal("actor-cell write is outside the actor array");
    return (unsigned)(offset/sizeof(int32_t));
}

void ld_actor_set_scalar(int32_t &slot, int32_t value)
{
    cell_types[cell_index(&slot)] = scalar_type;
    slot = value;
}

int32_t &ld_actor_modified_slot(int32_t &slot)
{
    unsigned index = cell_index(&slot);
    cell_types[index] = ld_actor_modified_type(cell_types[index]);
    return slot;
}

void ld_actor_copy_cell(int32_t &destination, const int32_t &source)
{
    unsigned const to = cell_index(&destination), from = cell_index(&source);
    int32_t const value = source;
    cell_types[to] = cell_types[from];
    destination = value;
}

void ld_actor_from_script(int32_t &destination, uint32_t word)
{
    unsigned const index = cell_index(&destination);
    ld_con_value observation;
    if (word >= LD_CON_SCRIPT_WORDS)
        ld_fatal("actor-cell source is outside the script buffer");
    if (ld_con_observe_script_word(word, &observation) == LD_CON_OBSERVATION_INVALID)
        ld_fatal("actor-cell source has inconsistent CON metadata");
    int32_t const value = script[word];
    cell_types[index] = ld_con_compiled_metadata()->words[word];
    destination = value;
}

const int32_t *ld_actor_script_span(unsigned row, unsigned cell, uint32_t words)
{
    if (row >= LD_ACTOR_ROWS || cell >= LD_ACTOR_CELLS)
        ld_fatal("actor-cell reference read is outside the actor array");
    ld_con_value type = cell_types[row*LD_ACTOR_CELLS+cell];
    if (type.kind == LD_CON_SCRIPT_REFERENCE && type.value < LD_CON_SCRIPT_WORDS &&
        words <= LD_CON_SCRIPT_WORDS - type.value)
        return script + type.value;
    if (type.kind == LD_CON_SCALAR && hittype[row][cell] == 0)
        return NULL;
    if (unresolved_count == 0)
        LOG_F(WARNING, "actor row %u cell %u (kind %" PRIu32 ", value %" PRId32
                ") cannot resolve a script span of %" PRIu32 " words and is treated as null",
                row, cell, type.kind, hittype[row][cell], words);
    if (unresolved_count < UINT_MAX)
        ++unresolved_count;
    return NULL;
}

unsigned ld_actor_unresolved_count(void) { return unresolved_count; }

void ld_actor_export_cell(unsigned row, unsigned cell, ld_con_value *type, int32_t *bits)
{
    if (row >= LD_ACTOR_ROWS || cell >= LD_ACTOR_CELLS)
        ld_fatal("actor-cell export is outside the actor array");
    if (type) *type = cell_types[row*LD_ACTOR_CELLS+cell];
    if (bits) *bits = hittype[row][cell];
}

int ld_actor_import_cell(unsigned row, unsigned cell, ld_con_value type, int32_t bits)
{
    ld_con_value observation;
    if (row >= LD_ACTOR_ROWS || cell >= LD_ACTOR_CELLS) return 0;
    if ((type.kind == LD_CON_SCRIPT_REFERENCE && type.value >= LD_CON_SCRIPT_WORDS) ||
        ld_actor_observe_value(type, (uint32_t)bits, &observation) == LD_CON_OBSERVATION_INVALID)
        return 0;
    cell_types[row*LD_ACTOR_CELLS+cell] = type;
    hittype[row][cell] = bits;
    return 1;
}

const ld_con_value *ld_actor_cell_type(unsigned row, unsigned cell)
{
    return row < LD_ACTOR_ROWS && cell < LD_ACTOR_CELLS ? &cell_types[row*LD_ACTOR_CELLS+cell] : NULL;
}

int ld_actor_observe_cell(unsigned row, unsigned cell, ld_con_value *out)
{
    const ld_con_value *type = ld_actor_cell_type(row, cell);
    if (!type) return LD_CON_OBSERVATION_INVALID;
    return ld_actor_observe_value(*type, (uint32_t)hittype[row][cell], out);
}

int ld_actor_validate(unsigned *flat_index)
{
    int first_result = LD_CON_OBSERVATION_OK;
    unsigned first = 0;
    for (unsigned i=0; i<LD_ACTOR_ROWS*LD_ACTOR_CELLS; ++i) {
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

ld_con_value ld_actor_modified_type(ld_con_value previous)
{
    if (previous.kind == LD_CON_SCRIPT_REFERENCE || previous.kind == LD_CON_ADDRESS_EXPRESSION) {
        ld_con_value expression = {LD_CON_ADDRESS_EXPRESSION, 0};
        return expression;
    }
    return previous;
}

int ld_actor_observe_value(ld_con_value type, uint32_t bits, ld_con_value *out)
{
    if (type.kind == LD_CON_SCRIPT_REFERENCE) {
        if (!out || type.value > LD_CON_SCRIPT_WORDS || bits != ld_con_reference_bits(type.value))
            return LD_CON_OBSERVATION_INVALID;
        *out = type;
        return LD_CON_OBSERVATION_OK;
    }
    return ld_con_observe(type, bits, 0, sizeof(int32_t), out);
}

} // namespace lameduke
