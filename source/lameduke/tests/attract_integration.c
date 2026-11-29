/* Exercise the original attract/menu/game loop against real game assets.
 * Inputs are injected at the native scan-code boundary; menus and gameplay
 * handlers themselves are the linked game implementations. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ld_platform.h"
#include "build_v5.h"
#include "game.h"
#include "ld_game.h"
#include "ld_runtime.h"

enum {
    ATTRACT_FRAME_LIMIT = 10000,
    ATTRACT_TICK_LIMIT = 100000,
    ATTRACT_CALLS_PER_FRAME_LIMIT = 32768,
    LIVE_CALLS_PER_FRAME_LIMIT = 1024,
    KEY_ESCAPE = 0x01,
    KEY_ENTER = 0x1c,
    KEY_Q = 0x10,
    KEY_UP = 0x48,
    KEY_DOWN = 0x50,
    MENU_MAIN = 0,
    MENU_EPISODE = 1,
    MENU_SKILL = 2,
    MENU_PAUSE = 100,
};

extern struct player_struct ps[17];
extern struct user_defs ud;
extern volatile unsigned char keystatus[256];
extern long current_menu, totalclock, lockclock, reccnt, recstat;
extern short menu_y;
extern int ld_sound_enabled;
extern void ld_audio_shutdown(void);

int ld_sound_enabled = 0;

static unsigned attract_frames;
static unsigned attract_ticks;
static unsigned live_frames;
static int platform_initialized;

static void cleanup(void)
{
    if (!platform_initialized)
        return;
    ld_audio_shutdown();
    ld_platform_shutdown();
    ld_runtime_shutdown();
    platform_initialized = 0;
}

static void fail(const char *message)
{
    fprintf(stderr, "attract integration: %s\n", message);
    cleanup();
    exit(1);
}

static void require(int condition, const char *message)
{
    if (!condition)
        fail(message);
}

static void read_demo_header(const char *name, unsigned char header[3])
{
    FILE *file = fopen(name, "rb");
    require(file != NULL, "cannot open attract DMO through the configured data root");
    require(fread(header, 1, 3, file) == 3, "attract DMO header is truncated");
    fclose(file);
}

static int current_demo_matches(const unsigned char header[3])
{
    return ps[0].volume == header[0] && ps[0].level == header[1] &&
           ps[0].skill == header[2];
}

/* Run the real attract adapter until one original render boundary occurs.
 * Clock delivery stays controlled, so no wall-clock wait or desktop input is
 * involved. The larger call budget accommodates zero-tic DMO records. */
static void next_attract_frame(void)
{
    unsigned calls;

    require(ld_game_attract_active(), "attract driver became inactive unexpectedly");
    require(attract_frames < ATTRACT_FRAME_LIMIT, "attract frame safety limit exceeded");
    for (calls = 0; calls < ATTRACT_CALLS_PER_FRAME_LIMIT; ++calls) {
        if (ld_game_attract_frame()) {
            ++attract_frames;
            return;
        }
        require(attract_ticks < ATTRACT_TICK_LIMIT, "attract clock safety limit exceeded");
        ld_game_timer_tick();
        ++attract_ticks;
    }
    fail("attract frame did not reach a render boundary within its call budget");
}

static void press_attract_key(unsigned scan)
{
    keystatus[scan] = 1;
    next_attract_frame();
}

static void ensure_attract_menu_page(int page)
{
    if ((current_menu & 127) != page)
        next_attract_frame();
    require((current_menu & 127) == page, "unexpected attract menu page");
    require((ps[0].gm & MODE_MENU) != 0, "menu page is not active in game mode");
}

static int menu_row(int base_y)
{
    return ((int)menu_y - base_y) / 16 + 1;
}

static void move_menu_down_to_row(int page, int base_y, int row, int lines,
                                  int in_attract)
{
    int attempts;

    require((current_menu & 127) == page, "menu navigation on the wrong page");
    for (attempts = 0; attempts < lines + 2; ++attempts) {
        if (menu_row(base_y) == row)
            return;
        if (in_attract)
            press_attract_key(KEY_DOWN);
        else {
            keystatus[KEY_DOWN] = 1;
            /* A due native live frame runs the actual gameplay and menus. */
            for (unsigned calls = 0; calls < LIVE_CALLS_PER_FRAME_LIMIT; ++calls) {
                if (ld_game_live_frame()) {
                    ++live_frames;
                    break;
                }
                ld_game_timer_tick();
                if (calls + 1 == LIVE_CALLS_PER_FRAME_LIMIT)
                    fail("live menu frame did not reach its clock deadline");
            }
        }
        require((current_menu & 127) == page, "menu page changed during arrow navigation");
    }
    fail("keyboard navigation did not reach the requested menu row");
}

static void press_live_key(unsigned scan)
{
    unsigned calls;

    keystatus[scan] = 1;
    for (calls = 0; calls < LIVE_CALLS_PER_FRAME_LIMIT; ++calls) {
        if (ld_game_live_frame()) {
            ++live_frames;
            return;
        }
        ld_game_timer_tick();
    }
    fail("live game frame did not reach its clock deadline");
}

