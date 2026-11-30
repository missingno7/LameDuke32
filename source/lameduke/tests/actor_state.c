/* Actor cells exercised through the real constructors, interpreter and sector effects. */
#include "ld_platform.h"
#include "ld_runtime.h"
#include "ld_game.h"
/* The interpreter's historical unprototyped declarations intentionally differ
 * from callee signatures. This harness calls the actual typed definitions. */
#define EGS ld_test_legacy_EGS_declaration
#define spawn ld_test_legacy_spawn_declaration
#define deletesprite ld_test_legacy_delete_declaration
#include "gamedef.h"
#undef EGS
#undef spawn
#undef deletesprite

extern short EGS(short,long,long,long,unsigned char,short,signed char,unsigned char,
                 unsigned char,short,short,short,short,signed char);
extern void spawn(long,short);
extern int insertsprite(short,short);
extern int deletesprite(short);
extern void animatesprites(short);
extern void moveeffectors(void);
extern void operatesectors(short, short);
extern long spritesortcnt;
extern short thesprite[], spritepicnum[];
extern short headspritestat[], nextspritestat[], randomstash;
int ld_sound_enabled;

static void check(int condition, const char *message)
{
    if (!condition) { fprintf(stderr,"actor state: %s\n",message); exit(1); }
}
static void expect_type(unsigned row,unsigned cell,uint32_t kind,uint32_t target)
{
    const ld_con_value *type=ld_actor_cell_type(row,cell);
    check(type && type->kind==kind && type->value==target,"expected cell provenance");
}
static uint32_t script_word(const int32_t *word) { return (uint32_t)(word-script); }
static void expect_script(unsigned row,unsigned cell,const int32_t *source)
{
    const ld_con_value type=ld_con_compiled_metadata()->words[script_word(source)];
    expect_type(row,cell,type.kind,type.value);
    check(hittype[row][cell]==*source,"original source word value");
}

