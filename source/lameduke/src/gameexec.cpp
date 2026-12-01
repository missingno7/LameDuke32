#include "engine_1994.h"

#include "gameexec.h"

namespace lameduke
{

const int32_t *ld_con_actor_header(unsigned tile)
{
    if (tile >= LD_CON_ACTOR_TILES || ld_con_actor_roots[tile] == LD_CON_NULL)
        return NULL;
    ld_con_ref ref = ld_con_actor_roots[tile];
    if (!ld_con_ref_fits(ref, 4))
        ld_fatal("CON actor header is outside the script buffer");
    return script + (ref - 1);
}

uint32_t ld_con_reference_base(void)
{
    return LD_CON_HISTORICAL_SCRIPT_BASE;
}

uint32_t ld_con_reference_bits(uint32_t index)
{
    if (index > LD_CON_SCRIPT_WORDS)
        ld_fatal("CON reference projection is outside the script buffer");
    return ld_con_reference_base() + index * (uint32_t)sizeof(int32_t);
}

ld_con_value ld_con_or(ld_con_value left, uint32_t left_bits,
                      ld_con_value right, uint32_t right_bits)
{
    ld_con_value scalar = {LD_CON_SCALAR, 0};
    ld_con_value expression = {LD_CON_ADDRESS_EXPRESSION, 0};
    if (left.kind == LD_CON_SCALAR && right.kind == LD_CON_SCALAR) return scalar;
    if (left.kind == LD_CON_SCALAR && left_bits == 0) return right;
    if (right.kind == LD_CON_SCALAR && right_bits == 0) return left;
    if (left.kind == LD_CON_SCRIPT_REFERENCE && right.kind == LD_CON_SCRIPT_REFERENCE &&
        left.value == right.value) return left;
    return expression;
}

int ld_con_observe(ld_con_value metadata, uint64_t raw, uint64_t base,
                   uint32_t word_bytes, ld_con_value *out)
{
    if (!out) return LD_CON_OBSERVATION_INVALID;
    if (metadata.kind == LD_CON_SCALAR || metadata.kind == LD_CON_ADDRESS_EXPRESSION) {
        if (metadata.value || raw > UINT32_MAX) return LD_CON_OBSERVATION_INVALID;
        out->kind = metadata.kind;
        out->value = (uint32_t)raw;
        return metadata.kind == LD_CON_SCALAR ? LD_CON_OBSERVATION_OK : LD_CON_OBSERVATION_ADDRESS_EXPRESSION;
    }
    if (metadata.kind != LD_CON_SCRIPT_REFERENCE || metadata.value > LD_CON_SCRIPT_WORDS || !word_bytes)
        return LD_CON_OBSERVATION_INVALID;
    uint64_t offset = (uint64_t)metadata.value * word_bytes;
    if (base > UINT64_MAX-offset || raw != base+offset) return LD_CON_OBSERVATION_INVALID;
    *out = metadata;
    return LD_CON_OBSERVATION_OK;
}

} // namespace lameduke
