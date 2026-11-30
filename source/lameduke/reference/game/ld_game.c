#include "ld_platform.h"
#include "build_v5.h"
#include "game.h"
#include "ld_game.h"
#include "ld_clock.h"
#include "ld_render_effects.h"

extern void init_bootleg_cache(void);
extern void read_userdefs(void);
extern void loadefs(void);
extern void initmenus(void);
extern void initengine(void);
extern void initmultiplayers(unsigned char option, unsigned char rate);
extern void loadpics(char *filename);
extern void initlava(void);
extern void genspriteremaps(void);
extern void setgamemode(void);
extern void ld_audio_init(int enabled);
extern void pan3dsound(void);
extern void nonsharedkeys(void);
extern void menus(void);
extern void getinput(short player);
extern void keytimerstuff(void);
extern void sync(void);
extern void draw_pause_sign(void);
extern int strget(long x, long y, long shade, long limit);
extern void sendpacket(short player, unsigned char *buffer, short length);
extern unsigned char typemessage[], typemessageleng;
extern char tempbuf[];
extern volatile unsigned char keystatus[256];
extern long totalclock, lockclock;
extern short screenpeek, myconnectindex;
extern short connecthead, connectpoint2[], numplayers;
extern struct player_struct ps[17];
extern struct user_defs ud;
extern signed char syncvel[], syncsvel[], syncangvel[];
extern unsigned long syncbits[];
extern unsigned char synctics;
extern unsigned char option[];
extern long current_menu;
extern long reccnt, recstat;
extern char warp_on;
extern int ld_sound_enabled;
extern short menu_drag, menu_previous_buttons, menu_mouse;

static char ld_tiles_file[] = "tiles000.art";
static uint32_t live_clock;
static int live_clock_started;

volatile int ld_live_script_enabled;
uint32_t ld_live_script_time;

/* The validation driver queues SDL events at this input boundary. */
__attribute__((noinline)) void ld_live_script_input(void)
{
    ld_pump_events();
}

void ld_live_script_advance(unsigned ticks)
{
    ld_live_script_time += ticks;
    while (ticks--)
        ld_game_timer_tick();
    ld_live_script_input();
}

/* Losing native capture must not turn a held button into a menu selection.
 * Focused menus retain their original delayed button-release behavior. */
void ld_game_reset_mouse(void)
{
    menu_drag = menu_previous_buttons = menu_mouse = 0;
}

int ld_game_init(void)
{
    read_userdefs();
    /* checkcommandline() always clears quotes and warp_on before processing
       arguments. The native CLI has no /q option, so match its no-argument
       startup while retaining USERDEFS.TMP's persisted debug flag. */
    ud.quotes = 0;
    warp_on = 0;
    init_bootleg_cache();
    loadefs();
    initmenus();
    initengine();
    /* The native first milestone is single-player; SETUP.DAT remains readable
       for game settings while legacy serial/IPX selections stay disabled. */
    option[4] = option[5] = 0;
    initmultiplayers(0, 0);
    loadpics(ld_tiles_file);
    initlava();
    genspriteremaps();
    ld_audio_init(ld_sound_enabled);
    setgamemode();

    if (!ld_headless)
        inittimer();
    return 0;
}

void ld_game_start(uint8_t episode, uint8_t level, uint8_t skill)
{
    newgame(episode, level, skill);
    enterlevel(MODE_GAME);
}

void ld_game_start_demo(uint8_t episode, uint8_t level, uint8_t skill,
                        uint32_t input_count)
{
    newgame(episode, level, skill);
    enterlevel(MODE_DEMO);
    recstat = 2;
    reccnt = input_count ? (long)(input_count - 1) : 0;
}