int main(int argc,char **argv)
{
    check(argc==3 || argc==4,"asset and writable test directories required");
    if (argc==4) {
        if (!strcmp(argv[3],"cell")) {
            int32_t unrelated = 0;
            ld_actor_scalar_slot(&unrelated);
        } else if (!strcmp(argv[3],"script")) {
            ld_actor_from_script(&hittype[0][0], LD_CON_SCRIPT_WORDS);
        } else if (!strcmp(argv[3],"span")) {
            ld_actor_script_span(0, LD_ACTOR_CELLS, LD_ACTOR_ACTION_WORDS);
        } else if (!strcmp(argv[3],"export")) {
            ld_actor_export_cell(LD_ACTOR_ROWS, 0, NULL, NULL);
        } else if (!strcmp(argv[3],"root")) {
            ld_con_actor_roots[283] = LD_CON_SCRIPT_WORDS - 2;
            ld_con_actor_header(283);
        } else if (!strcmp(argv[3],"cursor")) {
            ld_con_instruction = LD_CON_SCRIPT_WORDS + 1;
            parse(0,0,0);
        } else if (!strcmp(argv[3],"branch")) {
            /* The operand has reference bits and scalar provenance. */
            script[1] = CON_ELSE;
            script[2] = (int32_t)ld_con_reference_bits(3);
            script[3] = CON_ENDS;
            ld_con_instruction = 2;
            parse(0,0,0);
        }
        check(0,"invalid actor or CON operation was not rejected");
    }
    ld_runtime_init(); check(ld_platform_init(argv[1],argv[2],1)==0,"platform initialization");
    check(ld_game_init()==0,"real game initialization");
    ld_game_start_demo(0,0,1,0);
    unsigned bad;
    check(ld_actor_validate(&bad)==0,"all loaded-map actor references consistent");

    const short tile=1820; /* Original JELLYFISH has action and move references. */
    const int32_t *root=ld_con_actor_header(tile);
    check(root!=NULL,"original actor definition");
    short row=EGS(ps[0].cursectnum,ps[0].posx,ps[0].posy,ps[0].posz,0,tile,0,16,16,0,0,0,-1,1);
    check(row>=0,"real EGS constructor");
    expect_script(row,4,root+1); expect_script(row,1,root+2);
    check(ld_actor_cell_type(row,4)->kind==LD_CON_SCRIPT_REFERENCE &&
          ld_actor_cell_type(row,1)->kind==LD_CON_SCRIPT_REFERENCE,"both actor header references");
    ld_con_value action=*ld_actor_cell_type(row,4);
    int32_t action_value=hittype[row][4];
    check(ld_actor_script_span(row,4,LD_ACTOR_ACTION_WORDS)==script+action.value,
          "constructed action resolves to its tagged word");
    const ld_con_value move=*ld_actor_cell_type(row,1);
    check(ld_actor_script_span(row,1,LD_ACTOR_MOVE_WORDS)==script+move.value,
          "constructed move resolves to its tagged word");

    LD_ACTOR_COPY(hittype[row][2],hittype[row][4]);
    expect_type(row,2,action.kind,action.value);
    unsigned unresolved=ld_actor_unresolved_count();
    spritesortcnt=1;
    thesprite[0]=row;
    spritepicnum[0]=tile;
    LD_ACTOR_SCALAR(hittype[row][3])=1;
    animatesprites(0);
    check(spritepicnum[0]!=tile && ld_actor_unresolved_count()==unresolved,
          "renderer uses a tagged action to advance the frame");

    LD_ACTOR_SCALAR(hittype[row][4])=action_value;
    expect_type(row,4,LD_CON_SCALAR,0);
    ld_con_value observed;
    check(ld_actor_observe_cell(row,4,&observed)==0 && observed.kind==LD_CON_SCALAR &&
          observed.value==(uint32_t)action_value,"scalar/address collision");
    spritepicnum[0]=tile;
    animatesprites(0);
    check(spritepicnum[0]==tile && ld_actor_unresolved_count()==unresolved+1,
          "renderer treats an address-like scalar action as null");

    LD_ACTOR_COPY(hittype[row][3],hittype[row][4]);
    expect_type(row,3,LD_CON_SCALAR,0);
    LD_ACTOR_SCALAR(hittype[row][4])=0;
    LD_ACTOR_SCALAR(hittype[row][1])=0;
    sprite[row].hitag=1; /* Take the move-reference path even with a null move. */
    animatesprites(0);
    move_actor(row,0,0);
    check(spritepicnum[0]==tile && hittype[row][0]==0 && ld_actor_unresolved_count()==unresolved+1,
          "null action and move bypass their consumers without a diagnostic");

    LD_ACTOR_SCRIPT(hittype[row][4],script_word(root+1));
    int32_t old=hittype[row][4];
    check(LD_ACTOR_MODIFY(hittype[row][4])++==old,"post-increment result preserved");
    expect_type(row,4,LD_CON_ADDRESS_EXPRESSION,0);
    check(ld_actor_observe_cell(row,4,&observed)==LD_CON_OBSERVATION_ADDRESS_EXPRESSION,"reference update stays unportable");
    LD_ACTOR_SCRIPT(hittype[row][4],script_word(root+1));
    LD_ACTOR_SCALAR(hittype[row][3])=5;
    check(++LD_ACTOR_MODIFY(hittype[row][3])==6,"prefix-increment result preserved");

    /* Exercise the actual CON_ACTION/CON_MOVE handlers without substituting VM code. */
    for (int opcode=CON_ACTION; ; opcode=CON_MOVE) {
        unsigned word;
        for (word=1; word+2<LD_CON_SCRIPT_WORDS; ++word)
            if (script[word]==opcode && ld_con_compiled_metadata()->words[word+1].kind==LD_CON_SCRIPT_REFERENCE)
                break;
        check(word+2<LD_CON_SCRIPT_WORDS,"original opcode fixture");
        ld_con_instruction=word+1; killit_flag=0;
        parse(row,0,0);
        if (opcode==CON_ACTION) {
            expect_script(row,4,script+word+1);
            expect_type(row,2,LD_CON_SCALAR,0); expect_type(row,3,LD_CON_SCALAR,0);
            check(ld_con_instruction==word+3,"action PC advancement");
        } else {
            expect_script(row,1,script+word+1);
            check(ld_con_instruction==word+4,"move post-increment/PC advancement");
            break;
        }
    }
    spawn(-1,row); expect_script(row,4,root+1); expect_script(row,1,root+2);
    LD_ACTOR_COPY(hittype[row][2],hittype[row][4]);
    check(deletesprite(row)==0,"real sprite deletion");
    expect_type(row,4,action.kind,action.value);
    check(hittype[row][4]==action_value,"free row retains original value");
    short sect=ps[0].cursectnum;
    check(insertsprite(sect,STAT_EFFECTOR)==row,"real free-slot reuse");
    expect_type(row,4,action.kind,action.value);
    expect_type(row,2,action.kind,action.value);
    check(hittype[row][2]==action_value,"reuse retains stale reference bits");

    /* Run just the reused row as a flickering-light effector. */
    struct sectortype saved_sector=sector[sect];
    short saved_next=nextspritestat[row], saved_randomstash=randomstash;
    check(headspritestat[STAT_EFFECTOR]==row,"reused effector is first in its status list");
    nextspritestat[row]=-1;
    sector[sect].wallnum=0;
    randomstash=0;
    sprite[row].lotag=4;
    sprite[row].hitag=0;
    moveeffectors();
    check((uint8_t)sector[sect].floorshade==(uint8_t)action_value &&
          sector[sect].ceilingshade==sector[sect].floorshade,
          "sector effect reads stale reference bits as a number");
    expect_type(row,2,action.kind,action.value);
    expect_type(row,1,action.kind,action.value);
    check(hittype[row][1]==action_value && ld_actor_unresolved_count()==unresolved+1,
          "numeric sector effect copies exact bits and provenance without resolving");

    /* A swinging door negates its saved angle in place. */
    LD_ACTOR_COPY(hittype[row][3],hittype[row][4]);
    LD_ACTOR_SCALAR(hittype[row][4])=0;
    sector[sect].lotag=23;
    sprite[row].lotag=11;
    operatesectors(sect,row);
    expect_type(row,3,LD_CON_ADDRESS_EXPRESSION,0);
    uint32_t negated=UINT32_C(0)-(uint32_t)action_value;
    check((uint32_t)hittype[row][3]==negated,"sector effect negates all 32 bits");
    LD_ACTOR_COPY(hittype[row][4],hittype[row][3]);
    expect_type(row,4,LD_CON_ADDRESS_EXPRESSION,0);
    check((uint32_t)hittype[row][4]==negated &&
          ld_actor_script_span(row,4,LD_ACTOR_ACTION_WORDS)==NULL &&
          ld_actor_unresolved_count()==unresolved+2,"copied expression behaves as null action");
    sector[sect]=saved_sector;
    nextspritestat[row]=saved_next;
    randomstash=saved_randomstash;

    sprite[row].picnum=4095; check(!ld_con_actor_header(4095),"un-scripted tile");
    spawn(-1,row);
    expect_type(row,4,LD_CON_SCALAR,0); expect_type(row,1,LD_CON_SCALAR,0);
    check(!hittype[row][4] && !hittype[row][1],"reuse clears old references only when original code stores");

    ld_actor_legacy_read_result(0); ld_actor_legacy_read_result(-1);
    check(ld_actor_validate(&bad)==0,"failed/empty reads retain identity");
    ld_actor_legacy_read_result(1);
    expect_type(0,0,LD_ACTOR_UNCLASSIFIED,0);
    LD_ACTOR_COPY(hittype[row][2],hittype[0][0]);
    LD_ACTOR_MODIFY(hittype[row][2])+=1;
    expect_type(row,2,LD_ACTOR_UNCLASSIFIED,0);
    check(ld_actor_validate(&bad)==LD_ACTOR_OBSERVATION_UNCLASSIFIED,"unknown restore rejects canonical observation");
    LD_ACTOR_SCRIPT(hittype[row][4],script_word(root+1));
    hittype[row][4]+=4; /* Deliberate negative control bypasses the production API. */
    check(ld_actor_validate(&bad)==LD_CON_OBSERVATION_INVALID && bad==(unsigned)row*5+4,
          "mismatched reference has priority over unknown data");
    LD_ACTOR_SCRIPT(hittype[row][4],script_word(root+1));
    ld_actor_legacy_read_result(5);
    expect_type(0,0,LD_ACTOR_UNCLASSIFIED,0); expect_type(0,1,LD_ACTOR_UNCLASSIFIED,0);
    check(ld_actor_cell_type(0,2)->kind!=LD_ACTOR_UNCLASSIFIED,"partial read invalidates only touched cells");
    LD_ACTOR_SCALAR(hittype[0][0])=0; LD_ACTOR_SCALAR(hittype[0][1])=0;
    LD_ACTOR_SCALAR(hittype[row][2])=0;
    check(ld_actor_validate(&bad)==0,"explicit overwrites restore known identity");
    check(ld_actor_observe_cell(LD_ACTOR_ROWS,0,&observed)==LD_CON_OBSERVATION_INVALID &&
          !ld_actor_cell_type(0,LD_ACTOR_CELLS),"observer bounds");

    ld_platform_shutdown(); ld_runtime_shutdown();
    puts("actor state passed: real map, constructors, CON, renderer, stale sector cells and restore boundaries");
    return 0;
}
