#include "game_engine.h"
#include "keyboard.h"
#include "osd.h"
#include "timer.h"

#include "config.h"
#include "demo.h"
#include "input.h"
#include "menus.h"
#include "osdcmds.h"
#include "view.h"


namespace lameduke
{
#include "game.h"
#include "ld_game.h"
#include "ld_audio.h"
#include "ld_render_effects.h"
#include "ld_savegame.h"

extern unsigned char typemessage[], typemessageleng;
extern char tempbuf[];
extern volatile unsigned char keystatus[256];
extern int32_t totalclock, lockclock;
extern short screenpeek, myconnectindex;
extern short connecthead, connectpoint2[], numplayers;
extern struct player_struct ps[17];
extern struct user_defs ud;
extern signed char syncvel[], syncsvel[], syncangvel[];
extern uint32_t syncbits[];
extern unsigned char synctics;
extern unsigned char option[];
extern int32_t current_menu;
extern int32_t reccnt, recstat;
extern char warp_on;
extern int ld_sound_enabled;
extern short menu_drag, menu_previous_buttons, menu_mouse;
extern signed char recsyncvel[], recsyncsvel[], recsyncangvel[];
extern unsigned char recsynctics[];
extern uint32_t recsyncbits[];
extern char score_names[12][33];
extern const char *userMapFile;
unsigned ld_load_attract_demo(unsigned slot);

// Set only by the native validation driver. This clock is independent of
// time spent in the debugger, the window system, or the renderer.
volatile int ld_live_script_enabled;
uint32_t ld_live_script_time;

__attribute__((noinline)) void ld_live_script_input()
{
    handleevents();
}

namespace
{
bool levelRequested;
bool levelFromMenu;
bool restoredView;
bool smokeTest;
int requestedDemo = -1;
int demoSmoothRatio = -1;

uint32_t liveNow()
{
    return ld_live_script_enabled ? ld_live_script_time : timer120();
}
}

static char ld_tiles_file[] = "tiles000.art";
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
    ld_demo_end_level();
    newgame(episode, level, skill);
    ld_demo_new_game();
    levelRequested = true;
}

void ld_game_start_from_menu(unsigned char skill)
{
    ld_game_start(ps[0].volume, 0, skill);
    levelFromMenu = true;
}

void ld_game_reset_restored_view()
{
    ld_view_reset_interpolations();
    restoredView = true;
}

void ld_game_play_demo(int slot)
{
    requestedDemo = slot;
}

bool ld_game_live_singleplayer()
{
    return numplayers == 1 && myconnectindex == 0 && !recstat &&
        (ps[0].gm & (MODE_GAME | MODE_DEMO | MODE_EOL | MODE_END)) == MODE_GAME &&
        !ld_bonus_active();
}

void ld_game_board_load_failed(const char *filename, const char *reason)
{
    LOG_F(ERROR, "Unable to load %s: %s.", filename, reason);
    auto basename = filename + strlen(filename);
    while (basename > filename && basename[-1] != '/' && basename[-1] != '\\')
        --basename;
    userMapFile = nullptr;
    ld_music_stop_song();
    ps[myconnectindex].gm = MODE_MENU;
    ps[screenpeek].cursectnum = -1;
    if (osd && (osd->flags & OSD_CAPTURE))
        OSD_HandleScanCode(sc_Escape, 1);
    ld_input_clear();
    Menu_Open(myconnectindex);
    Menu_ShowMapError(basename, reason);
}

void ld_game_start_demo(uint8_t episode, uint8_t level, uint8_t skill,
                        uint32_t input_count)
{
    newgame(episode, level, skill);
    enterlevel(MODE_DEMO);
    recstat = 2;
    reccnt = input_count ? (int32_t)(input_count - 1) : 0;
    ld_view_reset_interpolations();
}

void ld_game_set_demo_smoothratio(int ratio)
{
    demoSmoothRatio = ratio;
}

