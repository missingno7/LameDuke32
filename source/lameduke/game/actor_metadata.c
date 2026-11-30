#include "ld_actor_state.h"
#include "ld_con_ref.h"

ld_con_value ld_actor_modified_type(ld_con_value previous)
{
    if (previous.kind == LD_ACTOR_UNCLASSIFIED) return previous;
    if (previous.kind == LD_CON_SCRIPT_REFERENCE || previous.kind == LD_CON_ADDRESS_EXPRESSION) {
        ld_con_value expression = {LD_CON_ADDRESS_EXPRESSION, 0};
        return expression;
    }
    return previous;
}

int ld_actor_observe_value(ld_con_value type, uint32_t bits, ld_con_value *out)
{
    if (type.kind == LD_ACTOR_UNCLASSIFIED)
        return out && !type.value ? LD_ACTOR_OBSERVATION_UNCLASSIFIED : LD_CON_OBSERVATION_INVALID;
    if (type.kind == LD_CON_SCRIPT_REFERENCE) {
        if (!out || type.value > LD_CON_SCRIPT_WORDS || bits != ld_con_reference_bits(type.value))
            return LD_CON_OBSERVATION_INVALID;
        *out = type;
        return LD_CON_OBSERVATION_OK;
    }
    return ld_con_observe(type, bits, 0, sizeof(int32_t), out);
}
