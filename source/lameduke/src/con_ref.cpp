#include "game_engine.h"

namespace lameduke
{
#include "ld_con_ref.h"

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

} // namespace lameduke
