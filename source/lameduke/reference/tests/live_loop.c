/* Exercise the real native live-frame wrapper with stubbed game/platform
 * boundaries. The demo runner is deliberately not part of this harness. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "build_v5.h"
#include "ld_clock.h"
#include "ld_game.h"
#include "ld_render_effects.h"

struct player_struct ps[17];
struct user_defs ud;
volatile unsigned char keystatus[256];
signed char syncvel[17], syncsvel[17], syncangvel[17];
unsigned char synctics, option[8], typemessageleng;
unsigned long syncbits[17];
long totalclock, lockclock;
short screenpeek, myconnectindex, connecthead, connectpoint2[17], numplayers;
short menu_drag, menu_previous_buttons, menu_mouse;
unsigned char typemessage[256];
char tempbuf[256];
long current_menu, reccnt, recstat;
char warp_on;
int ld_sound_enabled, ld_headless;

static char calls[512];
static unsigned call_count, pumps, simulations, frames, menus_called;
static unsigned timer_key_calls;
static unsigned last_step_tics;
static unsigned attract_begins;
static int menu_result = -1;

static void mark(char call)
{
    if (call_count + 1 >= sizeof(calls)) {
        fputs("live-loop test call log overflow\n", stderr);
        exit(1);
    }
    calls[call_count++] = call;
    calls[call_count] = 0;
}

static void check(int ok, const char *message)
{
    if (!ok) {
        fprintf(stderr, "live-loop: %s\n", message);
        exit(1);
    }
}

void ld_pump_events(void) { ++pumps; mark('P'); }
void nonsharedkeys(void) { mark('N'); }
static void (*view_ui)(short);

void ld_view_set_ui(void (*update)(short)) { view_ui = update; }
void ld_view_logical_frame(short p)
{
    mark('R');
    if (view_ui)
        view_ui(p);
    view_ui = NULL;
}
int ld_view_present_requested(short p) { (void)p; return 1; }
void ld_view_player_hud(short p)
{
    if (ps[p].newowner >= 0) {
        mark('C');
    } else {
        mark('W');
        mark('S');
        mark('F');
    }
}
void ld_view_demo_hud(short p)
{
    if (ps[p].newowner >= 0 || ud.camerasprite == -1)
        ld_view_player_hud(p);
}
void ld_view_camera_icon(int presented)
{
    if (presented && ud.camerasprite >= 0)
        mark('O');
}
void nextpage(void);
void ld_view_finish_page(int presented)
{
    if (presented)
        nextpage();
}
void pan3dsound(void) { mark('A'); }
void menus(void)
{
    ++menus_called;
    mark('M');
    if (menu_result >= 0) {
        ps[myconnectindex].gm = menu_result;
        menu_result = -1;
    }
}
void getinput(short p)
{
    (void)p;
    /* Prove the wrapper overwrites elapsed/menu debt with one fixed step. */
    synctics = (unsigned char)(totalclock - lockclock);
    mark('I');
}
void keytimerstuff(void) { ++timer_key_calls; mark('K'); }
void domovethings(void)
{
    ++simulations;
    last_step_tics = synctics;
    lockclock += synctics;
    synctics = 0;
    mark('D');
}
void sync(void) { mark('Y'); }
int strget(long x, long y, long shade, long limit)
{ (void)x; (void)y; (void)shade; (void)limit; return 0; }
long next_text_shade(void) { return 0; }
void sendpacket(short p, unsigned char *data, short len)
{ (void)p; (void)data; (void)len; }
void draw_pause_sign(void) { mark('Q'); }
void playback(void) { mark('B'); }
void ld_game_begin_attract(void)
{
    ++attract_begins;
    totalclock = lockclock = 0; /* enterlevel(MODE_DEMO) rebase */
    mark('B');
}
void enterlevel(unsigned char mode) { (void)mode; }
void nextpage(void) { ++frames; mark('X'); }

/* Unused ld_game.c entry-point sections remain linkable on PE even with
 * function sections, so provide inert bootstrap stubs for their references. */
void read_userdefs(void) {}
void init_bootleg_cache(void) {}
void loadefs(void) {}
void initmenus(void) {}
void initengine(void) {}
void initmultiplayers(unsigned char mode, unsigned char rate) { (void)mode; (void)rate; }
void loadpics(char *name) { (void)name; }
void initlava(void) {}
void genspriteremaps(void) {}
void setgamemode(void) {}
void inittimer(void) {}
void ld_audio_init(int enabled) { (void)enabled; }
void newgame(unsigned char episode, unsigned char level, unsigned char skill)
{ (void)episode; (void)level; (void)skill; }

static void clear_log(void)
{
    call_count = 0;
    calls[0] = 0;
}

static void call_at(long ticks)
{
    totalclock = ticks;
}

