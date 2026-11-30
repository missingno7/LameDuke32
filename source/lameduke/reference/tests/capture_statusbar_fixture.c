/* Capture-only scene fixtures for status bar, turret, and menu review. This is
 * linked as a standalone test harness, never into the game. */
#include "ld_platform.h"
#include "../engine/build.h"
#include "records.h"
#include "game.h"
#include "ld_game.h"
#include "ld_runtime.h"
#include "ld_actor_state.h"
#include <string.h>

int ld_sound_enabled;
extern struct player_struct ps[17];
extern struct user_defs ud;
extern void ld_timer_stop(void);
extern void vscrn(short);
extern int ld_save_screenshot(const char *);
extern void ld_audio_shutdown(void);
extern short insertsprite(short, short);
extern void spawn(long, short), animatesprites(short), drawmasks(void);
extern short camsprite;
extern void animatecamsprite(short);
extern long current_menu;
extern void menus(void);

int main(int argc, char **argv)
{
    if (argc != 5) return 2;
    ld_runtime_init();
    if (ld_platform_init(argv[1], argv[2], 1)) return 3;
    if (ld_game_init()) return 4;
    ud.debug = 1;
    ld_timer_stop();
    ld_game_start_demo(0, 0, 1, 0);
    ps[0].dimensionmode = 3;
    if (!strcmp(argv[4], "statusbar")) ps[0].screen_size = 0;
    vscrn(0);
    if (!strcmp(argv[4], "menu")) {
        ld_game_render_frame();
        current_menu = 0;
        ps[0].gm = MODE_MENU;
        menus();
    } else if (!strcmp(argv[4], "camera")) {
        short screen = insertsprite(0, 0), camera = insertsprite(0, 0);
        if (screen < 0 || camera < 0) return 6;
        sprite[screen].x = 1024; sprite[screen].y = 0; sprite[screen].z = -4096;
        sprite[screen].picnum = 265; sprite[screen].xrepeat = sprite[screen].yrepeat = 32;
        sprite[screen].owner = camera; sprite[screen].extra = 100; sprite[screen].sectnum = 0;
        sprite[camera].x = 0; sprite[camera].y = 0; sprite[camera].z = -8192;
        sprite[camera].picnum = 1408; sprite[camera].ang = 512; sprite[camera].owner = -1;
        sprite[camera].extra = 100; sprite[camera].sectnum = 0;
        hittype[screen][0] = 11;
        camsprite = screen;
        animatecamsprite(0);
        ld_game_render_frame();
    } else if (!strcmp(argv[4], "turret")) {
        short i = insertsprite(0, 0);
        if (i < 0) return 6;
        sprite[i].x = 1024; sprite[i].y = 0; sprite[i].z = -4096;
        sprite[i].picnum = 930; sprite[i].xrepeat = sprite[i].yrepeat = 32;
        sprite[i].owner = -1; sprite[i].extra = 100; sprite[i].sectnum = 0;
        spawn(-1, i);
        sprite[i].xrepeat = sprite[i].yrepeat = 32;
        drawrooms(ps[0].posx, ps[0].posy, ps[0].posz, ps[0].ang,
                  ps[0].horiz, ps[0].cursectnum);
        spritesortcnt = 1; thesprite[0] = i; spritepicnum[0] = sprite[i].picnum;
        animatesprites(0); drawmasks();
    } else {
        ld_game_render_frame();
    }
    if (ld_save_screenshot(argv[3])) return 5;
    ld_audio_shutdown();
    ld_platform_shutdown();
    ld_runtime_shutdown();
    return 0;
}
