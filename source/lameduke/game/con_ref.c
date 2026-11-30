#include "ld_con_ref.h"
#include "ld_platform.h"

const long *ld_con_actor_header(unsigned tile)
{
    if (tile >= LD_CON_ACTOR_TILES || ld_con_actor_roots[tile] == LD_CON_NULL)
        return NULL;
    ld_con_ref ref = ld_con_actor_roots[tile];
    if (!ld_con_ref_fits(ref, 4))
        ld_fatal("CON actor header is outside the script buffer");
    return script + (ref - 1);
}