static void enter_menu_choice_attract(void)
{
    press_attract_key(KEY_ENTER);
}

static void enter_menu_choice_live(void)
{
    press_live_key(KEY_ENTER);
}

int main(int argc, char **argv)
{
    unsigned char demo1[3], demo2[3];
    unsigned initial_frames;

    if (argc != 3) {
        fputs("usage: attract-integration <assets-dir> <fresh-userdir>\n", stderr);
        return 2;
    }
    ld_runtime_init();
    if (ld_platform_init(argv[1], argv[2], 1) != 0) {
        ld_runtime_shutdown();
        fputs("attract integration: native headless platform initialization failed\n", stderr);
        return 1;
    }
    platform_initialized = 1;
    ld_sound_enabled = 0;
    require(ld_game_init() == 0, "native game initialization failed");
    ud.debug = 1; /* Entering the selected episode must not show the bonus screen. */
    ld_timer_stop();

    read_demo_header("MYDEMO_1.DMO", demo1);
    read_demo_header("MYDEMO_2.DMO", demo2);
    require(ld_game_attract_active() == 0, "attract session started before explicit default dispatch");
    ld_game_begin_attract();
    require(ld_game_attract_active(), "default startup did not activate the attract loop");
    require(current_demo_matches(demo1), "default attract startup did not select MYDEMO_1.DMO header values");
    require(ps[0].gm == MODE_DEMO, "default attract startup did not enter MODE_DEMO");
    require(recstat == 2 && reccnt > 0, "default attract DMO playback state was not initialized");

    /* The initial selection must naturally reach demo 2 before menu input. */
    initial_frames = attract_frames;
    while (!current_demo_matches(demo2)) {
        next_attract_frame();
        require(attract_frames - initial_frames < ATTRACT_FRAME_LIMIT,
                "demo 1 did not roll over to demo 2 within the frame budget");
        require(ps[0].gm == MODE_DEMO, "demo rollover left MODE_DEMO");
    }
    require(attract_frames - initial_frames < ATTRACT_FRAME_LIMIT,
            "demo 1 to demo 2 rollover exceeded the safety budget");

    /* Esc opens the real menu from playback; keyboard navigation selects the
     * actual new-game, episode, and skill handlers. */
    press_attract_key(KEY_ESCAPE);
    require((ps[0].gm & MODE_MENU) != 0, "Escape did not open the attract main menu");
    ensure_attract_menu_page(MENU_MAIN);
    move_menu_down_to_row(MENU_MAIN, 46, 1, 8, 1);
    enter_menu_choice_attract();
    require((current_menu & 127) == MENU_EPISODE, "Begin a New Game did not open the episode page");
    next_attract_frame(); /* Initialize the episode page's original cursor. */
    ensure_attract_menu_page(MENU_EPISODE);
    move_menu_down_to_row(MENU_EPISODE, 40, 1, 5, 1);
    enter_menu_choice_attract();
    require((current_menu & 127) == MENU_SKILL, "episode selection did not open the skill page");
    next_attract_frame(); /* Initialize the skill page's original cursor. */
    ensure_attract_menu_page(MENU_SKILL);
    move_menu_down_to_row(MENU_SKILL, 40, 1, 5, 1);
    enter_menu_choice_attract();
    require(!ld_game_attract_active(), "starting a game left the attract loop active");
    require(ps[0].gm == MODE_GAME, "skill selection did not enter MODE_GAME");
    require(ps[0].volume == 0 && ps[0].level == 0 && ps[0].skill == 0,
            "new game did not retain the chosen episode and skill");
    require(ud.debug == 1, "debug setting changed during the real menu path");

    /* Seed the live wrapper's clock, then open the real pause menu with Esc. */
    (void)ld_game_live_frame();
    press_live_key(KEY_ESCAPE);
    require((ps[0].gm & (MODE_GAME | MODE_MENU)) == (MODE_GAME | MODE_MENU),
            "live Escape did not open the pause menu");
    require((current_menu & 127) == MENU_PAUSE, "live Escape did not select the pause menu page");
    move_menu_down_to_row(MENU_PAUSE, 40, 6, 6, 0);
    enter_menu_choice_live();
    require(ld_game_attract_active(), "Quit to Main Menu did not reenter attract playback");
    require(ps[0].gm == MODE_DEMO, "Quit to Main Menu did not restore MODE_DEMO");
    require(current_demo_matches(demo1), "return to main menu did not restart MYDEMO_1.DMO");

    press_attract_key(KEY_ESCAPE);
    ensure_attract_menu_page(MENU_MAIN);
    press_attract_key(KEY_Q);
    require(!ld_game_attract_active(), "Q from the real menu did not end attract playback");
    require(ps[0].gm == MODE_END, "Q from the real menu did not enter MODE_END");

    printf("attract integration passed: demo1->demo2, new-game menus, live pause/menu return, Q exit (%u attract frames, %u live frames)\n",
           attract_frames, live_frames);
    cleanup();
    return 0;
}