/* Advance one attract or controlled-demo view at the original schedule. */
void ld_game_render_frame(void)
{
    short view = screenpeek;

    ld_pump_events();
    ld_view_set_ui(ld_view_demo_hud);
    ld_view_logical_frame(view);
    int presented = 0;
    if (ld_render_presentation_enabled())
    {
        if (demoSmoothRatio >= 0)
        {
            ld_view_present_interpolated(view, demoSmoothRatio);
            presented = 1;
        }
        else
            presented = ld_view_present_requested(view);
    }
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
static void simulateDemoStep(const uint8_t input[8], bool interpolate)
{
    syncvel[0] = (signed char)input[0];
    syncsvel[0] = (signed char)input[1];
    syncangvel[0] = (signed char)input[2];
    synctics = input[3];
    syncbits[0] = (uint32_t)input[4]
                | ((uint32_t)input[5] << 8)
                | ((uint32_t)input[6] << 16)
                | ((uint32_t)input[7] << 24);
    syncbits[0] &= ~0x180000UL;
    if (interpolate)
        ld_view_update_interpolations(screenpeek);
    domovethings();
    if (interpolate)
        ld_view_finish_interpolations();
}

void ld_game_simulate_step(const uint8_t input[8])
{
    simulateDemoStep(input, demoSmoothRatio >= 0);
}

namespace
{
bool consoleOpen()
{
    return osd && (osd->flags & OSD_CAPTURE);
}

void liveHud(short view)
{
    if (ud.gamepaused && ps[view].dimensionmode == 3)
        draw_pause_sign();
    if (!(ps[myconnectindex].gm & MODE_MENU))
    {
        ld_view_player_hud(view);
        ld_input_draw_quote();
    }
    if (ps[myconnectindex].gm & MODE_TYPE)
        gametext(10, 140, typemessage, next_text_shade());
}

void readMessage()
{
    if (::keyGetState(sc_Escape) || ::keyGetState(sc_Enter) || ::keyGetState(sc_kpad_Enter))
    {
        ps[myconnectindex].gm &= ~MODE_TYPE;
        typemessageleng = 0;
        typemessage[0] = 0;
        ld_input_clear();
        return;
    }

    while (int const ch = KB_GetCh())
    {
        if (ch == 8 && typemessageleng > 0)
            --typemessageleng;
        if (ch >= 32 && ch < 127 && typemessageleng < 79)
            typemessage[typemessageleng++] = ch;
        typemessage[typemessageleng] = 0;
    }
}

/* Reference game.c:1633-1672. Keep the actual selection on Escape. */
void drawWarpFrame()
{
    ld_view_present(screenpeek);
    ld_render_set_presenting(1);
    if (ld_menu_take_key(MenuKey::PageUp)) ++ps[0].volume;
    if (ld_menu_take_key(MenuKey::PageDown)) --ps[0].volume;
    if (ld_menu_take_key(MenuKey::Up)) ++ps[0].level;
    if (ld_menu_take_key(MenuKey::Down)) --ps[0].level;
    ps[0].level &= 15;
    ps[0].volume &= 3;
    gametext(112, 50, "Warp Mode", 0);
    gametext(100, 69, "Episode", 0);
    gametext(100, 88, "Level", 0);
    gamenumber(210, 68, ps[0].volume + 1, 0);
    gamenumber(210, 87, ps[0].level + 1, 0);
    ld_render_set_presenting(0);
    nextpage();
}

void runQuitScores()
{
    if (ud.debug || (ps[myconnectindex].gm & MODE_DEMO))
        return;

    KB_FlushKeyboardQueue();
    short const row = newscore();
    uint32_t scoreClock = liveNow() - LD_LIVE_TICS;
    short shade = 0;
    auto scoreFrame = [&] {
        while (!quitevent)
        {
            handleevents();
            S_Poll();
            if (quitevent)
                break;
            unsigned steps = (liveNow() - scoreClock) / LD_LIVE_TICS;
            if (steps)
            {
                scoreClock += steps * LD_LIVE_TICS;
                do
                    shade = next_text_shade();
                while (--steps);
                ld_input_poll();
                if (ld_input_take_action(gamefunc_Screenshot))
                    ld_view_request_screenshot();
                videoClearScreen(0);
                ld_draw_high_scores(shade);
                return true;
            }
            idle_waitevent_timeout(1);
        }
        return false;
    };
    if (row >= 0)
    {
        while (scoreFrame())
        {
            ld_input_score_name(typemessage, typemessageleng, 31);
            keystatus[0x1c] = ::keyGetState(sc_Enter);
            keystatus[0x9c] = ::keyGetState(sc_kpad_Enter);
            bool const finished = getscorename(row, shade);
            keystatus[0x1c] = keystatus[0x9c] = 0;
            if (finished)
            {
                memcpy(score_names[row], typemessage, 31);
                break;
            }
            nextpage();
        }
    }

    while (scoreFrame())
    {
        nextpage();
        if (ld_input_keyboard_confirm())
            break;
    }
}

void pushSmokeKey(SDL_Scancode code, bool down)
{
    SDL_Event event = {};
    event.type = down ? SDL_KEYDOWN : SDL_KEYUP;
    event.key.state = down ? SDL_PRESSED : SDL_RELEASED;
    event.key.keysym.scancode = code;
    event.key.keysym.sym = SDL_GetKeyFromScancode(code);
    if (SDL_PushEvent(&event) != 1)
        ld_fatal("Could not inject smoke-test SDL key");
}

int SDLCALL filterSmokePointer(void *, SDL_Event *event)
{
    switch (event->type)
    {
        case SDL_MOUSEMOTION:
        case SDL_MOUSEBUTTONDOWN:
        case SDL_MOUSEBUTTONUP:
        case SDL_MOUSEWHEEL:
            return 0;
        default:
            return 1;
    }
}

struct SmokeRoute
{
    enum Phase
    {
        Attract, OpenMain, NewGame, DismissIntermission, StartMoving, MoveAndFire,
        Pause, WaitPaused, Resume, OpenConsole, Save, WaitClosed, Aim, StartWalking,
        VerifyPitch, OpenRestoreConsole, Restore, WaitRestored, OpenPause, InspectMenus, Quit, Done
    };

    struct MenuAction
    {
        MenuID_t page;
        SDL_Scancode key;
        unsigned presses = 1;
    };

    Phase phase = Attract;
    SDL_Scancode release = SDL_SCANCODE_UNKNOWN;
    unsigned action = 0, presses = 0, startStep = 0;
    int32_t x = 0, y = 0, savedX = 0, savedY = 0;
    int ammo = 0, angle = 0, horizon = 0, aimedHorizon = 0;
    int savedAmmo = 0, savedAngle = 0, savedHorizon = 0;

    void tap(SDL_Scancode key)
    {
        pushSmokeKey(key, true);
        release = key;
    }

    template <size_t N>
    bool navigate(MenuAction const (&actions)[N], unsigned mode)
    {
        if (action == N)
        {
            action = 0;
            return true;
        }

        auto const &next = actions[action];
        // A link publishes its ID before the legacy page initialization.
        if ((mode & MODE_MENU) && (current_menu & 128) && g_currentMenu == next.page &&
            appactive && !consoleOpen())
        {
            tap(next.key);
            if (++presses == next.presses)
            {
                presses = 0;
                ++action;
            }
        }
        return false;
    }

    bool advance(unsigned liveSteps)
    {
        auto const &player = ps[myconnectindex];
        if (release != SDL_SCANCODE_UNKNOWN)
        {
            pushSmokeKey(release, false);
            release = SDL_SCANCODE_UNKNOWN;
            return true;
        }

        // Every menu action waits for the page it targets. Key releases and
        // physical update counts keep the route independent of render speed.
        static constexpr MenuAction start[] = {
            {MENU_MAIN, SDL_SCANCODE_HOME}, {MENU_MAIN, SDL_SCANCODE_RETURN},
            {MENU_EPISODE, SDL_SCANCODE_HOME}, {MENU_EPISODE, SDL_SCANCODE_RETURN},
            {MENU_SKILL, SDL_SCANCODE_HOME}, {MENU_SKILL, SDL_SCANCODE_RETURN},
        };
        static constexpr MenuAction pages[] = {
            {MENU_MAIN_INGAME, SDL_SCANCODE_HOME}, {MENU_MAIN_INGAME, SDL_SCANCODE_DOWN, 2},
            {MENU_MAIN_INGAME, SDL_SCANCODE_RETURN}, {MENU_SAVE, SDL_SCANCODE_ESCAPE},
            {MENU_MAIN_INGAME, SDL_SCANCODE_HOME}, {MENU_MAIN_INGAME, SDL_SCANCODE_DOWN, 3},
            {MENU_MAIN_INGAME, SDL_SCANCODE_RETURN}, {MENU_LOAD, SDL_SCANCODE_ESCAPE},
            {MENU_MAIN_INGAME, SDL_SCANCODE_HOME}, {MENU_MAIN_INGAME, SDL_SCANCODE_DOWN, 4},
            {MENU_MAIN_INGAME, SDL_SCANCODE_RETURN},
            {MENU_OPTIONS, SDL_SCANCODE_HOME}, {MENU_OPTIONS, SDL_SCANCODE_RETURN},
            {MENU_VIDEOSETUP, SDL_SCANCODE_ESCAPE},
            {MENU_OPTIONS, SDL_SCANCODE_DOWN}, {MENU_OPTIONS, SDL_SCANCODE_RETURN},
            {MENU_SOUND, SDL_SCANCODE_ESCAPE},
            {MENU_OPTIONS, SDL_SCANCODE_DOWN}, {MENU_OPTIONS, SDL_SCANCODE_RETURN},
            {MENU_MOUSESETUP, SDL_SCANCODE_ESCAPE},
            {MENU_OPTIONS, SDL_SCANCODE_DOWN}, {MENU_OPTIONS, SDL_SCANCODE_RETURN},
            {MENU_JOYSTICKSETUP, SDL_SCANCODE_ESCAPE},
            {MENU_OPTIONS, SDL_SCANCODE_DOWN}, {MENU_OPTIONS, SDL_SCANCODE_RETURN},
            {MENU_KEYBOARDSETUP, SDL_SCANCODE_HOME}, {MENU_KEYBOARDSETUP, SDL_SCANCODE_RETURN},
            {MENU_KEYBOARDKEYS, SDL_SCANCODE_ESCAPE},
            {MENU_KEYBOARDSETUP, SDL_SCANCODE_ESCAPE}, {MENU_OPTIONS, SDL_SCANCODE_ESCAPE},
        };

        switch (phase)
        {
            case Attract:
                if (player.gm == MODE_DEMO)
                {
                    tap(SDL_SCANCODE_F12);
                    phase = OpenMain;
                }
                break;
            case OpenMain:
                tap(SDL_SCANCODE_ESCAPE);
                phase = NewGame;
                break;
            case NewGame:
                if (navigate(start, player.gm))
                    phase = DismissIntermission;
                break;
            case DismissIntermission:
                if (ld_bonus_active())
                {
                    tap(SDL_SCANCODE_SPACE);
                    phase = StartMoving;
                }
                break;
            case StartMoving:
                if (player.gm == MODE_GAME && !ld_bonus_active())
                {
                    if (player.volume != 0 || player.level != 0)
                        return false;
                    x = player.posx;
                    y = player.posy;
                    ammo = player.ammo_amount;
                    startStep = liveSteps;
                    pushSmokeKey(SDL_SCANCODE_W, true);
                    pushSmokeKey(SDL_SCANCODE_RCTRL, true);
                    phase = MoveAndFire;
                }
                break;
            case MoveAndFire:
                if (player.ammo_amount < ammo || liveSteps - startStep >= 75)
                {
                    LOG_F(INFO, "Smoke L1 position (%d, %d) -> (%d, %d), pistol ammo %d -> %d.",
                          x, y, player.posx, player.posy, ammo, player.ammo_amount);
                    if ((x == player.posx && y == player.posy) || ammo <= player.ammo_amount)
                        return false;
                    pushSmokeKey(SDL_SCANCODE_W, false);
                    pushSmokeKey(SDL_SCANCODE_RCTRL, false);
                    phase = Pause;
                }
                break;
            case Pause:
                tap(SDL_SCANCODE_P);
                phase = WaitPaused;
                break;
            case WaitPaused:
                if (ud.gamepaused)
                {
                    x = player.posx;
                    y = player.posy;
                    ld_view_request_screenshot();
                    phase = Resume;
                }
                break;
            case Resume:
                if (x != player.posx || y != player.posy)
                    return false;
                tap(SDL_SCANCODE_P);
                phase = OpenConsole;
                break;
            case OpenConsole:
                if (!ud.gamepaused)
                {
                    tap(SDL_SCANCODE_GRAVE);
                    phase = Save;
                }
                break;
            case Save:
                if (consoleOpen() && !syncbits[0] && !syncvel[0])
                {
                    OSD_Dispatch("save 7");
                    OSD_Dispatch("snd_fxvolume 91");
                    if (*ld_savegame_error() || gSetup.effectsVolume != 91 || ud.sound_volume != 91)
                        return false;
                    savedX = player.posx;
                    savedY = player.posy;
                    savedAmmo = player.ammo_amount;
                    savedAngle = player.ang;
                    savedHorizon = player.horiz;
                    ld_view_request_screenshot();
                    tap(SDL_SCANCODE_GRAVE);
                    phase = WaitClosed;
                }
                break;
            case WaitClosed:
                if (!consoleOpen())
                {
                    angle = player.ang;
                    horizon = player.horiz;
                    phase = Aim;
                }
                break;
            case Aim:
            {
                SDL_Event motion = {};
                motion.type = SDL_MOUSEMOTION;
                motion.motion.xrel = 24;
                motion.motion.yrel = -110;
                // Queue the scripted motion past the desktop pointer filter.
                if (SDL_PeepEvents(&motion, 1, SDL_ADDEVENT, 0, 0) != 1)
                    ld_fatal("Could not inject smoke-test SDL mouse motion");
                startStep = liveSteps;
                phase = StartWalking;
                break;
            }
            case StartWalking:
                if (liveSteps > startStep)
                {
                    int const yaw = (player.ang - angle) & 2047;
                    aimedHorizon = player.horiz;
                    LOG_F(INFO, "Smoke mouse motion (24, -110), view angle %d -> %d, horizon %d -> %d.",
                          angle, player.ang, horizon, aimedHorizon);
                    if (yaw < 14 || yaw > 15 || aimedHorizon <= horizon || aimedHorizon >= 150)
                        return false;
                    pushSmokeKey(SDL_SCANCODE_W, true);
                    startStep = liveSteps;
                    phase = VerifyPitch;
                }
                break;
            case VerifyPitch:
                if (liveSteps - startStep >= 4)
                {
                    LOG_F(INFO, "Smoke walking with mouse pitch held horizon %d at %d (forward command %d).",
                          aimedHorizon, player.horiz, syncvel[0]);
                    if (!syncvel[0] || aimedHorizon != player.horiz)
                        return false;
                    pushSmokeKey(SDL_SCANCODE_W, false);
                    phase = OpenRestoreConsole;
                }
                break;
            case OpenRestoreConsole:
                tap(SDL_SCANCODE_GRAVE);
                phase = Restore;
                break;
            case Restore:
                if (consoleOpen())
                {
                    OSD_Dispatch("load 7");
                    if (*ld_savegame_error() || player.gm != MODE_GAME ||
                        player.posx != savedX || player.posy != savedY || player.ammo_amount != savedAmmo ||
                        player.ang != savedAngle || player.horiz != savedHorizon)
                        return false;
                    tap(SDL_SCANCODE_GRAVE);
                    phase = WaitRestored;
                }
                break;
            case WaitRestored:
                if (!consoleOpen())
                    phase = OpenPause;
                break;
            case OpenPause:
                tap(SDL_SCANCODE_ESCAPE);
                phase = InspectMenus;
                break;
            case InspectMenus:
                if (navigate(pages, player.gm))
                    phase = Quit;
                break;
            case Quit:
                if ((player.gm & MODE_MENU) && g_currentMenu == MENU_MAIN_INGAME)
                {
                    tap(SDL_SCANCODE_Q);
                    phase = Done;
                }
                break;
            case Done:
                break;
        }
        return true;
    }
};
} // namespace

void ld_enable_smoke_test() { smokeTest = true; }

int lameduke_run_game()
{
    if (smokeTest)
        ud.debug = 0;

    auto &player = ps[myconnectindex];
    unsigned nextDemo = 1, demoCount = 0, demoCursor = 0;
    unsigned demoTics = 0;
    bool startAttract = !(player.gm & MODE_GAME);
    bool warping = false;
    bool acceptInput = true, wasMenu = false;
    uint32_t deadline = liveNow();
    uint32_t liveClock = deadline;
    unsigned frame = 0;
    SmokeRoute smoke;
    bool viewReady = false;
    MouseViewInput appliedMouse{};
    unsigned liveFrames = 0, liveSteps = 0;
    double firstPresentation = 0, lastPresentation = 0;
    int result = 0;
    mouseLockToWindow(1);
    ld_input_start();
    if (ld_live_script_enabled)
    {
        timerSetCallback(nullptr);
        keySetCallback(nullptr);
    }
    if (smokeTest)
    {
        r_maxfps = 0;
        // Pointer motion, including cursor restoration on ungrab, can change
        // menu selection between a scripted navigation key and its confirmation.
        SDL_SetEventFilter(filterSmokePointer, nullptr);
    }

    auto presentLive = [&](short view, bool focused) {
        if (!viewReady || !engineFPSLimit(!appactive))
            return false;
        double const time = timerGetFractionalTicks();
        double const ticks = time * (LD_CLOCK_HZ / 1000.0);
        auto const elapsed = uint32_t(uint64_t(ticks)) - liveClock;
        int const ratio = ld_live_script_enabled || !r_interpolate ? 65536
            : calc_smoothratio(ClockTicks(min<unsigned>(elapsed, LD_LIVE_TICS),
                                         uint16_t((ticks - floor(ticks)) * 65536)), 0, 30);
        auto const pending = focused && !(player.gm & MODE_TYPE) ? ld_input_preview_mouse() : MouseViewInput{};
        fix16_t const rest = ld_input_mouse_aiming() ? ld_player_mouse_yaw_remainder(view) : 0;
        bool const immediateYaw = pending.q16avel || appliedMouse.q16avel;
        fix16_t const pitch = pending.q16horz || appliedMouse.q16horz
            ? ld_player_preview_pitch(view, pending.q16horz) : -1;
        ClockTicks const renderClock = ::totalclock;
        ld_view_present_interpolated(view, ratio, pending.q16avel + rest, pitch, immediateYaw);
        ::totalclock = renderClock;
        ld_view_finish_page(1);
        if (smokeTest)
        {
            if (!liveFrames++)
                firstPresentation = time;
            lastPresentation = time;
        }
        return true;
    };

    auto doneEntering = [&] {
        if (levelFromMenu)
        {
            ld_input_poll();
            ld_menu_update_cursor(614);
            if (player.gm & MODE_GAME)
                current_menu = 0;
            levelFromMenu = false;
        }
        viewReady = false;
        ld_view_reset_interpolations();
        if (player.gm & MODE_GAME)
        {
            ld_demo_entered_level();
            if (cl_autosave && ld_game_live_singleplayer() &&
                !ld_savegame_write(LD_SAVEGAME_AUTO))
                LOG_F(WARNING, "Autosave failed: %s", ld_savegame_error());
        }
        liveClock = deadline = liveNow();
    };
    auto bonusFrame = [&] {
        if (!ld_bonus_frame(appactive && !consoleOpen() && ld_input_keyboard_confirm()))
        {
            ld_finish_enterlevel(MODE_GAME);
            recstat = 0;
            doneEntering();
        }
    };
    auto beginEntry = [&] {
        ld_demo_end_level();
        levelRequested = false;
        startAttract = false;
        demoCount = 0;
        ld_input_set_movement(false);
        enterlevel(MODE_GAME);
        if (ld_bonus_active())
            bonusFrame();
        else
        {
            recstat = 0;
            doneEntering();
        }
    };

    while (!quitevent && !(player.gm & MODE_END))
    {
        if (requestedDemo >= 0)
        {
            ld_demo_end_level();
            nextDemo = requestedDemo;
            requestedDemo = -1;
            startAttract = true;
            player.gm = MODE_DEMO;
            current_menu = 0;
            mouseLockToWindow(1);
            ld_input_clear();
        }
        bool const firstDemoFrame = startAttract && !levelRequested;
        if (startAttract && !levelRequested)
        {
            ld_input_set_movement(false);
            for (int attempt = 0; attempt < 8; ++attempt)
            {
                demoCount = ld_load_attract_demo(nextDemo);
                nextDemo = (nextDemo + 1) & 7;
                if (demoCount)
                    break;
            }
            if (!demoCount)
            {
                LOG_F(ERROR, "Could not load any of the original attract demos.");
                result = 1;
                break;
            }
            startAttract = false;
            demoCursor = 0;
            demoTics = 0;
            deadline = liveNow();
        }

        bool const menu = (player.gm & MODE_MENU) != 0;
        bool const bonus = ld_bonus_active();
        bool const live = !demoCount && (player.gm & MODE_GAME) && !menu && !bonus && !warping;
        bool const independent = live && !ud.gamepaused && player.dimensionmode == 3;
        if (!independent)
            viewReady = false;
        if (ld_live_script_enabled)
        {
            unsigned const ticks = demoCount ? (firstDemoFrame ? 0 : max(1, lockclock - totalclock + 1))
                                             : LD_LIVE_TICS;
            ld_live_script_time += ticks;
            ld_input_script_ticks(ticks);
        }
        uint32_t const beforeEvents = liveNow();
        if (!live)
            liveClock = beforeEvents;
        bool const due = bonus || levelRequested ||
                         (live ? beforeEvents - liveClock >= LD_LIVE_TICS
                               : int32_t(beforeEvents - deadline) >= 0);
        if (smokeTest && due && (++frame >= 900 || !smoke.advance(liveSteps)))
        {
            LOG_F(ERROR, "Interactive smoke failed at stage %d, action %u (mode %u, page %d, map %u:%u)",
                  smoke.phase, smoke.action, player.gm, g_currentMenu, player.volume + 1, player.level + 1);
            result = 1;
            break;
        }
        if (ld_live_script_enabled)
            ld_live_script_input();
        else
            handleevents();
        OSD_DispatchQueued();
        S_Poll();
        if (restoredView)
        {
            viewReady = false;
            appliedMouse = {};
            restoredView = false;
        }
        if (quitevent)
            break;
        if (demoCount && player.gm == MODE_GAME && !levelRequested)
        {
            // A console restore replaced the attract world during dispatch.
            demoCount = 0;
            recstat = 0;
            ld_input_clear();
        }

        bool const focused = appactive && !consoleOpen();
        if (focused != acceptInput || (menu != wasMenu && !bonus))
        {
            ld_input_clear();
            viewReady = false;
            appliedMouse = {};
            acceptInput = focused;
            wasMenu = menu;
        }
        bool const demo = demoCount != 0;
        ld_input_set_movement(focused && !menu && !warping && !bonus &&
                              (player.gm & MODE_GAME) && !(player.gm & MODE_TYPE));

        // Refresh the menu from the last logical view between fixed updates.
        // The script clock keeps its original one-pump-per-update schedule.
        bool const menuFrame = menu && !bonus && !warping &&
            (ld_live_script_enabled ? due : engineFPSLimit(!appactive));
        Menu_PollWheel(menu && focused && !bonus && !warping);
        if (live && focused && !(player.gm & MODE_TYPE))
            ld_input_latch_wheel();
        if (!due && !levelRequested && !menuFrame)
        {
            if (!independent || !presentLive(screenpeek, focused))
                idle_waitevent_timeout(1);
            continue;
        }
        uint32_t const now = liveNow();
        uint32_t const previousDeadline = deadline;
        if (due)
            deadline = demo ? now + 1 : now + LD_LIVE_TICS;
        if (focused && (!menu || menuFrame || bonus || warping))
        {
            if (!bonus && (::keyGetState(sc_LeftAlt) || ::keyGetState(sc_RightAlt)) &&
                ::keyGetState(sc_Enter))
            {
                frontendSetVideoMode(xres, yres, bpp, fullscreen ^ 1);
                ld_input_clear();
            }
            appliedMouse = independent ? ld_input_preview_mouse() : MouseViewInput{};
            ld_input_poll();
            if (ld_input_take_action(gamefunc_Screenshot))
                ld_view_request_screenshot();
            if (!bonus && ld_input_take_action(gamefunc_Brightness))
            {
                ud.brightness = (ud.brightness + 1) % 5;
                videoSetPalette(ud.brightness, 0, 0);
            }
        }
        if (levelRequested)
        {
            beginEntry();
            continue;
        }
        if (bonus)
        {
            bonusFrame();
            continue;
        }

        if (live && focused && !(player.gm & MODE_TYPE) && ld_game_live_singleplayer())
        {
            bool const quickLoad = ld_input_take_action(gamefunc_Quick_Load);
            bool const quickSave = ld_input_take_action(gamefunc_Quick_Save);
            if (quickLoad || quickSave)
            {
                bool const ok = quickLoad ? ld_savegame_read(LD_SAVEGAME_QUICK)
                                          : ld_savegame_write(LD_SAVEGAME_QUICK);
                ld_input_show_quote(ok ? (quickLoad ? "Game Loaded" : "Game Saved")
                                       : (quickLoad ? "Quick load failed" : "Quick save failed"));
                if (!ok)
                    OSD_Printf("%s\n", ld_savegame_error());
                else if (quickLoad)
                {
                    liveClock = deadline = liveNow();
                    continue;
                }
            }
        }

        if (focused && !menu && !warping)
        {
            if (player.gm & MODE_TYPE)
                readMessage();
            else
            {
                ld_input_local_keys(!demo);
                if (player.gm & MODE_TYPE)
                    KB_FlushKeyboardQueue();
                if (ud.debug && !(player.gm & MODE_TYPE) && ld_input_take_action(gamefunc_Debug_Warp))
                    warping = true;
            }
        }
        if (warping)
        {
            bool const cancel = focused && ::keyGetState(sc_Escape);
            if (focused && ld_input_keyboard_confirm())
            {
                warping = false;
                for (auto const key : {sc_Enter, sc_kpad_Enter, sc_Space, sc_Escape})
                    ::keySetState(key, 0);
                if (!cancel)
                    beginEntry();
                liveClock = deadline = liveNow();
            }
            else
                drawWarpFrame();
            continue;
        }

        bool const interpolateDemo = demo && r_interpolate && !ld_live_script_enabled;
        if (demo && due)
        {
            while (totalclock > lockclock && demoCursor < demoCount)
            {
                unsigned const i = demoCursor++;
                auto const bits = recsyncbits[i];
                uint8_t const input[] = {
                    uint8_t(recsyncvel[i]), uint8_t(recsyncsvel[i]), uint8_t(recsyncangvel[i]),
                    recsynctics[i], uint8_t(bits), uint8_t(bits >> 8), uint8_t(bits >> 16),
                    uint8_t(bits >> 24),
                };
                demoTics = input[3];
                simulateDemoStep(input, interpolateDemo && player.dimensionmode == 3);
            }
            if (demoCursor >= demoCount - 1 && !(player.gm & MODE_MENU))
                startAttract = true;
            if (totalclock > lockclock && !menu)
                continue;
            deadline = now + (menu && !ld_live_script_enabled ? LD_LIVE_TICS
                                                             : max(1, lockclock - totalclock + 1));
        }

        short const view = screenpeek;
        bool const hasWorld = demo || (player.gm & MODE_GAME);
        if (hasWorld && due && !demo && menu)
        {
            deadline = previousDeadline;
            do
            {
                uint32_t const drawClock = liveNow();
                deadline += LD_LIVE_TICS;
                ld_view_set_ui(liveHud);
                ld_view_logical_frame(view);
                if (liveNow() - drawClock >= LD_LIVE_TICS)
                    break;
            } while (int32_t(now - deadline) >= 0);
        }
        else if (hasWorld && due)
        {
            ld_view_set_ui(demo ? ld_view_demo_hud : liveHud);
            ld_view_logical_frame(view);
        }
        if (menu && !menuFrame)
        {
            if (hasWorld)
                ld_view_prepare_cameras();
            pan3dsound();
            idle_waitevent_timeout(1);
            continue;
        }
        if (!hasWorld)
            videoClearScreen(0);
        bool const deferPresentation = independent && !(player.gm & MODE_MENU);
        bool presented = false;
        if (deferPresentation)
            ld_view_prepare_cameras();
        else if (interpolateDemo && demoTics && player.dimensionmode == 3)
        {
            auto const elapsed = clamp(totalclock - lockclock + int(demoTics), 0, int(demoTics));
            ld_view_present_interpolated(view, divscale16(elapsed, demoTics));
            presented = true;
        }
        else if (hasWorld)
            presented = ld_view_present_requested(view);
        if (demo && focused && !(player.gm & MODE_MENU) && ld_input_take_action(gamefunc_Menu))
        {
            // The attract loop opens the main page before dispatching its menu.
            ::keySetState(sc_Escape, 0);
            current_menu = 0;
            player.gm |= MODE_MENU;
            startAttract = false;
            if (!ld_live_script_enabled)
                deadline = now + LD_LIVE_TICS;
        }
        if (live && !(player.gm & MODE_MENU) && (player.gm & MODE_GAME))
        {
            timerUpdateClock();
            if (focused && !(player.gm & MODE_TYPE))
                getinput(myconnectindex);
            else
            {
                syncvel[0] = syncsvel[0] = syncangvel[0] = 0;
                syncbits[0] = 0;
            }
            // Consume outstanding fixed steps with one logical view per step.
            // If one step takes a full interval, give events and rendering a
            // turn and resume from this cursor on the next pass.
            bool firstStep = true;
            do
            {
                uint32_t const moveClock = liveNow();
                liveClock += LD_LIVE_TICS;
                if (!firstStep)
                {
                    ld_view_set_ui(liveHud);
                    ld_view_logical_frame(view);
                    if (deferPresentation)
                        ld_view_prepare_cameras();
                }
                firstStep = false;
                synctics = LD_LIVE_TICS;
                if (deferPresentation)
                    ld_view_update_interpolations(view);
                ld_demo_before_tick();
                domovethings();
                ld_cheat_refresh_god();
                ld_demo_after_tick();
                if (deferPresentation)
                {
                    ld_view_finish_interpolations();
                    viewReady = true;
                    if (smokeTest)
                        ++liveSteps;
                }
                timerUpdateClock();
                if ((player.gm & (MODE_MENU | MODE_EOL | MODE_END)) || !(player.gm & MODE_GAME) ||
                    liveNow() - moveClock >= LD_LIVE_TICS)
                    break;
            } while (liveNow() - liveClock >= LD_LIVE_TICS);

            if (player.gm & MODE_EOL)
            {
                ++player.level;
                beginEntry();
                continue;
            }
        }
        bool const drawMenu = (player.gm & MODE_MENU) != 0;
        if (deferPresentation && (drawMenu || ud.gamepaused || player.dimensionmode != 3))
        {
            viewReady = false;
            presented = ld_view_present_requested(view);
        }
        if (drawMenu)
        {
            player.gm &= ~MODE_TYPE;
            if (!menu)
            {
                ld_input_clear();
                wasMenu = true;
            }
            ld_draw_live_menus(now);
            liveClock = liveNow();
            if (levelRequested)
            {
                beginEntry();
                continue;
            }
        }
        if (demo && (player.gm & MODE_DEMO) && (!(player.gm & MODE_MENU) || !ld_live_menu_fullscreen()))
            ld_view_camera_icon(1);
        if (!deferPresentation || !viewReady)
            ld_view_finish_page(presented || drawMenu);
        else
            presentLive(view, focused);
        pan3dsound();

        if (demo && (player.gm & MODE_GAME) && !(player.gm & MODE_DEMO))
        {
            // A frontend save loaded from the attract menu is now a live game.
            demoCount = 0;
            recstat = 0;
            startAttract = false;
        }
        else if ((demo && (player.gm & MODE_GAME)) || (!demo && (player.gm & MODE_DEMO)))
        {
            ld_demo_end_level();
            if (!demo)
                nextDemo = 1;
            startAttract = true;
            ld_input_clear();
        }
    }

    ld_demo_end_level();
    if (smokeTest && !result)
    {
        if (lastPresentation > firstPresentation)
            LOG_F(INFO, "Live presentation %.1f FPS (%u frames, %u fixed updates, r_maxfps %d, r_vsync %d).",
                  1000 * (liveFrames - 1) / (lastPresentation - firstPresentation),
                  liveFrames, liveSteps, r_maxfps, vsync);
        if (smoke.phase != SmokeRoute::Done || !(player.gm & MODE_END))
            result = 1;
        else
            LOG_F(INFO, "Interactive smoke passed: attract, all options pages, L1 movement/fire, pause, console, mouse look, save, load, settings change, quit.");
    }
    else if (!result && !quitevent && (player.gm & MODE_END))
        runQuitScores();

    if (!result)
        write_userdefs();
    ld_input_stop();
    mouseLockToWindow(0);
    if (smokeTest)
        SDL_SetEventFilter(nullptr, nullptr);
    return result;
}

} // namespace lameduke
