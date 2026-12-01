/* Product save/load entry points and deterministic continuation in a second process. */
#include "ld_platform.h"
#include "../engine/build.h"
#include "records.h"
#include "game.h"
#include "ld_actor_state.h"
#include "ld_animation.h"
#include "ld_con_ref.h"
#include "ld_game.h"
#include "ld_runtime.h"
#include "ld_savegame.h"

int ld_sound_enabled;
extern struct player_struct ps[17];
extern struct user_defs ud;
extern long lockclock, current_menu;
extern ld_quote_source user_quote_source;
extern short user_quote_time;
extern unsigned char typemessage[80], typemessageleng;
extern void displayrooms(short player);
extern void displaystatus(short player);
extern void displayweapon(short player);

static void check(int condition, const char *message)
{
    if (!condition) {
        fprintf(stderr, "native save test: %s\n", message);
        exit(1);
    }
}

static void step(unsigned tick)
{
    uint8_t command[8] = {0, 0, 0, 4, 0, 0, 0, 0};
    if (tick % 13 < 7)
        command[0] = 11;
    if (tick % 17 < 5)
        command[2] = (uint8_t)-5;
    if (tick % 11 < 5)
        command[4] |= SB_FIRE;
    if (tick == 8 || tick == 26)
        command[4] |= SB_OPEN;
    if (tick == 10 || tick == 33)
        command[4] |= SB_JUMP;
    totalclock += command[3];
    displayrooms(0);
    displayweapon(0);
    displaystatus(0);
    operatefta(0);
    ld_game_simulate_step(command);
}

static void start_fixture(void)
{
    ld_game_start(0, 0, 1);
    /* A real actor header with action/move references, plus a real moving
     * world field that is still active when the checkpoint is taken. */
    short sect = ps[0].cursectnum;
    short row = EGS(sect, ps[0].posx+256, ps[0].posy, ps[0].posz,
                    0, 1820, 0, 16, 16, 0, 0, 0, -1, STAT_ACTOR);
    check(row >= 0 && ld_actor_cell_type(row, 4)->kind == LD_CON_SCRIPT_REFERENCE,
          "active script reference fixture");
    check(setanimation(sect, ld_sector_ref(sect, LD_WORLD_CEILING_Z),
                       sector[sect].ceilingz-8192, 7) >= 0, "active animation fixture");
}

static void check_checkpoint(void)
{
    unsigned references = 0;
    for (unsigned j = 0; j < MAXSPRITES; ++j)
        if (sprite[j].statnum == STAT_ACTOR &&
            ld_actor_cell_type(j, 4)->kind == LD_CON_SCRIPT_REFERENCE)
            ++references;
    check(references > 0 && ld_con_instruction != LD_CON_NULL, "checkpoint has active CON");
    check(animatecnt > 0 && ld_animation_target(0).object == LD_WORLD_SECTOR,
          "checkpoint has active animation");
    check(ps[0].music == ld_environment_music(7) && user_quote_source == LD_QUOTE_TYPED_MESSAGE,
          "checkpoint preserved song and chat IDs");
    check(totalclock > 0 && lockclock > 0, "checkpoint has advanced clocks");
}

static void record_state(const char *user, const char *label, unsigned tick)
{
    /* Capture the full canonical state after each command. File names remain
     * inside the harness profile and use the real product write path. */
    char source[4096], dest[4096];
    check(ld_savegame_write(7), ld_savegame_error());
    check(snprintf(source, sizeof(source), "%s/SAVE___8.LDS", user) < (int)sizeof(source), "source path");
    check(snprintf(dest, sizeof(dest), "%s/%s-%03u.lds", user, label, tick) < (int)sizeof(dest), "trace path");
    check(rename(source, dest) == 0, "retain recorded state");
}

int main(int argc, char **argv)
{
    enum { PREFILL = 24, FOLLOW = 40 };
    check(argc == 4 || argc == 5, "usage: native-save <assets> <profile> <save|load|reject> [diagnostic]");
    ld_runtime_init();
    check(ld_platform_init(argv[1], argv[2], 1) == 0, "initialize profile");
    check(ld_game_init() == 0, "initialize game");
    ud.debug = 1;  /* Direct entry into a level skips the interactive bonus screen. */

    if (!strcmp(argv[3], "save")) {
        start_fixture();
        for (unsigned i = 0; i < PREFILL; ++i)
            step(i);
        ps[0].music = ld_environment_music(7);
        user_quote_source = LD_QUOTE_TYPED_MESSAGE;
        user_quote_time = 16;
        memcpy(typemessage, "checkpoint", sizeof("checkpoint"));
        typemessageleng = sizeof("checkpoint") - 1;
        check_checkpoint();
        ps[0].gm |= MODE_MENU;
        saveplayer(0);
        check(!*ld_savegame_error(), ld_savegame_error());
        saveplayer(0);
        check(!*ld_savegame_error(), "atomic slot replacement");
        ps[0].gm &= ~MODE_MENU;
    } else if (!strcmp(argv[3], "load")) {
        check(numsectors == 0, "fresh process has no level");
        loadplayer(0);
        check(!*ld_savegame_error(), ld_savegame_error());
        check_checkpoint();
    } else {
        check(argc == 5 && !strcmp(argv[3], "reject"), "invalid test operation");
        start_fixture();
        step(0);
        current_menu = 138;
        ps[0].gm |= MODE_MENU;
        record_state(argv[2], "before", 0);
        loadplayer(0);
        check(strstr(ld_savegame_error(), argv[4]) != NULL, "expected precise rejection");
        check(ps[0].gm == (MODE_GAME | MODE_MENU) && current_menu == 138, "menu remained open");
        record_state(argv[2], "after", 0);
        ld_platform_shutdown();
        ld_runtime_shutdown();
        return 0;
    }

    printf("%s checkpoint: script address %p, %d active animations\n",
           argv[3], (void *)script, (int)animatecnt);
    record_state(argv[2], argv[3], 0);
    for (unsigned i = 0; i < FOLLOW; ++i) {
        step(PREFILL+i);
        record_state(argv[2], argv[3], i+1);
    }
    ld_platform_shutdown();
    ld_runtime_shutdown();
    return 0;
}
