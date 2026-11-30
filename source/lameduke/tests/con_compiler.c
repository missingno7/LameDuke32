/* The real compiler and cache, linked from common game objects. A second
 * executable substitutes only the preceding committed compiler object. */
#include "ld_platform.h"
#include "ld_runtime.h"
#include "gamedef.h"

extern void init_bootleg_cache(void);
int ld_sound_enabled;
/* Acknowledge the historical compiler's warning prompt without desktop input.
 * The real compiler, lexer, include loader and resulting words are unchanged. */
int __wrap_ld_getch(void) { return ' '; }

static void check(int condition, const char *message)
{
    if (!condition) { fprintf(stderr,"CON compiler: %s\n",message); exit(1); }
}
#ifdef LD_CON_TEST_BASELINE
long *actorscrptr[MAXTILES], *parsing_actor, *insptr, *scriptptr, *labelcode;

/* New game objects refer to the metadata API, which the preceding compiler
 * did not provide. The compile-only oracle must never execute those consumers. */
const ld_con_metadata *ld_con_compiled_metadata(void)
{
    check(0,"baseline compiler oracle unexpectedly entered a metadata consumer");
    return NULL;
}
int ld_con_observe_script_word(uint32_t index, ld_con_value *out)
{
    (void)index; (void)out;
    check(0,"baseline compiler oracle unexpectedly observed native metadata");
    return LD_CON_OBSERVATION_INVALID;
}
#endif
static void write_text(const char *name, const char *text)
{
    FILE *file=ld_fopen(name,"wb");
    check(file && fwrite(text,1,strlen(text),file)==strlen(text),"write fixture");
    check(fclose(file)==0,"close fixture");
}
static void prepare_fixtures(void)
{
    char source[4096];
    snprintf(source,sizeof(source),
        "state EARLY\n ifrnd 128 { break }\nends\n"
        "action A 0 1 1 1 1\nmove M 10 20\n"
        "define ALIAS_A A\ndefine COLLISION %ld\n"
        "state S\n ifrnd 10 { action ALIAS_A } else move M 0\nends\n"
        "define ALIAS_S S\ninclude outer.con\n"
        "actor 1000 25 ALIAS_A M 0\n state ALIAS_S\n action ALIAS_A\n"
        " ifaction ALIAS_A { move M 0 }\n ifmove M { action A }\n"
        " ifp 1 2 { addscore COLLISION }\nenda\n",
        (long)(int32_t)(uintptr_t)(script+8));
    char normal[4096],derived[4096];
    /* loadefs retains its historical two-byte EOF truncation. */
    snprintf(normal,sizeof(normal),"%send\n\n\n",source);
    snprintf(derived,sizeof(derived),"%sactor 1001 10 A M 0\n move M 0 M\n"
        " ifp 1 A { break }\nenda\nend\n\n\n",source);
    write_text("normal.con",normal);
    write_text("derived.con",derived);
    write_text("short.con","action NEW 0 0 0 0 0\nend\n\n\n");
    write_text("outer.con","include inner.con\ndefine AGAIN_A ALIAS_A\n");
    write_text("inner.con","define AGAIN_S ALIAS_S\nstate NESTED\n state AGAIN_S\nends\n");
}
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
#ifdef LD_CON_TEST_BASELINE
    unsigned long cursor = (unsigned long)(scriptptr - script);
#else
    check(ld_con_ref_fits(ld_con_emission, 0), "valid final emission cursor");
    unsigned long cursor = ld_con_emission - 1;
#endif
    fprintf(file,"{\"semantic_version\":%d,\"base\":%lu,\"cursor\":%lu,\"words\":[",
            LD_CON_SEMANTIC_VERSION,(unsigned long)(uintptr_t)script,cursor);
    for (uint32_t i=0; i<LD_CON_SCRIPT_WORDS; ++i) {
        fprintf(file,"%s[%lu",i?",":"",(unsigned long)(uint32_t)script[i]);
#ifndef LD_CON_TEST_BASELINE
        ld_con_value observed;
        const ld_con_value type=ld_con_compiled_metadata()->words[i];
        int result=ld_con_observe_script_word(i,&observed);
        check(result!=LD_CON_OBSERVATION_INVALID,"complete compiler metadata consistency");
        fprintf(file,",%lu,%lu,%d",(unsigned long)type.kind,(unsigned long)type.value,result);
#endif
        fputs("]",file);
    }
    fprintf(file,"],\"actor_roots\":[");
    for (unsigned i=0; i<MAXTILES; ++i) {
#ifdef LD_CON_TEST_BASELINE
        const long *root = actorscrptr[i];
#else
        const long *root = ld_con_actor_header(i);
#endif
        fprintf(file,"%s%lu",i?",":"",(unsigned long)(uintptr_t)root);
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
#endif

int main(int argc,char **argv)
{
    check(argc==3 || argc==4,"assets and test directory required");
    ld_runtime_init(); check(ld_platform_init(argv[1],argv[2],1)==0,"platform setup");
    init_bootleg_cache();
    if (argc==4) {
        FILE *file=ld_fopen("game.con","wb"); check(file!=NULL,"create capacity fixture");
        if (!strcmp(argv[3],"words")) {
            fputs("actor 1000\n",file);
            for (unsigned i=0; i<4000; ++i) fputs("addscore 1\n",file);
            fputs("enda\nend\n\n\n",file);
        } else {
            for (unsigned i=0; i<LD_CON_LABELS+1; ++i) fprintf(file,"define LABEL%u 0\n",i);
            fputs("end\n\n\n",file);
        }
        check(fclose(file)==0,"close capacity fixture");
        loadefs(); check(0,"capacity overflow was not rejected");
    }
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
#endif
    ld_platform_shutdown(); ld_runtime_shutdown();
    puts("CON compiler image observations complete");
    return 0;
}
