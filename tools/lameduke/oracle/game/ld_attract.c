/* Incremental driver for the original recorded attract demos. */
#include "ld_platform.h"
#include "build_v5.h"
#include "game.h"
#include "ld_game.h"

extern long totalclock, lockclock;
extern short myconnectindex;
extern struct player_struct ps[17];
extern signed char recsyncvel[16384], recsyncsvel[16384], recsyncangvel[16384];
extern unsigned long recsyncbits[16384];
extern unsigned char recsynctics[16384];
extern long reccnt, recstat;
extern void opendemoread(unsigned char slot);
extern void enterlevel(unsigned char mode);

static int attract_active;
static int attract_waiting_for_tic;
static int attract_restart_pending;
static unsigned char attract_next_demo;
static long attract_cursor;
static long attract_stored_count;
static long attract_outer_limit;

static void ld_attract_load_next_demo(void)
{
    unsigned char demo = attract_next_demo;

    opendemoread(demo);
    attract_next_demo++;
    if (attract_next_demo == 8)
        attract_next_demo = 0;

    enterlevel(MODE_DEMO);
    recstat = 2;
    attract_stored_count = reccnt;
    attract_outer_limit = reccnt - 1;
    reccnt--;
    attract_cursor = 0;
}

void ld_game_begin_attract(void)
{
    attract_active = 1;
    attract_waiting_for_tic = 0;
    attract_restart_pending = 0;
    attract_next_demo = 1;
    ld_attract_load_next_demo();
}

int ld_game_attract_active(void)
{
    return attract_active;
}

int ld_game_attract_frame(void)
{
    uint8_t input[8];
    long cursor;

    if (!attract_active)
        return 0;

    if (ld_live_script_enabled) {
        /* Drive the same one-draw-per-recorded-step schedule in both builds. */
        ld_live_script_advance(attract_waiting_for_tic ? (unsigned)(lockclock + 1 - totalclock) : 0);
        attract_waiting_for_tic = 0;
    } else if (attract_waiting_for_tic) {
        ld_pump_events();
        if (totalclock <= lockclock)
            return 0;
        attract_waiting_for_tic = 0;
    }

    /* playback() tests its N-1 outer limit after the inner clock drain. */
    if (attract_restart_pending || attract_cursor >= attract_outer_limit) {
        ld_attract_load_next_demo();
        attract_restart_pending = 0;
    }

    ld_game_demo_iteration();
    while (totalclock > lockclock && attract_cursor < attract_stored_count) {
        cursor = attract_cursor++;
        input[0] = (uint8_t)recsyncvel[cursor];
        input[1] = (uint8_t)recsyncsvel[cursor];
        input[2] = (uint8_t)recsyncangvel[cursor];
        input[3] = recsynctics[cursor];
        input[4] = (uint8_t)recsyncbits[cursor];
        input[5] = (uint8_t)(recsyncbits[cursor] >> 8);
        input[6] = (uint8_t)(recsyncbits[cursor] >> 16);
        input[7] = (uint8_t)(recsyncbits[cursor] >> 24);
        ld_game_simulate_step(input);
    }

    /* playback() renders only while the simulation clock has caught up. */
    if (totalclock > lockclock)
        return 0;

    ld_game_render_frame();
    attract_waiting_for_tic = 1;

    if (ps[myconnectindex].gm == MODE_END) {
        attract_active = 0;
    } else if (ps[myconnectindex].gm & MODE_GAME) {
        if (ps[myconnectindex].gm & MODE_DEMO) {
            attract_restart_pending = 1;
        } else {
            recstat = 0;
            attract_active = 0;
        }
    }

    return 1;
}
