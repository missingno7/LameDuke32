#include "game_engine.h"
#include "keyboard.h"
#include "osd.h"
#include "timer.h"

#include "config.h"
#include "input.h"
#include "ld_clock.h"
#include "view.h"

#include <array>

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
extern short bonus_xy[3][16];
unsigned ld_load_attract_demo(unsigned slot);

namespace
{
constexpr uint32_t kLiveTics = 4;
constexpr uint8_t levelCounts[] = {9, 8, 8, 4};

struct LevelRequest
{
    uint8_t episode, level, skill;
    bool pending;
    bool warp;
};

LevelRequest newGame;
bool smokeTest;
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
    newGame = {episode, level, skill, true, false};
}

void ld_game_warp(uint8_t episode, uint8_t level)
{
    newGame = {episode, level, ps[myconnectindex].skill, true, true};
}

int ld_episode_levels(uint8_t episode)
{
    return episode < ARRAY_SIZE(levelCounts) ? levelCounts[episode] : 0;
}

void ld_game_start_demo(uint8_t episode, uint8_t level, uint8_t skill,
                        uint32_t input_count)
{
    newgame(episode, level, skill);
    enterlevel(MODE_DEMO);
    recstat = 2;
    reccnt = input_count ? (int32_t)(input_count - 1) : 0;
}

/* Advance one attract or controlled-demo view at the original schedule. */
void ld_game_render_frame(void)
{
    short view = screenpeek;

    ld_pump_events();
    ld_view_set_ui(ld_view_demo_hud);
    ld_view_logical_frame(view);
    int presented = ld_render_presentation_enabled() && ld_view_present_requested(view);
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
    domovethings();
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

struct BonusTally
{
    const char *label;
    int count, maximum, y, multiplier;
    int percent() const { return maximum ? 100 * count / maximum : 0; }
};

std::array<BonusTally, 3> levelTallies(player_struct const &player)
{
    return {{
        {"Secret rooms Found", player.secret_rooms, player.max_secret_rooms, 50, 10000},
        {"Bad guys squashed", player.squashable, player.max_squashable, 80, 1000},
        {"Bad guys killed", player.actors_killed, player.max_actors_killed, 110, 1000},
    }};
}

void advanceBonus(unsigned elapsed, unsigned previousElapsed)
{
    auto &player = ps[myconnectindex];
    auto const tallies = levelTallies(player);
    for (unsigned i = 0; i < tallies.size(); ++i)
        if (previousElapsed <= 240 * (i + 1) && elapsed > 240 * (i + 1))
            player.score += tallies[i].percent() * tallies[i].multiplier;
}

void drawIntermission(uint8_t episode, uint8_t level, unsigned elapsed, bool bonus)
{
    videoClearScreen(0);
    if (episode < 2)
        overwritesprite(0, 0, episode ? 1135 : 1132, 0, 0, 0);

    if (episode < ARRAY_SIZE(bonus_xy) && level < 8)
    {
        const auto *xy = bonus_xy[episode];
        for (int i = 0; i < level; ++i)
            overwritesprite(xy[i * 2], xy[i * 2 + 1], 1133, 0, 0, 0);
        overwritesprite(xy[level * 2], xy[level * 2 + 1], 1134, next_text_shade(), 0, 0);
    }
    gametext(36, 160, textBytes("Press SPACE to continue"), next_text_shade());
    if (!bonus)
        return;

    gametext(32, 10, textBytes("BONUS"), 0);
    auto const tallies = levelTallies(ps[myconnectindex]);
    for (unsigned i = 0; i < tallies.size() && elapsed > 240 * (i + 1); ++i)
    {
        auto const &tally = tallies[i];
        int const pct = tally.percent();
        minitext(60, tally.y, textBytes(tally.label), 0);
        numtext(60, tally.y + 10, pct, 0);
        minitext(72, tally.y + 10, textBytes("%, ="), 0);
        numtext(100, tally.y + 10, pct * tally.multiplier, 0);
        minitext(140, tally.y + 10, textBytes("points."), 0);
    }
}

void enterLiveLevel()
{
    // The historical MODE_GAME branch runs a blocking bonus screen. The
    // interactive loop has already shown that screen while polling SDL.
    enterlevel(MODE_DEMO);
    ps[myconnectindex].gm = MODE_GAME;
    recstat = 0;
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
        {55, SDL_SCANCODE_UP, true}, {56, SDL_SCANCODE_LCTRL, true},
        {100, SDL_SCANCODE_F12, true}, {101, SDL_SCANCODE_F12, false},
        {110, SDL_SCANCODE_GRAVE, true}, {111, SDL_SCANCODE_GRAVE, false},
        {118, SDL_SCANCODE_GRAVE, true}, {119, SDL_SCANCODE_GRAVE, false},
        {120, SDL_SCANCODE_UP, false}, {120, SDL_SCANCODE_LCTRL, false},
        {129, SDL_SCANCODE_GRAVE, true}, {130, SDL_SCANCODE_GRAVE, false},
        {135, SDL_SCANCODE_GRAVE, true}, {136, SDL_SCANCODE_GRAVE, false},
        {142, SDL_SCANCODE_ESCAPE, true}, {143, SDL_SCANCODE_ESCAPE, false},
        {148, SDL_SCANCODE_Q, true}, {149, SDL_SCANCODE_Q, false},
    };
    for (auto const &event : events)
        if (event.frame == frame)
            pushSmokeKey(event.key, event.down);
    if (frame == 126)
    {
        SDL_Event motion = {};
        motion.type = SDL_MOUSEMOTION;
        motion.motion.xrel = 24;
        motion.motion.yrel = -26;
        if (SDL_PushEvent(&motion) != 1)
            ld_fatal("Could not inject smoke-test SDL mouse motion");
    }
}

