/* The real compiler and cache, linked from common game objects. A second
 * executable uses the preceding committed compiler and reference projection. */
#include <inttypes.h>
#include "ld_platform.h"
#include "ld_runtime.h"
#include "gamedef.h"
#include "ld_actor_state.h"

extern void init_bootleg_cache(void);
int ld_sound_enabled;
/* Acknowledge the historical compiler's warning prompt without desktop input.
 * The real compiler, lexer, include loader and resulting words are unchanged. */
int __wrap_ld_getch(void) { return ' '; }

static void check(int condition, const char *message)
{
    if (!condition) { fprintf(stderr,"CON compiler: %s\n",message); exit(1); }
}
static void write_text(const char *name, const char *text)
{
    FILE *file=ld_fopen(name,"wb");
    check(file && fwrite(text,1,strlen(text),file)==strlen(text),"write fixture");
    check(fclose(file)==0,"close fixture");
}
#ifndef LD_CON_TEST_BASELINE
static void prepare_fixtures(void)
{
    char source[4096];
    snprintf(source,sizeof(source),
        "state EARLY\n ifrnd 128 { break }\nends\n"
        "action A 0 1 1 1 1\nmove M 10 20\n"
        "define ALIAS_A A\ndefine COLLISION %" PRIu32 "\n"
        "state S\n ifrnd 10 { action ALIAS_A } else move M 0\nends\n"
        "define ALIAS_S S\ninclude outer.con\n"
        "actor 1000 25 ALIAS_A M 0\n state ALIAS_S\n action ALIAS_A\n"
        " ifaction ALIAS_A { move M 0 }\n ifmove M { action A }\n"
        " ifp 1 2 { addscore COLLISION }\nenda\n",
        LD_CON_HISTORICAL_SCRIPT_BASE + 8*4);
    char normal[4096],derived[4096];
    /* loadefs retains its historical two-byte EOF truncation. */
    snprintf(normal,sizeof(normal),"%send\n\n\n",source);
    snprintf(derived,sizeof(derived),"%sactor 1001 10 A M 0\n move M 0 M\n"
        " ifp 1 A { break }\nenda\ndefine SCRATCH A\nend\n\n\n",source);
    write_text("normal.con",normal);
    write_text("derived.con",derived);
    write_text("short.con","action NEW 0 0 0 0 0\nend\n\n\n");
    write_text("outer.con","include inner.con\ndefine AGAIN_A ALIAS_A\n");
    write_text("inner.con","define AGAIN_S ALIAS_S\nstate NESTED\n state AGAIN_S\nends\n");
}
#endif
static void select_fixture(const char *name)
{
    FILE *file=ld_fopen(name,"rb"); char text[8192];
    check(file!=NULL,"read fixture");
    size_t length=fread(text,1,sizeof(text)-1,file);
    check(!ferror(file) && feof(file),"read complete fixture"); fclose(file);
    text[length]=0; write_text("game.con",text);
}
static void snapshot(const char *name)
{
    char path[64];
#ifdef LD_CON_TEST_BASELINE
    snprintf(path,sizeof(path),"baseline-%s.json",name);
#else
    snprintf(path,sizeof(path),"native-%s.json",name);
#endif
    FILE *file=ld_fopen(path,"wb"); check(file!=NULL,"create image observation");
    check(ld_con_ref_fits(ld_con_emission, 0), "valid final emission cursor");
    fprintf(file,"{\"semantic_version\":%d,\"base\":%" PRIu32 ",\"cursor\":%" PRIu32 ",\"words\":[",
            LD_CON_SEMANTIC_VERSION,ld_con_reference_base(),ld_con_emission-1);
    for (uint32_t i=0; i<LD_CON_SCRIPT_WORDS; ++i) {
        ld_con_value observed;
        const ld_con_value type=ld_con_compiled_metadata()->words[i];
        int result=ld_con_observe_script_word(i,&observed);
        uint32_t raw=(uint32_t)script[i];
        check(result!=LD_CON_OBSERVATION_INVALID,"complete compiler metadata consistency");
#ifndef LD_CON_TEST_BASELINE
        check(observed.kind==type.kind && observed.value==
              (type.kind==LD_CON_SCRIPT_REFERENCE ? type.value : raw),
              "observation contains the tag and index or exact numeric bits");
#endif
        fprintf(file,"%s[%" PRIu32 ",%" PRIu32 ",%" PRIu32 ",%d]",
                i?",":"",raw,type.kind,type.value,result);
    }
    fprintf(file,"],\"actor_roots\":[");
    for (unsigned i=0; i<LD_CON_ACTOR_TILES; ++i) {
        ld_con_ref root = ld_con_actor_roots[i];
        uint32_t raw = root ? ld_con_reference_bits(root-1) : 0;
        fprintf(file,"%s[%" PRIu32 ",%" PRIu32 "]",i?",":"",raw,root);
    }
    fputs("]}\n",file); check(fclose(file)==0,"close image observation");
}

