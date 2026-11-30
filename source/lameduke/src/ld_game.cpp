#include "game_engine.h"
#include "keyboard.h"
#include "osd.h"
#include "timer.h"

#include "config.h"
#include "input.h"
#include "view.h"


namespace lameduke
{
#include "game.h"
#include "ld_game.h"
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
bool smokeTest;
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
    newgame(episode, level, skill);
    levelRequested = true;
}

void ld_game_start_from_menu(unsigned char skill)
{
    ld_game_start(ps[0].volume, 0, skill);
    levelFromMenu = true;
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
void ld_game_simulate_step(const uint8_t input[8])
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
    if (demoSmoothRatio >= 0)
        ld_view_update_interpolations(screenpeek);
    domovethings();
    if (demoSmoothRatio >= 0)
        ld_view_finish_interpolations();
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
        ld_view_player_hud(view);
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

void smokeInput(unsigned frame)
{
    struct KeyEvent { unsigned frame; SDL_Scancode key; bool down; };
    static constexpr KeyEvent events[] = {
        {4, SDL_SCANCODE_F12, true}, {5, SDL_SCANCODE_F12, false},
        {7, SDL_SCANCODE_ESCAPE, true}, {8, SDL_SCANCODE_ESCAPE, false},
        {11, SDL_SCANCODE_F12, true}, {12, SDL_SCANCODE_F12, false},
        {14, SDL_SCANCODE_UP, true}, {15, SDL_SCANCODE_UP, false},
        {16, SDL_SCANCODE_UP, true}, {17, SDL_SCANCODE_UP, false},
        {18, SDL_SCANCODE_UP, true}, {19, SDL_SCANCODE_UP, false},
        {20, SDL_SCANCODE_RETURN, true}, {21, SDL_SCANCODE_RETURN, false},
        {24, SDL_SCANCODE_UP, true}, {25, SDL_SCANCODE_UP, false},
        {26, SDL_SCANCODE_UP, true}, {27, SDL_SCANCODE_UP, false},
        {28, SDL_SCANCODE_UP, true}, {29, SDL_SCANCODE_UP, false},
        {30, SDL_SCANCODE_RETURN, true}, {31, SDL_SCANCODE_RETURN, false},
        {34, SDL_SCANCODE_UP, true}, {35, SDL_SCANCODE_UP, false},
        {36, SDL_SCANCODE_UP, true}, {37, SDL_SCANCODE_UP, false},
        {38, SDL_SCANCODE_UP, true}, {39, SDL_SCANCODE_UP, false},
        {40, SDL_SCANCODE_RETURN, true}, {41, SDL_SCANCODE_RETURN, false},
        {46, SDL_SCANCODE_SPACE, true}, {47, SDL_SCANCODE_SPACE, false},
        {50, SDL_SCANCODE_MINUS, true}, {54, SDL_SCANCODE_MINUS, false},
        {55, SDL_SCANCODE_W, true}, {56, SDL_SCANCODE_RCTRL, true},
        {100, SDL_SCANCODE_F12, true}, {101, SDL_SCANCODE_F12, false},
        {110, SDL_SCANCODE_GRAVE, true}, {111, SDL_SCANCODE_GRAVE, false},
        {118, SDL_SCANCODE_GRAVE, true}, {119, SDL_SCANCODE_GRAVE, false},
        {120, SDL_SCANCODE_W, false}, {120, SDL_SCANCODE_RCTRL, false},
        {127, SDL_SCANCODE_W, true}, {134, SDL_SCANCODE_W, false},
        {136, SDL_SCANCODE_GRAVE, true}, {137, SDL_SCANCODE_GRAVE, false},
        {142, SDL_SCANCODE_GRAVE, true}, {143, SDL_SCANCODE_GRAVE, false},
        {148, SDL_SCANCODE_ESCAPE, true}, {149, SDL_SCANCODE_ESCAPE, false},
        {154, SDL_SCANCODE_Q, true}, {155, SDL_SCANCODE_Q, false},
    };
    for (auto const &event : events)
        if (event.frame == frame)
            pushSmokeKey(event.key, event.down);
    if (frame == 126)
    {
        SDL_Event motion = {};
        motion.type = SDL_MOUSEMOTION;
        motion.motion.xrel = 24;
        motion.motion.yrel = -110;
        if (SDL_PushEvent(&motion) != 1)
            ld_fatal("Could not inject smoke-test SDL mouse motion");
    }
}

bool checkSmoke(unsigned frame, unsigned mode)
{
    static int32_t x, y;
    static int ammo, angle, horizon;
    static int aimedHorizon;
    static int32_t savedX, savedY;
    static int savedAmmo, savedAngle, savedHorizon;
    auto const &player = ps[myconnectindex];
    switch (frame)
    {
    case 4:
        return mode == MODE_DEMO;
    case 11:
        return mode == (MODE_MENU | MODE_DEMO) && (current_menu & 127) == 0;
    case 24:
        return (current_menu & 127) == 1;
    case 34:
        return (current_menu & 127) == 2;
    case 54:
        x = player.posx;
        y = player.posy;
        ammo = player.ammo_amount;
        return mode == MODE_GAME && player.volume == 0 && player.level == 0;
    case 109:
        LOG_F(INFO, "Smoke L1 position (%d, %d) -> (%d, %d), pistol ammo %d -> %d.",
              x, y, player.posx, player.posy, ammo, player.ammo_amount);
        return (player.posx != x || player.posy != y) && player.ammo_amount < ammo;
    case 113:
        if (!consoleOpen())
            return false;
        OSD_Dispatch("save 7");
        OSD_Dispatch("snd_fxvolume 91");
        savedX = player.posx;
        savedY = player.posy;
        savedAmmo = player.ammo_amount;
        savedAngle = player.ang;
        savedHorizon = player.horiz;
        return !*ld_savegame_error() && gSetup.effectsVolume == 91 && ud.sound_volume == 91;
    case 115:
        ld_view_request_screenshot();
        return consoleOpen() && !syncbits[0] && !syncvel[0];
    case 125:
        angle = player.ang;
        horizon = player.horiz;
        return !consoleOpen() && !syncbits[0] && !syncvel[0];
    case 127:
    {
        int const yaw = (player.ang - angle) & 2047;
        aimedHorizon = player.horiz;
        LOG_F(INFO, "Smoke mouse motion (24, -110), view angle %d -> %d, horizon %d -> %d.",
              angle, player.ang, horizon, aimedHorizon);
        return yaw >= 14 && yaw <= 15 && aimedHorizon > horizon && aimedHorizon < 150;
    }
    case 133:
        LOG_F(INFO, "Smoke walking with mouse pitch held horizon %d at %d (forward command %d).",
              aimedHorizon, player.horiz, syncvel[0]);
        return syncvel[0] != 0 && aimedHorizon == player.horiz;
    case 139:
        if (!consoleOpen() || player.ang == savedAngle)
            return false;
        OSD_Dispatch("load 7");
        return !*ld_savegame_error() && player.gm == MODE_GAME &&
               player.posx == savedX && player.posy == savedY && player.ammo_amount == savedAmmo &&
               player.ang == savedAngle && player.horiz == savedHorizon;
    case 146:
        return !consoleOpen() && !syncbits[0] && !syncvel[0];
    case 152:
        return mode == (MODE_GAME | MODE_MENU) && (current_menu & 127) == 100;
    default:
        return true;
    }
}
} // namespace