/* Advance one attract or controlled-demo view at the original schedule. */
void ld_game_render_frame(void)
{
    short view = screenpeek;

    ld_pump_events();
    ld_view_set_ui(ld_view_demo_hud);
    ld_view_logical_frame(view);
    int presented = ld_view_present_requested(view);
    if (keystatus[1]) {
        keystatus[1] = 0;
        current_menu = 0;
        ps[myconnectindex].gm |= MODE_MENU;
    }
    if (ps[myconnectindex].gm & MODE_MENU) {
        ps[myconnectindex].gm &= ~MODE_TYPE;
        menus();
    }
    ld_view_camera_icon(presented || (ps[myconnectindex].gm & MODE_MENU));
    pan3dsound();
    ld_view_finish_page(presented || (ps[myconnectindex].gm & MODE_MENU));
}

/* playback() calls nonsharedkeys once before each catch-up/render iteration. */
void ld_game_demo_iteration(void)
{
    nonsharedkeys();
}

/* input = {forward, strafe, turn, tics, buttons[0..3]}, after the playback mask. */
void ld_game_simulate_step(const uint8_t input[8])
{
    syncvel[0] = (signed char)input[0];
    syncsvel[0] = (signed char)input[1];
    syncangvel[0] = (signed char)input[2];
    synctics = input[3];
    syncbits[0] = (unsigned long)input[4]
                | ((unsigned long)input[5] << 8)
                | ((unsigned long)input[6] << 16)
                | ((unsigned long)input[7] << 24);
    syncbits[0] &= ~0x180000UL;
    domovethings();
}

/* Live input uses one clock tic per callback, independently of the audio
 * backend. Controlled replay retains the original timerhandler. */
void ld_game_timer_tick(void)
{
    ++totalclock;
    keytimerstuff();
}

/* A restored session resumes pacing from its restored logical clocks. */
void ld_game_restart_live_clock(void)
{
    live_clock_started = 0;
}

static int live_gameplay_due(void)
{
    unsigned mode = ps[myconnectindex].gm;
    return (mode & MODE_GAME) && ((mode & MODE_MENU) ? numplayers >= 2 : numplayers < 2);
}

static void live_view_ui(short view)
{
    short p;

    if (ps[myconnectindex].gm & MODE_TYPE) {
        if (strget(10, 140, next_text_shade(), 79)) {
            tempbuf[0] = 4;
            for (p = 0; p < typemessageleng; ++p)
                tempbuf[p + 1] = typemessage[p];
            for (p = connecthead; p >= 0; p = connectpoint2[p])
                if (p != myconnectindex)
                    sendpacket(p, (unsigned char *)tempbuf, (short)(typemessageleng + 1));
            ps[myconnectindex].gm ^= MODE_TYPE;
        }
    }
    if (ud.gamepaused && ps[screenpeek].dimensionmode == 3)
        draw_pause_sign();
    if (live_gameplay_due())
        ld_view_player_hud(view);
}

/* One logical view per four-tic live update, before input and simulation. */
int ld_game_live_frame(void)
{
    if (!ld_live_script_enabled)
        ld_pump_events();
    if (!live_clock_started) { live_clock = (uint32_t)totalclock; live_clock_started = 1; }
    if (ld_live_script_enabled)
        ld_live_script_advance(LD_LIVE_TICS);
    if (!ld_live_clock_due((uint32_t)totalclock, &live_clock)) return 0;
    nonsharedkeys();
    short view = screenpeek;
    ld_view_set_ui(live_view_ui);
    ld_view_logical_frame(view);
    int presented = ld_view_present_requested(view);
    if (live_gameplay_due()) {
        if (numplayers < 2) {
            getinput(0);
            synctics = LD_LIVE_TICS;
            domovethings();
        } else {
            sync();
        }
        if (ps[myconnectindex].gm & MODE_EOL) {
            ps[myconnectindex].level++;
            enterlevel(MODE_GAME);
            ld_game_restart_live_clock();
            return 1;
        }
    }
    if (ps[myconnectindex].gm & MODE_MENU) {
        ps[myconnectindex].gm &= ~MODE_TYPE;
        menus();
        if (ps[myconnectindex].gm & MODE_DEMO) {
            ld_game_begin_attract();
            live_clock_started = 0;
            return 1;
        }
    }
    ld_view_finish_page(presented || (ps[myconnectindex].gm & MODE_MENU));
    pan3dsound();
    return 1;
}