#ifndef LD_CON_TEST_BASELINE
static void check_state_cursor(void)
{
    write_text("game.con",
        "state INNER\n addscore 3\nends\n"
        /* INNER starts at word 1, so its reference ID and COUNT both
         * have payload 2. The alias must keep the distinction. */
        "define COUNT 2\ndefine ALIAS INNER\n"
        "state OUTER\n state ALIAS\n addscore COUNT\nends\n"
        "actor 1000\n ifskill 2 { state OUTER } else addscore 9\n"
        " addscore 1\nenda\nend\n\n\n");
    loadefs();
    for (unsigned skill = 1; skill <= 2; ++skill) {
        ps[0].skill = skill;
        ps[0].score = 0;
        killit_flag = 0;
        ld_con_instruction = ld_con_actor_roots[1000] + 4;
        unsigned steps = 0;
        while (!parse(0,0,0))
            check(++steps < 12, "state calls must return to their caller");
        check(ps[0].score == (skill == 1 ? 6u : 10u), "nested state return and both branch arms");
        check(script[ld_con_instruction-1] == CON_ENDA, "instruction cursor retains the stop word");
    }
    puts("nested state calls and both branch arms passed");
}

static void check_numeric_operands(void)
{
    uint32_t action_bits=LD_CON_HISTORICAL_SCRIPT_BASE+4;
    uint32_t move_bits=LD_CON_HISTORICAL_SCRIPT_BASE+6*4;
    char fixture[1024];
    snprintf(fixture,sizeof(fixture),
        "action A 0 1 1 1 1\nmove M 10 20\n"
        "define ACTION_BITS %" PRIu32 "\ndefine MOVE_BITS %" PRIu32 "\n"
        "actor 1000\n action A\n move M 0\n"
        " ifaction ACTION_BITS addscore 1\n ifmove MOVE_BITS addscore 2\n"
        " addscore A\n ifp 1 A addscore 4\n"
        " action ACTION_BITS\n move MOVE_BITS 0\n"
        " ifaction A addscore 32\n ifmove M addscore 64\n"
        " action 0\n move 0 8\n"
        " ifaction 0 addscore 8\n ifmove 0 addscore 16\nenda\nend\n\n\n",
        action_bits,move_bits);
    write_text("game.con",fixture);
    loadefs();
    sprite[0].picnum=1000;
    sprite[0].xvel=12;
    synctics=2;
    ps[0].score=0;
    execute(0,0,0);
    check(ps[0].score==action_bits+127,"numeric references, mixed flags and both directions of scalar/reference equality");
    check(sprite[0].lotag==0 && sprite[0].xvel==12 &&
          hittype[0][ACTOR_MOVE_COUNT]==0 && ld_actor_unresolved_count()==0,
          "null action and move skip frame and velocity updates");
    check(hittype[0][ACTOR_ACTION_PTR]==0 && hittype[0][ACTOR_MOVE_PTR]==0 &&
          ld_actor_cell_type(0,ACTOR_ACTION_PTR)->kind==LD_CON_SCALAR &&
          ld_actor_cell_type(0,ACTOR_MOVE_PTR)->kind==LD_CON_SCALAR,
          "action and move zero stores keep scalar provenance");

    LD_ACTOR_SCALAR(hittype[0][ACTOR_ACTION_PTR])=(int32_t)action_bits;
    execute(0,0,0);
    LD_ACTOR_SCALAR(hittype[0][ACTOR_MOVE_PTR])=(int32_t)move_bits;
    move_actor(0,0,0);
    check(sprite[0].lotag==0 && sprite[0].xvel==12 && ld_actor_unresolved_count()==2,
          "address-like scalar cells are diagnosed and treated as null on dereference");
    puts("numeric operands and action/move provenance passed");
}