void ld_enable_smoke_test() { smokeTest = true; }

int lameduke_run_game()
{
    if (smokeTest)
        ud.debug = 0;

    auto &player = ps[myconnectindex];
    unsigned nextDemo = 1, demoCount = 0, demoCursor = 0;
    bool startAttract = !(player.gm & MODE_GAME);
    bool warping = false;
    bool acceptInput = true, wasMenu = false;
    uint32_t deadline = liveNow();
    uint32_t liveClock = deadline;
    unsigned frame = 0;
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
        r_maxfps = 0;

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
            levelFromMenu = false;
        }
        viewReady = false;
        ld_view_reset_interpolations();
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
        if (smokeTest && due)
            smokeInput(frame);
        if (ld_live_script_enabled)
            ld_live_script_input();
        else
            handleevents();
        OSD_DispatchQueued();
        S_Poll();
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

        if (!due && !levelRequested)
        {
            if (!independent || !presentLive(screenpeek, focused))
                idle_waitevent_timeout(1);
            continue;
        }
        uint32_t const now = liveNow();
        uint32_t const previousDeadline = deadline;
        deadline = demo ? now + 1 : now + LD_LIVE_TICS;
        if (focused)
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
        if (smokeTest && (!checkSmoke(frame, player.gm) || frame >= 166))
        {
            LOG_F(ERROR, "Interactive smoke failed at frame %u (mode %u, menu %d, map %u:%u)",
                  frame, player.gm, current_menu, player.volume + 1, player.level + 1);
            result = 1;
            break;
        }
        ++frame;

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

        if (demo)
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
                ld_game_simulate_step(input);
            }
            if (demoCursor >= demoCount - 1 && !(player.gm & MODE_MENU))
                startAttract = true;
            if (totalclock > lockclock && !menu)
                continue;
            deadline = now + max(1, lockclock - totalclock + 1);
        }

        short const view = screenpeek;
        if (!demo && menu)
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
        else
        {
            ld_view_set_ui(demo ? ld_view_demo_hud : liveHud);
            ld_view_logical_frame(view);
        }
        bool const deferPresentation = independent && !(player.gm & MODE_MENU);
        bool presented = false;
        if (deferPresentation)
            ld_view_prepare_cameras();
        else
            presented = ld_view_present_requested(view);
        if (demo && focused && ld_input_take_action(gamefunc_Menu))
        {
            // The attract loop opens the main page before dispatching its menu.
            ::keySetState(sc_Escape, 0);
            current_menu = 0;
            player.gm |= MODE_MENU;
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
                domovethings();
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
        bool const fullscreenMenu = drawMenu && ld_live_menu_fullscreen();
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
        if (demo && !fullscreenMenu)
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
            if (!demo)
                nextDemo = 1;
            startAttract = true;
            ld_input_clear();
        }
    }

    if (smokeTest && !result)
    {
        if (lastPresentation > firstPresentation)
            LOG_F(INFO, "Live presentation %.1f FPS (%u frames, %u fixed updates, r_maxfps %d, r_vsync %d).",
                  1000 * (liveFrames - 1) / (lastPresentation - firstPresentation),
                  liveFrames, liveSteps, r_maxfps, vsync);
        if (frame < 155 || !(player.gm & MODE_END))
            result = 1;
        else
            LOG_F(INFO, "Interactive smoke passed: attract, menus, L1 movement/fire, console, mouse look, save, load, settings change, quit.");
    }
    else if (!result && !quitevent && (player.gm & MODE_END))
        runQuitScores();

    if (!result)
        write_userdefs();
    ld_input_stop();
    mouseLockToWindow(0);
    return result;
}

} // namespace lameduke
