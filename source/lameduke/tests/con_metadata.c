#include "ld_con_ref.h"
#include <stdio.h>
#include <stdlib.h>

static void check(int condition, const char *message)
{
    if (!condition) { fprintf(stderr, "CON metadata: %s\n", message); exit(1); }
}
static int same(ld_con_value a, ld_con_value b) { return a.kind==b.kind && a.value==b.value; }
int main(void)
{
    const uint32_t base=LD_CON_HISTORICAL_SCRIPT_BASE;
    check(LD_CON_SEMANTIC_VERSION==2 && base==UINT32_C(0x0026B6C8), "versioned historical word encoding");
    check(!ld_con_ref_fits(LD_CON_NULL,0), "null cursor has no span");
    check(ld_con_ref_fits(1,LD_CON_SCRIPT_WORDS), "first script word is distinct from null");
    check(ld_con_ref_fits(LD_CON_SCRIPT_WORDS - 3,4), "last complete actor header fits");
    check(!ld_con_ref_fits(LD_CON_SCRIPT_WORDS - 2,4), "header may not cross script capacity");
    check(ld_con_ref_fits(LD_CON_SCRIPT_WORDS + 1,0) &&
          !ld_con_ref_fits(LD_CON_SCRIPT_WORDS + 1,1), "one-past cursor cannot be read");
    check(!ld_con_ref_fits(UINT32_MAX,0) && !ld_con_ref_fits(1,UINT32_MAX), "huge references and spans fail");
    ld_con_value scalar={LD_CON_SCALAR,0}, ref={LD_CON_SCRIPT_REFERENCE,17};
    ld_con_value other={LD_CON_SCRIPT_REFERENCE,18}, expression={LD_CON_ADDRESS_EXPRESSION,0}, out;
    uint32_t collision=base+ref.value*4;
    check(same(ld_con_or(scalar,3,scalar,7),scalar),"ordinary flags stay numeric");
    check(same(ld_con_or(scalar,0,ref,0x1234),ref),"zero/reference identity");
    check(same(ld_con_or(ref,0x1234,scalar,0),ref),"reference/zero identity");
    check(same(ld_con_or(ref,0x1234,ref,0x1234),ref),"same-reference identity");
    check(same(ld_con_or(ref,0x1234,scalar,1),expression),"address-dependent bit operations");
    check(same(ld_con_or(ref,0x1234,other,0x1238),expression),"distinct references are not a guessed pointer");
    check(same(ld_con_or(expression,0x1235,scalar,0),expression),"derived identity persists");
    uint64_t bases[]={UINT64_C(0x10000),UINT64_C(0x876543210000)};
    for (unsigned i=0; i<2; ++i) {
        for (unsigned stride=4; stride<=8; stride+=4) {
            uint64_t raw=bases[i]+17*stride;
            check(ld_con_observe(ref,raw,bases[i],stride,&out)==LD_CON_OBSERVATION_OK && same(out,ref),
                  "reference observation preserves wide host addresses");
            check(ld_con_observe(ref,raw+1,bases[i],stride,&out)==LD_CON_OBSERVATION_INVALID,
                  "wrong raw reference rejected");
        }
    }
    check(ld_con_observe(scalar,collision,base,4,&out)==LD_CON_OBSERVATION_OK &&
          out.kind==LD_CON_SCALAR && out.value==collision,"address-like scalar keeps its exact bits");
    check(ld_con_observe(ref,collision,base,4,&out)==LD_CON_OBSERVATION_OK && same(out,ref),
          "same historical bits can carry reference identity");
    check(ld_con_observe(scalar,UINT32_MAX,0,4,&out)==LD_CON_OBSERVATION_OK && out.value==UINT32_MAX,
          "all signed scalar bits retained");
    check(ld_con_observe(scalar,UINT64_C(0x100000000),0,4,&out)==LD_CON_OBSERVATION_INVALID,
          "wide scalar cannot silently truncate");
    check(ld_con_observe(ref,0,UINT64_MAX-2,4,&out)==LD_CON_OBSERVATION_INVALID,"reference arithmetic overflow");
    ref.value=LD_CON_SCRIPT_WORDS;
    check(ld_con_observe(ref,base+LD_CON_SCRIPT_WORDS*4,base,4,&out)==LD_CON_OBSERVATION_OK && same(out,ref),
          "explicit one-past end reference");
    ref.value++;
    check(ld_con_observe(ref,0,0,4,&out)==LD_CON_OBSERVATION_INVALID,"out-of-buffer reference");
    ld_con_value mixed=ld_con_or((ld_con_value){LD_CON_SCRIPT_REFERENCE,17},collision,scalar,1);
    check(same(mixed,expression) &&
          ld_con_observe(mixed,collision|1,base,4,&out)==LD_CON_OBSERVATION_ADDRESS_EXPRESSION &&
          out.kind==LD_CON_ADDRESS_EXPRESSION && out.value==(collision|1),
          "mixed address expression reports its kind and exact historical bits");
    check(ld_con_observe(expression,UINT32_MAX,base,4,&out)==LD_CON_OBSERVATION_ADDRESS_EXPRESSION &&
          out.value==UINT32_MAX,"all address-expression bits are valid");
    check(ld_con_observe(expression,UINT64_C(0x100000000),base,4,&out)==LD_CON_OBSERVATION_INVALID,
          "wide expression cannot silently truncate");
    expression.value=1;
    check(ld_con_observe(expression,collision|1,base,4,&out)==LD_CON_OBSERVATION_INVALID,
          "malformed address-expression metadata");
    scalar.value=1;
    check(ld_con_observe(scalar,0,0,4,&out)==LD_CON_OBSERVATION_INVALID,"malformed scalar metadata");
    scalar.kind=99; scalar.value=0;
    check(ld_con_observe(scalar,0,0,4,&out)==LD_CON_OBSERVATION_INVALID,"unknown kind rejected");
    check(ld_con_observe(ref,0,0,4,NULL)==LD_CON_OBSERVATION_INVALID,"missing output rejected");
    puts("CON metadata semantics passed: scalar collisions, OR provenance, wide references and rejection controls");
    return 0;
}