static void check_bad_operand(const char *mode)
{
    if (!strcmp(mode,"state")) {
        char fixture[256];
        snprintf(fixture,sizeof(fixture),
            "state S\nends\ndefine BAD %" PRIu32 "\n"
            "actor 1000\n state BAD\nenda\nend\n\n\n",
            LD_CON_HISTORICAL_SCRIPT_BASE+4);
        write_text("game.con",fixture);
        loadefs();
        ld_con_instruction=ld_con_actor_roots[1000]+4;
    } else if (!strcmp(mode,"branch")) {
        script[1]=CON_ELSE;
        script[2]=(int32_t)ld_con_reference_bits(3);
        script[3]=CON_ENDS;
        ld_con_instruction=2;
    } else {
        /* The opcode fits but its following operand does not. */
        script[LD_CON_SCRIPT_WORDS-1]=!strcmp(mode,"numeric") ? CON_ADDHEALTH : CON_ELSE;
        ld_con_instruction=LD_CON_SCRIPT_WORDS;
    }
    parse(0,0,0);
    check(0,"malformed interpreter operand was not rejected");
}
#endif

int main(int argc,char **argv)
{
    check(argc==3 || argc==4,"assets and test directory required");
    ld_runtime_init(); check(ld_platform_init(argv[1],argv[2],1)==0,"platform setup");
    init_bootleg_cache();
    if (argc==4) {
        int words=!strcmp(argv[3],"words");
        int labels=!strcmp(argv[3],"labels");
        int full=!strcmp(argv[3],"full");
#ifndef LD_CON_TEST_BASELINE
        if (!words && !labels && !full)
            check_bad_operand(argv[3]);
#endif
        check(words || labels || full,"unknown test mode");
        FILE *file=ld_fopen("game.con","wb"); check(file!=NULL,"create capacity fixture");
        if (words || full) {
            fputs("actor 1000\n",file);
            unsigned commands=full ? (LD_CON_SCRIPT_WORDS-6)/2 : 4000;
            for (unsigned i=0; i<commands; ++i) fputs("addscore 1\n",file);
            fputs(full ? "enda\n\n\n" : "enda\nend\n\n\n",file);
        } else {
            for (unsigned i=0; i<LD_CON_LABELS+1; ++i) fprintf(file,"define LABEL%u 0\n",i);
            fputs("end\n\n\n",file);
        }
        check(fclose(file)==0,"close capacity fixture");
        loadefs(); check(full,"capacity overflow was not rejected");
        check(ld_con_emission==LD_CON_SCRIPT_WORDS+1,"compiler supports a full buffer");
        snapshot("full");
    } else {
#ifndef LD_CON_TEST_BASELINE
        prepare_fixtures();
#endif
        ld_unlink("game.con");
        loadefs(); snapshot("original");
        const char *names[]={"normal","derived","short"};
        for (unsigned i=0; i<3; ++i) {
            char name[32]; snprintf(name,sizeof(name),"%s.con",names[i]);
            select_fixture(name); loadefs(); snapshot(names[i]);
        }
#ifndef LD_CON_TEST_BASELINE
        check_state_cursor();
        check_numeric_operands();
#endif
    }
    ld_platform_shutdown(); ld_runtime_shutdown();
    puts("CON compiler image observations complete");
    return 0;
}