bool checkSmoke(unsigned frame, unsigned mode)
{
    static int32_t x, y;
    static int ammo, angle, horizon;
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
        LOG_F(INFO, "Smoke mouse view angle %d -> %d, horizon %d -> %d.",
              angle, player.ang, horizon, player.horiz);
        return yaw > 0 && yaw < 1024 && player.horiz > horizon && player.horiz <= 199;
    }
    case 131:
        if (!consoleOpen() || player.ang == savedAngle)
            return false;
        OSD_Dispatch("load 7");
        return !*ld_savegame_error() && player.gm == MODE_GAME &&
               player.posx == savedX && player.posy == savedY && player.ammo_amount == savedAmmo &&
               player.ang == savedAngle && player.horiz == savedHorizon;
    case 140:
        return !consoleOpen() && !syncbits[0] && !syncvel[0];
    case 146:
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
    bool intermission = false, finishLevel = false;
    bool acceptInput = true, wasMenu = false;
    uint32_t intermissionStart = 0, previousIntermissionElapsed = 0;
    uint32_t pulse = timer120(), deadline = pulse;
    unsigned frame = 0;
    int result = 0;
    mouseLockToWindow(1);

    while (!quitevent && !(player.gm & MODE_END))
    {
        if (startAttract)
        {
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
            pulse = deadline = timer120();
        }

        uint32_t const now = timer120();
        bool const due = int32_t(now - deadline) >= 0;
        if (smokeTest && due)
            smokeInput(frame);
        handleevents();
        OSD_DispatchQueued();
        S_Poll();
        if (quitevent)
            break;
        if (demoCount && player.gm == MODE_GAME)
        {
            // A console restore can replace the attract world during dispatch.
            demoCount = 0;
            recstat = 0;
            ld_input_clear();
        }

        bool const menu = (player.gm & MODE_MENU) != 0;
        bool const focused = appactive && !consoleOpen();
        if (focused != acceptInput || menu != wasMenu)
        {
            ld_input_clear();
            acceptInput = focused;
            wasMenu = menu;
        }

        if (!due)
        {
            idle_waitevent_timeout(1);
            continue;
        }
        bool const demo = demoCount != 0;
        if (demo)
            totalclock += now - pulse;
        pulse = now;
        if (!demo && now - deadline > LD_CLOCK_HZ)
            deadline = now;
        deadline = demo ? now + 1 : deadline + kLiveTics;

        if (focused)
        {
            if ((::keyGetState(sc_LeftAlt) || ::keyGetState(sc_RightAlt)) && ::keyGetState(sc_Enter))
            {
                frontendSetVideoMode(xres, yres, bpp, fullscreen ^ 1);
                ld_input_clear();
            }
            ld_input_poll();
            if (ld_input_take_action(gamefunc_Screenshot))
                ld_view_request_screenshot();
            if (ld_input_take_action(gamefunc_Brightness))
            {
                ud.brightness = (ud.brightness + 1) % 5;
                videoSetPalette(ud.brightness, 0, 0);
            }
        }
        if (smokeTest && (!checkSmoke(frame, player.gm) || frame >= 160))
        {
            LOG_F(ERROR, "Interactive smoke failed at frame %u (mode %u, menu %d, map %u:%u)",
                  frame, player.gm, current_menu, player.volume + 1, player.level + 1);
            result = 1;
            break;
        }
        ++frame;

        if (intermission)
        {
            totalclock += kLiveTics;
            unsigned const elapsed = now - intermissionStart;
            uint8_t const episode = finishLevel ? player.volume : newGame.episode;
            uint8_t const level = finishLevel ? player.level + 1 : newGame.level;
            if (finishLevel && !ud.debug)
                advanceBonus(elapsed, previousIntermissionElapsed);
            previousIntermissionElapsed = elapsed;
            drawIntermission(episode, level, elapsed, finishLevel);
            nextpage();
            if (elapsed >= 2048 || ld_menu_take_key(MenuKey::Accept) || ld_menu_take_key(MenuKey::Back))
            {
                intermission = false;
                if (finishLevel && player.level + 1 >= ld_episode_levels(player.volume))
                {
                    nextDemo = 1;
                    startAttract = true;
                }
                else
                {
                    if (finishLevel)
                        ++player.level;
                    else
                        newgame(newGame.episode, newGame.level, newGame.skill);
                    enterLiveLevel();
                }
                pulse = deadline = timer120();
                finishLevel = false;
                newGame.pending = false;
                ld_input_clear();
            }
            continue;
        }

        if (focused && !menu)
        {
            if (player.gm & MODE_TYPE)
                readMessage();
            else
            {
                ld_input_local_keys(!demo);
                if (player.gm & MODE_TYPE)
                    KB_FlushKeyboardQueue();
                if (ud.debug && ld_input_take_action(gamefunc_Debug_Warp))
                {
                    current_menu = 70;
                    player.gm |= MODE_MENU;
                }
            }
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
        else
            totalclock += kLiveTics;

        short const view = screenpeek;
        ld_view_set_ui(demo ? ld_view_demo_hud : liveHud);
        ld_view_logical_frame(view);
        ld_view_present_requested(view);
        if (demo && focused && !menu && ld_input_take_action(gamefunc_Menu))
        {
            current_menu = 0;
            player.gm |= MODE_MENU;
        }
        if (!demo && !(player.gm & MODE_MENU) && (player.gm & MODE_GAME))
        {
            if (focused && !(player.gm & MODE_TYPE))
                getinput(myconnectindex);
            else
            {
                syncvel[0] = syncsvel[0] = syncangvel[0] = 0;
                syncbits[0] = 0;
                synctics = kLiveTics;
            }
            domovethings();
        }
        if (player.gm & MODE_MENU)
        {
            player.gm &= ~MODE_TYPE;
            if (!menu)
            {
                ld_input_clear();
                wasMenu = true;
            }
            ld_view_draw_menus();
        }
        if (demo)
            ld_view_camera_icon(1);
        pan3dsound();
        ld_view_finish_page(1);

        if (newGame.pending && (newGame.warp || ud.debug))
        {
            if (newGame.warp)
            {
                player.volume = newGame.episode;
                player.level = newGame.level;
            }
            else
                newgame(newGame.episode, newGame.level, newGame.skill);
            enterLiveLevel();
            newGame.pending = false;
            startAttract = false;
            demoCount = 0;
            pulse = deadline = timer120();
            ld_input_clear();
        }
        else if (!demo && (player.gm & MODE_EOL) && ud.debug &&
                 player.level + 1 < ld_episode_levels(player.volume))
        {
            ++player.level;
            enterLiveLevel();
            pulse = deadline = timer120();
            ld_input_clear();
        }
        else if (newGame.pending || (!demo && (player.gm & MODE_EOL)))
        {
            finishLevel = !newGame.pending;
            intermission = true;
            intermissionStart = now;
            previousIntermissionElapsed = 0;
            deadline = now + kLiveTics;
            demoCount = 0;
            startAttract = false;
            ud.gamepaused = 0;
            ld_input_clear();
        }
        else if (demo && (player.gm & MODE_GAME) && !(player.gm & MODE_DEMO))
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
        if (frame < 149 || !(player.gm & MODE_END))
            result = 1;
        else
            LOG_F(INFO, "Interactive smoke passed: attract, menus, L1 movement/fire, console, mouse look, save, load, settings change, quit.");
    }
    mouseLockToWindow(0);
    return result;
}

} // namespace lameduke
