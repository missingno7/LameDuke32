#include "ld_actor_state.h"
#include <stdio.h>
#include <stdlib.h>

static void check(int condition, const char *message)
{
    if (!condition) { fprintf(stderr,"actor metadata: %s\n",message); exit(1); }
}
int main(void)
{
    ld_con_value scalar={LD_CON_SCALAR,0}, ref={LD_CON_SCRIPT_REFERENCE,17};
    ld_con_value unknown={LD_ACTOR_UNCLASSIFIED,0}, expression={LD_CON_ADDRESS_EXPRESSION,0}, out;
    check(ld_actor_modified_type(scalar).kind==LD_CON_SCALAR,"numeric updates stay numeric");
    check(ld_actor_modified_type(ref).kind==LD_CON_ADDRESS_EXPRESSION,"reference arithmetic is not silently scalar");
    check(ld_actor_modified_type(expression).kind==LD_CON_ADDRESS_EXPRESSION,"expression identity persists");
    check(ld_actor_modified_type(unknown).kind==LD_ACTOR_UNCLASSIFIED,"unknown arithmetic remains unknown");
    check(ld_actor_observe_value(scalar,0x10044,0x10000,4,&out)==LD_CON_OBSERVATION_OK &&
          out.kind==LD_CON_SCALAR && out.value==0x10044,"address-like scalar remains literal");
    check(ld_actor_observe_value(ref,UINT64_C(0x123456780044),UINT64_C(0x123456780000),4,&out)==0 &&
          out.kind==LD_CON_SCRIPT_REFERENCE && out.value==17,"wide reference observation");
    check(ld_actor_observe_value(unknown,UINT64_C(0x123456780044),0,4,&out)==LD_ACTOR_OBSERVATION_UNCLASSIFIED,
          "legacy pointer-looking bytes are not inferred");
    check(ld_actor_observe_value(expression,0x10045,0x10000,4,&out)==LD_CON_OBSERVATION_ADDRESS_EXPRESSION,
          "address expression rejected for canonical use");
    check(ld_actor_observe_value(ref,0x10045,0x10000,4,&out)==LD_CON_OBSERVATION_INVALID,"wrong reference rejected");
    unknown.value=1;
    check(ld_actor_observe_value(unknown,0,0,4,&out)==LD_CON_OBSERVATION_INVALID,"malformed unknown rejected");
    unknown.value=0;
    check(ld_actor_observe_value(unknown,0,0,4,NULL)==LD_CON_OBSERVATION_INVALID,"missing output rejected");
    puts("actor metadata semantics passed: scalar/update/reference/unknown identity and wide observations");
    return 0;
}
