#include "ld_con_ref.h"
#include "ld_platform.h"

const int32_t *ld_con_actor_header(unsigned tile)
{
    if (tile >= LD_CON_ACTOR_TILES || ld_con_actor_roots[tile] == LD_CON_NULL)
        return NULL;
    ld_con_ref ref = ld_con_actor_roots[tile];
    if (!ld_con_ref_fits(ref, 4))
        ld_fatal("CON actor header is outside the script buffer");
    return script + (ref - 1);
}

/* Contract seed: the projection still uses this process's script address.
 * The bytecode lane switches it to LD_CON_HISTORICAL_SCRIPT_BASE. */
uint32_t ld_con_reference_base(void)
{
    return (uint32_t)(uintptr_t)script;
}

uint32_t ld_con_reference_bits(uint32_t index)
{
    if (index > LD_CON_SCRIPT_WORDS)
        ld_fatal("CON reference projection is outside the script buffer");
    return ld_con_reference_base() + index * (uint32_t)sizeof(int32_t);
}
