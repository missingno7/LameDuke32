#include "ld_actor_state.h"

ld_con_value ld_actor_modified_type(ld_con_value previous)
{
    if (previous.kind == LD_ACTOR_UNCLASSIFIED) return previous;
    if (previous.kind == LD_CON_SCRIPT_REFERENCE || previous.kind == LD_CON_ADDRESS_EXPRESSION) {
        ld_con_value expression = {LD_CON_ADDRESS_EXPRESSION, 0};
        return expression;
    }
    return previous;
}

int ld_actor_observe_value(ld_con_value type, uint64_t raw, uint64_t base,
                          uint32_t word_bytes, ld_con_value *out)
{
    if (type.kind == LD_ACTOR_UNCLASSIFIED)
        return out && !type.value ? LD_ACTOR_OBSERVATION_UNCLASSIFIED : LD_CON_OBSERVATION_INVALID;
    return ld_con_observe(type, raw, base, word_bytes, out);
}
