#include "engine_1994.h"

#include "actor_state.h"
#include "gameexec.h"
#include "paths.h"

namespace lameduke
{

static ConValue cell_types[LD_ACTOR_ROWS * LD_ACTOR_CELLS];
static const ConValue scalar_type = {LD_CON_SCALAR, 0};
static unsigned unresolved_count;

static unsigned cell_index(const int32_t *slot)
{
    /* Check the slot address before using its offset to index the tag table. */
    uintptr_t base = (uintptr_t)hittype, address = (uintptr_t)slot;
    uintptr_t offset = address-base;
    if (address < base || offset >= sizeof(hittype) || offset % sizeof(int32_t))
        FatalError("actor-cell write is outside the actor array");
    return (unsigned)(offset/sizeof(int32_t));
}

void A_SetScalar(int32_t &slot, int32_t value)
{
    cell_types[cell_index(&slot)] = scalar_type;
    slot = value;
}

int32_t &A_ModifiedSlot(int32_t &slot)
{
    unsigned index = cell_index(&slot);
    cell_types[index] = A_ModifiedType(cell_types[index]);
    return slot;
}

void A_CopyCell(int32_t &destination, const int32_t &source)
{
    unsigned const to = cell_index(&destination), from = cell_index(&source);
    int32_t const value = source;
    cell_types[to] = cell_types[from];
    destination = value;
}

void A_InitFromScript(int32_t &destination, uint32_t word)
{
    unsigned const index = cell_index(&destination);
    ConValue observation;
    if (word >= LD_CON_SCRIPT_WORDS)
        FatalError("actor-cell source is outside the script buffer");
    if (CON_ObserveScriptWord(word, &observation) == LD_CON_OBSERVATION_INVALID)
        FatalError("actor-cell source has inconsistent CON metadata");
    int32_t const value = script[word];
    cell_types[index] = CON_GetCompiledMetadata()->words[word];
    destination = value;
}

const int32_t *A_ScriptSpan(unsigned row, unsigned cell, uint32_t words)
{
    if (row >= LD_ACTOR_ROWS || cell >= LD_ACTOR_CELLS)
        FatalError("actor-cell reference read is outside the actor array");
    ConValue type = cell_types[row*LD_ACTOR_CELLS+cell];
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

unsigned A_UnresolvedCount(void) { return unresolved_count; }

void A_ExportCell(unsigned row, unsigned cell, ConValue *type, int32_t *bits)
{
    if (row >= LD_ACTOR_ROWS || cell >= LD_ACTOR_CELLS)
        FatalError("actor-cell export is outside the actor array");
    if (type) *type = cell_types[row*LD_ACTOR_CELLS+cell];
    if (bits) *bits = hittype[row][cell];
}

int A_ImportCell(unsigned row, unsigned cell, ConValue type, int32_t bits)
{
    ConValue observation;
    if (row >= LD_ACTOR_ROWS || cell >= LD_ACTOR_CELLS) return 0;
    if ((type.kind == LD_CON_SCRIPT_REFERENCE && type.value >= LD_CON_SCRIPT_WORDS) ||
        A_ObserveValue(type, (uint32_t)bits, &observation) == LD_CON_OBSERVATION_INVALID)
        return 0;
    cell_types[row*LD_ACTOR_CELLS+cell] = type;
    hittype[row][cell] = bits;
    return 1;
}

const ConValue *A_GetCellType(unsigned row, unsigned cell)
{
    return row < LD_ACTOR_ROWS && cell < LD_ACTOR_CELLS ? &cell_types[row*LD_ACTOR_CELLS+cell] : NULL;
}

int A_ObserveCell(unsigned row, unsigned cell, ConValue *out)
{
    const ConValue *type = A_GetCellType(row, cell);
    if (!type) return LD_CON_OBSERVATION_INVALID;
    return A_ObserveValue(*type, (uint32_t)hittype[row][cell], out);
}

int A_ValidateCells(unsigned *flat_index)
{
    int first_result = LD_CON_OBSERVATION_OK;
    unsigned first = 0;
    for (unsigned i=0; i<LD_ACTOR_ROWS*LD_ACTOR_CELLS; ++i) {
        if (cell_types[i].kind == LD_CON_SCALAR && !cell_types[i].value) continue;
        ConValue observation;
        int result = A_ObserveCell(i/LD_ACTOR_CELLS, i%LD_ACTOR_CELLS, &observation);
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

ConValue A_ModifiedType(ConValue previous)
{
    if (previous.kind == LD_CON_SCRIPT_REFERENCE || previous.kind == LD_CON_ADDRESS_EXPRESSION) {
        ConValue expression = {LD_CON_ADDRESS_EXPRESSION, 0};
        return expression;
    }
    return previous;
}

int A_ObserveValue(ConValue type, uint32_t bits, ConValue *out)
{
    if (type.kind == LD_CON_SCRIPT_REFERENCE) {
        if (!out || type.value > LD_CON_SCRIPT_WORDS || bits != CON_ReferenceBits(type.value))
            return LD_CON_OBSERVATION_INVALID;
        *out = type;
        return LD_CON_OBSERVATION_OK;
    }
    return CON_ObserveValue(type, bits, 0, sizeof(int32_t), out);
}

} // namespace lameduke