int main(void)
{
    unsigned i;
    long before;

    memset(ps, 0, sizeof(ps));
    memset(&ud, 0, sizeof(ud));
    ps[0].gm = MODE_GAME;
    ps[0].newowner = -1;
    ud.camerasprite = -1;
    screenpeek = myconnectindex = 0;
    numplayers = 1;
    totalclock = lockclock = 0;

    menu_drag = 1; menu_previous_buttons = 2; menu_mouse = 1;
    ld_game_reset_mouse();
    check(menu_drag == 0 && menu_previous_buttons == 0 && menu_mouse == 0,
          "capture loss retained a held button or delayed menu click");

    clear_log(); call_at(0);
    check(ld_game_live_frame() == 0, "first clock sample rendered before four tics");
    check(strcmp(calls, "P") == 0, "not-due first poll should only pump events");
    for (i = 1; i < LD_LIVE_TICS; ++i) {
        clear_log(); call_at((long)i);
        check(ld_game_live_frame() == 0, "frame ran before four tics");
        check(strcmp(calls, "P") == 0, "not-due poll performed game/render work");
    }

    clear_log(); call_at(LD_LIVE_TICS);
    check(ld_game_live_frame() == 1, "fourth tic did not produce a live frame");
    check(strcmp(calls, "PNRWSFIDXA") == 0, "due frame call order changed");
    check(simulations == 1 && frames == 1 && last_step_tics == LD_LIVE_TICS,
          "due frame must pair exactly one fixed-tic simulation and render");

    clear_log();
    check(ld_game_live_frame() == 0, "repeat poll simulated without a new clock tick");
    check(strcmp(calls, "P") == 0, "repeat poll performed game/render work");
    check(simulations == 1 && frames == 1, "repeat poll changed simulation/frame counts");

    /* A late clock yields one paired fixed step per call until caught up. */
    for (i = 0; i < 4; ++i) {
        clear_log(); call_at(20);
        check(ld_game_live_frame() == 1, "late clock debt was not serviced");
        check(last_step_tics == LD_LIVE_TICS, "late clock produced a variable or zero-tic step");
        check(strcmp(calls, "PNRWSFIDXA") == 0, "late step was not paired with its render");
    }
    check(simulations == 5 && frames == 5 && lockclock == 20,
          "late clock should catch up in four paired steps");
    clear_log(); call_at(20);
    check(ld_game_live_frame() == 0, "late clock catch-up overshot its cursor");

    /* Menu frames consume clock debt but do not advance the single-player world. */
    ps[0].gm = MODE_GAME | MODE_MENU;
    for (long tick = 24; tick <= 40; tick += LD_LIVE_TICS) {
        clear_log(); call_at(tick);
        check(ld_game_live_frame() == 1, "menu frame was not paced");
        check(strcmp(calls, "PNRMXA") == 0, "menu frame order changed");
        check(simulations == 5 && menus_called > 0, "menu advanced the world or failed to draw");
    }
    ps[0].gm = MODE_GAME;
    clear_log(); call_at(40);
    check(ld_game_live_frame() == 0, "resuming at the menu clock accumulated elapsed debt");
    clear_log(); call_at(44);
    check(ld_game_live_frame() == 1 && last_step_tics == LD_LIVE_TICS,
          "resumed game did not use one fixed step");

    /* enterlevel resets totalclock; the wrapper rebases without a huge step. */
    clear_log(); call_at(0);
    check(ld_game_live_frame() == 0, "clock reset should rebase without rendering");
    for (i = 1; i < LD_LIVE_TICS; ++i) {
        clear_log(); call_at((long)i);
        check(ld_game_live_frame() == 0, "clock reset produced an early frame");
    }
    clear_log(); call_at(LD_LIVE_TICS);
    check(ld_game_live_frame() == 1 && last_step_tics == LD_LIVE_TICS,
          "clock reset failed to resume fixed-step updates");

    /* Signed long wraps, but the unsigned four-tic deadline remains valid. */
    clear_log(); call_at(-3L);
    check(ld_game_live_frame() == 0, "large clock discontinuity did not rebase");
    call_at(-2L); check(ld_game_live_frame() == 0, "wrap update ran early");
    call_at(-1L); check(ld_game_live_frame() == 0, "wrap update ran early");
    call_at(0L); check(ld_game_live_frame() == 0, "wrap update ran early");
    call_at(1L);
    check(ld_game_live_frame() == 1 && last_step_tics == LD_LIVE_TICS,
          "32-bit clock wrap lost the fixed-step deadline");

    /* Live timer ticks stay one clock tic and one key ramp even with MIDI on. */
    clear_log(); totalclock = 100; option[2] = 1;
    before = totalclock;
    i = timer_key_calls;
    ld_game_timer_tick();
    check(totalclock == before + 1, "live timer tick accelerated with MIDI enabled");
    check(timer_key_calls == i + 1, "live timer tick repeated the key ramp");
    check(strcmp(calls, "K") == 0, "live timer tick call order changed");

    /* The original Demo menu action must hand control to the incremental
       attract adapter instead of entering the blocking playback loop. */
    ps[0].gm = MODE_GAME | MODE_MENU;
    menu_result = MODE_DEMO;
    clear_log(); call_at(5);
    check(ld_game_live_frame() == 1, "Demo menu action did not return a transition frame");
    check(attract_begins == 1 && strcmp(calls, "PNRMB") == 0,
          "Demo menu did not begin attract mode in the original menu order");
    check(ps[0].gm == MODE_DEMO, "Demo menu result was lost during attract startup");

    /* The handoff rebases the live cursor after enterlevel resets both clocks. */
    ps[0].gm = MODE_GAME;
    i = simulations;
    clear_log(); call_at(0);
    check(ld_game_live_frame() == 0 && simulations == i && strcmp(calls, "P") == 0,
          "live cadence did not rebase after returning from attract setup");

    puts("LameDuke live-loop cadence checks passed");
    return 0;
}
