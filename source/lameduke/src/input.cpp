#include "game_engine.h"
#include "control.h"
#include "_control.h"
#include "config.h"
#include "timer.h"
#include "joystick.h"
#include "keyboard.h"
#include "mouse.h"
#include "osd.h"

#include "input.h"

namespace lameduke
{
#include "game.h"

extern int32_t angvel, svel, vel;
extern unsigned char synctics;
extern signed char syncvel[], syncsvel[], syncangvel[];
extern uint32_t syncbits[];
extern short menu_x, menu_y, menu_drag, menu_previous_buttons, menu_mouse;
extern user_defs ud;
extern int32_t recstat, totalclock;
extern short myconnectindex;
extern player_struct ps[];

int32_t user_defs::mouseaiming = 0;
int32_t user_defs::mouseflip = 1;
int32_t user_defs::auto_run = 0;
int32_t MouseBias;
int32_t aimmode = 1;

namespace
{
constexpr struct { GameFunction function; uint32_t bit; } commands[] = {
    {gamefunc_Jump, SB_JUMP}, {gamefunc_Crouch, SB_CROUCH},
    {gamefunc_Fire, SB_FIRE}, {gamefunc_Open, SB_OPEN},
    {gamefunc_Look_Left, SB_LOOK_LEFT}, {gamefunc_Look_Right, SB_LOOK_RIGHT},
    {gamefunc_Weapon_1, SB_WEAPON_1}, {gamefunc_Weapon_2, SB_WEAPON_2},
    {gamefunc_Weapon_3, SB_WEAPON_3}, {gamefunc_Weapon_4, SB_WEAPON_4},
    {gamefunc_Weapon_5, SB_WEAPON_5}, {gamefunc_Weapon_6, SB_UNUSED15},
    {gamefunc_Look_Up, SB_LOOK_UP}, {gamefunc_Look_Down, SB_LOOK_DOWN},
    {gamefunc_Knuckles, SB_KNUCKLES}, {gamefunc_Inventory, SB_INVENTORY},
    {gamefunc_Center_View, SB_CENTER_VIEW}, {gamefunc_Enlarge_Screen, SB_ENLARGE_VIEW},
    {gamefunc_Shrink_Screen, SB_SHRINK_VIEW}, {gamefunc_Pause, SB_PAUSE},
    {gamefunc_Map, SB_MAP}, {gamefunc_Debug_Doors, SB_DEBUG_DOORS},
    {gamefunc_Steroids, SB_STEROIDS}, {gamefunc_Shield, SB_SHIELD},
    {gamefunc_Scuba, SB_SCUBA}, {gamefunc_Holo_Duke, SB_HOLODUKE},
    {gamefunc_Jetpack, SB_JETPACK},
    {gamefunc_Holster_Weapon, SB_HOLSTER}, {gamefunc_Menu, SB_ESCAPE},
};

ControlInfo axes;
MouseViewInput mouseView[LD_MAXPLAYERS];
int64_t cursorRemainderX, cursorRemainderY;

bool movementActive;
bool keysDown[NUMKEYS];
uint64_t deviceMovement;
uint32_t quoteTime;
const char *frontendQuote;
int32_t pendingWheel;

bool mappedKeyDown(GameFunction function)
{
    for (auto const key : KeyboardKeys[function])
        if (key != KEYUNDEFINED && !CONTROL_KeyIsBound(key) && keysDown[key])
            return true;
    if (function <= gamefunc_Turn_Right && CONFIG_UsesLegacyMovementKeys(function))
    {
        static constexpr kb_scancode arrows[][2] = {
            {sc_UpArrow, sc_kpad_8}, {sc_DownArrow, sc_kpad_2},
            {sc_LeftArrow, sc_kpad_4}, {sc_RightArrow, sc_kpad_6},
        };
        for (auto const key : arrows[function])
            if (!CONTROL_KeyIsBound(key) && keysDown[key])
                return true;
    }
    return false;
}

bool held(GameFunction function)
{
    return mappedKeyDown(function) || ((deviceMovement >> function) & 1);
}

/* Reference game.c:314-379. The inputs have already been mapped to actions. */
void keytimerstuff()
{
    if (!held(gamefunc_Strafe)) {
        if (held(gamefunc_Turn_Left)) {
            angvel -= 16;
            if (angvel < -128)
                angvel = -128;
        }
        if (held(gamefunc_Turn_Right)) {
            angvel += 16;
            if (angvel > 127)
                angvel = 127;
        }
    } else {
        if (held(gamefunc_Turn_Left)) {
            svel += 8;
            if (svel > 127)
                svel = 127;
        }
        if (held(gamefunc_Turn_Right)) {
            svel -= 8;
            if (svel < -128)
                svel = -128;
        }
    }
    if (held(gamefunc_Move_Forward)) {
        vel += 8;
        if (vel > 127)
            vel = 127;
    }
    if (held(gamefunc_Move_Backward)) {
        vel -= 8;
        if (vel < -128)
            vel = -128;
    }

    // MACT exposes dedicated strafe actions for the modern bindings.
    if (held(gamefunc_Strafe_Left) && !(held(gamefunc_Strafe) && held(gamefunc_Turn_Left)))
        svel = min(svel + 8, 127);
    if (held(gamefunc_Strafe_Right) && !(held(gamefunc_Strafe) && held(gamefunc_Turn_Right)))
        svel = max(svel - 8, -128);

    if (angvel < 0) {
        angvel += 10;
        if (angvel > 0)
            angvel = 0;
    }
    if (angvel > 0) {
        angvel -= 10;
        if (angvel < 0)
            angvel = 0;
    }
    if (svel < 0) {
        svel += 2;
        if (svel > 0)
            svel = 0;
    }
    if (svel > 0) {
        svel -= 2;
        if (svel < 0)
            svel = 0;
    }
    if (vel < 0) {
        vel += 2;
        if (vel > 0)
            vel = 0;
    }
    if (vel > 0) {
        vel -= 2;
        if (vel < 0)
            vel = 0;
    }
}

/* Flush the shared 120 Hz clock against the old state before each SDL edge.
 * The callback runs on the event-pump thread, including during catch-up. */
void movementKey(int32_t scan, int32_t down)
{
    timerUpdateClock();
    KB_KeyEvent(scan, down);
    keysDown[scan] = down != 0;
}

void liveTimerTick()
{
    ++totalclock;
    if (movementActive)
        keytimerstuff();
}

int commandByte(int value)
{
    return clamp(value, -128, 127);
}

bool takeKey(int scan)
{
    if (!::keyGetState(scan))
        return false;
    ::keySetState(scan, 0);
    return true;
}
} // namespace

void ld_input_clear()
{
    KB_ClearKeysDown();
    KB_FlushKeyboardQueue();
    KB_FlushKeyboardQueueScans();
    MOUSE_ClearAllButtons();
    JOYSTICK_ClearAllButtons();
    CONTROL_ClearAllButtons();
    axes = {};
    CONTROL_GetInput(&axes); // Drain relative motion from the previous context.
    axes = {};
    angvel = svel = vel = 0;
    memset(mouseView, 0, sizeof(mouseView));
    memset(keysDown, 0, sizeof(keysDown));
    deviceMovement = 0;
    pendingWheel = 0;
    ld_reset_mouse_view();
    cursorRemainderX = cursorRemainderY = 0;
    menu_drag = menu_previous_buttons = menu_mouse = 0;
}

void ld_input_start()
{
    timerUpdateClock();
    keySetCallback(movementKey);
    timerSetCallback(liveTimerTick);
}

void ld_input_stop()
{
    keySetCallback(nullptr);
    timerSetCallback(nullptr);
    movementActive = false;
}

void ld_input_script_ticks(unsigned ticks)
{
    while (ticks--)
        liveTimerTick();
}

void ld_input_set_movement(bool active)
{
    movementActive = active;
}

void ld_input_latch_wheel()
{
    pendingWheel |= MOUSE_GetButtons() & (M_WHEELUP | M_WHEELDOWN);
}

void ld_input_poll()
{
    g_mouseBits |= pendingWheel;
    pendingWheel = 0;
    CONTROL_ProcessBinds();
    CONTROL_GetInput(&axes);

    deviceMovement = 0;
    for (int i = gamefunc_Move_Forward; i <= gamefunc_Strafe_Right; ++i)
        if (BUTTON(i) && !mappedKeyDown(static_cast<GameFunction>(i)))
            deviceMovement |= uint64_t(1) << i;
}

bool ld_input_keyboard_confirm()
{
    return ::keyGetState(sc_Enter) || ::keyGetState(sc_kpad_Enter) ||
           ::keyGetState(sc_Space) || ::keyGetState(sc_Escape);
}

void ld_input_score_name(unsigned char *name, unsigned char &length, unsigned limit)
{
    while (int const ch = KB_GetCh())
    {
        if (ch == 8 && length > 0)
            --length;
        if (ch >= 32 && ch < 127 && length < limit)
            name[length++] = ch;
        name[length] = 0;
    }
}

bool ld_input_take_action(GameFunction function)
{
    if (!BUTTONJUSTPRESSED(function))
        return false;
    CONTROL_ClearButton(function);
    return true;
}

static void biasMouse(int &x, int &y)
{
    if (MouseBias)
    {
        if (klabs(x) > klabs(y))
            y = tabledivide32_noinline(y, MouseBias);
        else
            x = tabledivide32_noinline(x, MouseBias);
    }
}

bool ld_input_mouse_aiming()
{
    return (ud.mouseaiming ? BUTTON(gamefunc_Mouse_Aiming) : aimmode) && recstat == 0;
}

static MouseViewInput mouseViewMotion(int x, int y)
{
    int const pitch = y * (ud.mouseflip ? -(fix16_one / 64) : fix16_one / 64);
    // Same units as Rednukem's q16avel. Keep the existing in-game
    // sensitivity setting relative to its default of 128.
    int const yaw = int64_t(x) * (fix16_one / 32) * (ud.mouse_sensitivity + 129) / 257;
    return {clamp(yaw, F16(-1024), F16(1024)), pitch};
}

static int legacyMouseAxis(int axis)
{
    constexpr float defaultGain = DEFAULTMOUSEUNIT * DEFAULTMOUSESENSITIVITY * DEFAULTMOUSESENSITIVITY;
    return (Blrintf(axis / defaultGain) * (ud.mouse_sensitivity + 129)) >> 7;
}

static bool effectiveRun()
{
    return bool(BUTTON(gamefunc_Run)) != bool(ud.auto_run);
}

void ld_input_show_quote(const char *text)
{
    frontendQuote = text;
    quoteTime = totalclock;
}

void ld_input_draw_quote()
{
    if (frontendQuote && uint32_t(totalclock) - quoteTime >= 2 * LD_CLOCK_HZ)
        frontendQuote = nullptr;
    if (frontendQuote)
        minitext(8, 151, frontendQuote, 0);
}

static uint32_t cycleWeapon(short player, int direction)
{
    // Same tile order and ownership checks as the direct keys in cheatkeys().
    // Direct selection can equip an empty gun. The club needs no ammo.
    constexpr short tiles[] = {1230, 191, 389, 721, 563};
    constexpr int count = ARRAY_SIZE(tiles);
    auto const &p = ps[player];
    int current = 0;
    for (int i = 0; i < count; ++i)
        if (p.current_weapon == tiles[i] || (i == 3 && p.current_weapon == 1140))
            current = i;
    for (int offset = 1; offset < count; ++offset)
    {
        int const candidate = (current + count + direction * offset) % count;
        if (!candidate || p.gotweapon[candidate] || ud.debug)
            return SB_WEAPON_1 << candidate;
    }
    return 0;
}

// Inspect the same relative motion MACT will consume at the next game update.
MouseViewInput ld_input_preview_mouse()
{
    if (recstat != 0)
        return {};
    ControlInfo pending;
    CONTROL_PeekMouseInput(&pending);
    biasMouse(pending.mousex, pending.mousey);
    if (ld_input_mouse_aiming())
        return mouseViewMotion(pending.mousex, pending.mousey);
    int const turn = commandByte(angvel + legacyMouseAxis(pending.mousex)) - commandByte(angvel);
    int const tics = effectiveRun() && !BUTTON(gamefunc_Crouch) ? 2 * LD_LIVE_TICS : LD_LIVE_TICS;
    return {turn * tics * fix16_one / 24, 0};
}

void ld_input_sample(short player)
{
    if (player < 16)
        synctics = LD_LIVE_TICS;
    if (!ud.mouseaiming && ld_input_take_action(gamefunc_Mouse_Aiming))
        aimmode ^= 1;
    if (ps[myconnectindex].gm & MODE_MENU)
    {
        vel = 0;
        syncbits[myconnectindex] = 0;
        syncvel[player] = syncsvel[player] = syncangvel[player] = 0;
        angvel = svel = 0;
        return;
    }

    if (ld_input_take_action(gamefunc_AutoRun))
    {
        ud.auto_run = !ud.auto_run;
        ld_input_show_quote(ud.auto_run ? "Run mode ON" : "Run mode OFF");
    }

    int mouseX = axes.mousex, mouseY = axes.mousey;
    biasMouse(mouseX, mouseY);

    bool const aiming = ld_input_mouse_aiming();
    if (!aiming)
    {
        angvel = commandByte(angvel + legacyMouseAxis(mouseX));
        vel = commandByte(vel - legacyMouseAxis(mouseY));
    }
    menu_drag = MOUSE_GetButtons() & (M_LEFTBUTTON | M_RIGHTBUTTON);

    syncvel[player] = commandByte(vel - axes.dz / 256);
    syncsvel[player] = commandByte(svel - axes.dx / 256);
    syncangvel[player] = commandByte(angvel + axes.dyaw / 256);

    mouseView[player] = aiming ? mouseViewMotion(mouseX, mouseY) : MouseViewInput{};

    uint32_t bits = effectiveRun() ? SB_RUN : 0;
    for (auto const &command : commands)
        if (BUTTON(command.function))
            bits |= command.bit;

    bool const next = ld_input_take_action(gamefunc_Next_Weapon);
    bool const previous = ld_input_take_action(gamefunc_Previous_Weapon);
    if (!(bits & (SB_WEAPON_1 | SB_WEAPON_2 | SB_WEAPON_3 | SB_WEAPON_4 | SB_WEAPON_5)) && next != previous)
        bits |= cycleWeapon(player, next ? 1 : -1);

    // Preserve the controller's existing digital pitch mapping.
    if (!(bits & (SB_LOOK_UP | SB_LOOK_DOWN)))
    {
        int const pitch = axes.dpitch / 4096;
        if (pitch < 0) bits |= SB_LOOK_UP;
        if (pitch > 0) bits |= SB_LOOK_DOWN;
    }
    syncbits[player] = bits;
}

MouseViewInput ld_input_take_mouse_view(short player)
{
    MouseViewInput const input = mouseView[player];
    mouseView[player] = {};
    return recstat == 0 ? input : MouseViewInput{};
}

void ld_input_local_keys(bool inGame)
{
    // Keep the original local toggles and text entry separate from sync input.
    keystatus[0x20] = ld_input_take_action(gamefunc_Debug_Toggle);
    keystatus[0x32] = ld_input_take_action(gamefunc_Toggle_Music);
    keystatus[0x1f] = ld_input_take_action(gamefunc_Toggle_Sound);
    keystatus[0x2f] = ld_input_take_action(gamefunc_Visibility);
    keystatus[0x25] = ld_input_take_action(gamefunc_View_Player);
    keystatus[0x14] = inGame && ld_input_take_action(gamefunc_Send_Message);
    nonsharedkeys();
}

bool ld_menu_take_key(MenuKey key)
{
    if (!appactive || (osd && (osd->flags & OSD_CAPTURE)))
        return false;

    auto *input = CONTROL_GetUserInput(nullptr);
    bool pressed = false;
    switch (key)
    {
    case MenuKey::Up:
        pressed = input->dir == dir_Up || ld_input_take_action(gamefunc_Move_Forward);
        break;
    case MenuKey::Down:
        pressed = input->dir == dir_Down || ld_input_take_action(gamefunc_Move_Backward);
        break;
    case MenuKey::Left:
        pressed = input->dir == dir_Left || ld_input_take_action(gamefunc_Turn_Left) ||
                  ld_input_take_action(gamefunc_Strafe_Left);
        break;
    case MenuKey::Right:
        pressed = input->dir == dir_Right || ld_input_take_action(gamefunc_Turn_Right) ||
                  ld_input_take_action(gamefunc_Strafe_Right);
        break;
    case MenuKey::PageUp: return takeKey(sc_PgUp);
    case MenuKey::PageDown: return takeKey(sc_PgDn);
    case MenuKey::Quit: return takeKey(sc_Q);
    case MenuKey::Accept:
        if (takeKey(sc_Space))
            return true;
        // Mouse clicks retain the original release-to-select behavior.
        pressed = input->b_advance &&
                  (!(MOUSE_GetButtons() & M_LEFTBUTTON) || ::keyGetState(sc_Enter) ||
                   ::keyGetState(sc_kpad_Enter));
        break;
    case MenuKey::Back:
        pressed = input->b_escape || (input->b_return && !(MOUSE_GetButtons() & M_RIGHTBUTTON));
        break;
    }
    if (pressed)
        CONTROL_ClearUserInput(input);
    return pressed;
}

bool ld_menu_right_released()
{
    static bool held;
    bool const down = (mouseReadButtons() & M_RIGHTBUTTON) != 0;
    bool const release = held && !down;
    held = down;
    return release && appactive && !(osd && (osd->flags & OSD_CAPTURE));
}

void ld_menu_update_cursor(short tile, short shade)
{
    menu_previous_buttons = menu_drag;
    menu_drag = MOUSE_GetButtons() & (M_LEFTBUTTON | M_RIGHTBUTTON);
    menu_mouse = menu_drag ? 0 : menu_previous_buttons;
    int const sensitivity = clamp<int>(ud.mouse_sensitivity, 0, 255) + 129;
    constexpr int kCursorScale = 8192;
    cursorRemainderX += int64_t(axes.mousex) * sensitivity;
    cursorRemainderY += int64_t(axes.mousey) * sensitivity;
    menu_x = clamp<int64_t>(menu_x + cursorRemainderX / kCursorScale, 0, 319);
    menu_y = clamp<int64_t>(menu_y + cursorRemainderY / kCursorScale, 0, 199);
    cursorRemainderX %= kCursorScale;
    cursorRemainderY %= kCursorScale;
    myos(menu_x, menu_y, tile, shade < 0 ? next_text_shade() : shade, 1);
}
} // namespace lameduke
