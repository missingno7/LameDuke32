#include "game_engine.h"
#include "control.h"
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
extern int32_t recstat;

int32_t user_defs::mouseaiming = 0;
int32_t user_defs::mouseflip = 1;
int32_t MouseBias;
int32_t aimmode = 1;

namespace
{
constexpr struct { GameFunction function; uint32_t bit; } commands[] = {
    {gamefunc_Jump, SB_JUMP}, {gamefunc_Crouch, SB_CROUCH},
    {gamefunc_Fire, SB_FIRE}, {gamefunc_Open, SB_OPEN}, {gamefunc_Run, SB_RUN},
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
    {gamefunc_Jetpack, SB_JETPACK}, {gamefunc_Reserved_F6, SB_UNUSED29},
    {gamefunc_Holster_Weapon, SB_HOLSTER}, {gamefunc_Menu, SB_ESCAPE},
};

ControlInfo axes;
MouseViewInput mouseView[LD_MAXPLAYERS];
int mouseStrafeRemainder, mouseMoveRemainder;
int64_t cursorRemainderX, cursorRemainderY;

constexpr int kCommandTics = 4;
constexpr int kMouseMoveDivisor = 8;

int decay(int value, int rate)
{
    return value < 0 ? min(value + rate, 0) : max(value - rate, 0);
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
    mouseStrafeRemainder = mouseMoveRemainder = 0;
    ld_reset_mouse_view();
    cursorRemainderX = cursorRemainderY = 0;
    menu_drag = menu_previous_buttons = menu_mouse = 0;
}

void ld_input_poll()
{
    CONTROL_ProcessBinds();
    CONTROL_GetInput(&axes);
}

bool ld_input_take_action(GameFunction function)
{
    if (!BUTTONJUSTPRESSED(function))
        return false;
    CONTROL_ClearButton(function);
    return true;
}

void ld_input_sample(short player)
{
    synctics = kCommandTics;
    const bool strafe = BUTTON(gamefunc_Strafe);
    const int left = BUTTON(gamefunc_Turn_Left);
    const int right = BUTTON(gamefunc_Turn_Right);
    for (int tick = 0; tick < synctics; ++tick)
    {
        // The DOS PIT applied the acceleration and friction once per 120 Hz tic.
        if (!strafe)
        {
            angvel = commandByte(angvel - left * 16);
            angvel = commandByte(angvel + right * 16);
        }
        svel = commandByte(svel + ((strafe && left) || BUTTON(gamefunc_Strafe_Left)) * 8);
        svel = commandByte(svel - ((strafe && right) || BUTTON(gamefunc_Strafe_Right)) * 8);
        vel = commandByte(vel + BUTTON(gamefunc_Move_Forward) * 8);
        vel = commandByte(vel - BUTTON(gamefunc_Move_Backward) * 8);
        angvel = decay(angvel, 10);
        svel = decay(svel, 2);
        vel = decay(vel, 2);
    }

    int mouseX = axes.mousex, mouseY = axes.mousey;
    if (MouseBias)
    {
        if (klabs(mouseX) > klabs(mouseY))
            mouseY = tabledivide32_noinline(mouseY, MouseBias);
        else
            mouseX = tabledivide32_noinline(mouseX, MouseBias);
    }

    // MACT has already applied the master and per-axis sensitivity.
    bool const aiming = aimmode && recstat == 0;
    int const mouseStrafe = strafe ? mouseX + mouseStrafeRemainder : 0;
    int const mouseMove = aiming ? 0 : mouseY + mouseMoveRemainder;
    mouseStrafeRemainder = mouseStrafe % kMouseMoveDivisor;
    mouseMoveRemainder = mouseMove % kMouseMoveDivisor;
    syncvel[player] = commandByte(vel - axes.dz / 256 - mouseMove / kMouseMoveDivisor);
    syncsvel[player] = commandByte(svel - axes.dx / 256 - mouseStrafe / kMouseMoveDivisor);
    syncangvel[player] = commandByte(angvel + axes.dyaw / 256);

    // Divide before converting to 16.16 so the full MACT range fits.
    mouseView[player].q16avel = strafe ? 0 : mouseX * (fix16_one / 32);
    mouseView[player].q16horz = aiming ? mouseY * (fix16_one / 64) : 0;
    if (ud.mouseflip)
        mouseView[player].q16horz = -mouseView[player].q16horz;

    uint32_t bits = 0;
    for (auto const &command : commands)
        if (BUTTON(command.function))
            bits |= command.bit;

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

void ld_menu_update_cursor(short tile)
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
    myos(menu_x, menu_y, tile, next_text_shade(), 1);
}
} // namespace lameduke
