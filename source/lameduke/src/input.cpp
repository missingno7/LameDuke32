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

namespace
{
struct KeyBinding
{
    GameFunction function;
    kb_scancode first, second;
};

constexpr KeyBinding defaultKeys[] = {
    {gamefunc_Move_Forward, sc_UpArrow, sc_kpad_8},
    {gamefunc_Move_Backward, sc_DownArrow, sc_kpad_2},
    {gamefunc_Turn_Left, sc_LeftArrow, sc_kpad_4},
    {gamefunc_Turn_Right, sc_RightArrow, sc_kpad_6},
    {gamefunc_Strafe, sc_RightControl, sc_LeftAlt},
    {gamefunc_Strafe_Left, sc_Comma, sc_None},
    {gamefunc_Strafe_Right, sc_Period, sc_None},
    {gamefunc_Run, sc_LeftShift, sc_RightShift},
    {gamefunc_Jump, sc_A, sc_None},
    {gamefunc_Crouch, sc_Z, sc_None},
    {gamefunc_Fire, sc_LeftControl, sc_None},
    {gamefunc_Open, sc_Space, sc_None},
    {gamefunc_Weapon_1, sc_1, sc_None}, {gamefunc_Weapon_2, sc_2, sc_None},
    {gamefunc_Weapon_3, sc_3, sc_None}, {gamefunc_Weapon_4, sc_4, sc_None},
    {gamefunc_Weapon_5, sc_5, sc_None}, {gamefunc_Weapon_6, sc_6, sc_None},
    {gamefunc_Look_Up, sc_PgUp, sc_kpad_7},
    {gamefunc_Look_Down, sc_PgDn, sc_kpad_1},
    {gamefunc_Look_Left, sc_kpad_0, sc_Insert},
    {gamefunc_Look_Right, sc_kpad_Period, sc_Delete},
    {gamefunc_Center_View, sc_kpad_5, sc_Home},
    {gamefunc_Inventory, sc_I, sc_None}, {gamefunc_Map, sc_Tab, sc_None},
    {gamefunc_Enlarge_Screen, sc_kpad_Plus, sc_Equals},
    {gamefunc_Shrink_Screen, sc_kpad_Minus, sc_Minus},
    {gamefunc_Pause, sc_P, sc_Pause},
    {gamefunc_Holster_Weapon, sc_Enter, sc_kpad_Enter},
    {gamefunc_Knuckles, sc_C, sc_None}, {gamefunc_Steroids, sc_F1, sc_None},
    {gamefunc_Shield, sc_F2, sc_None}, {gamefunc_Scuba, sc_F3, sc_None},
    {gamefunc_Holo_Duke, sc_F4, sc_None}, {gamefunc_Jetpack, sc_F5, sc_None},
    {gamefunc_Debug_Doors, sc_U, sc_None}, {gamefunc_Debug_Toggle, sc_D, sc_None},
    {gamefunc_Debug_Warp, sc_W, sc_None}, {gamefunc_Reserved_F6, sc_F6, sc_None},
    {gamefunc_Brightness, sc_F10, sc_None}, {gamefunc_Visibility, sc_V, sc_None},
    {gamefunc_Toggle_Sound, sc_S, sc_None}, {gamefunc_Toggle_Music, sc_M, sc_None},
    {gamefunc_Send_Message, sc_T, sc_None}, {gamefunc_View_Player, sc_K, sc_None},
    {gamefunc_Screenshot, sc_F12, sc_None}, {gamefunc_Menu, sc_Escape, sc_None},
};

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
int64_t cursorRemainderX, cursorRemainderY;

constexpr int kCommandTics = 4;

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

void ld_input_defaults()
{
    CONTROL_ClearAssignments();
    for (int i = 0; i < NUMGAMEFUNCTIONS; ++i)
        CONTROL_DefineFlag(i, false);
    for (auto const &binding : defaultKeys)
        CONTROL_MapKey(binding.function, binding.first, binding.second);

    CONTROL_MapButton(gamefunc_Fire, 0, 0, controldevice_mouse);
    CONTROL_MapButton(gamefunc_Open, 1, 0, controldevice_mouse);
    CONTROL_MapButton(gamefunc_Menu, CONTROLLER_BUTTON_START, 0, controldevice_joystick);
    CONTROL_MapButton(gamefunc_Jump, CONTROLLER_BUTTON_A, 0, controldevice_joystick);
    CONTROL_MapButton(gamefunc_Crouch, CONTROLLER_BUTTON_B, 0, controldevice_joystick);
    CONTROL_MapButton(gamefunc_Open, CONTROLLER_BUTTON_X, 0, controldevice_joystick);
    CONTROL_MapButton(gamefunc_Inventory, CONTROLLER_BUTTON_Y, 0, controldevice_joystick);
    CONTROL_MapButton(gamefunc_Map, CONTROLLER_BUTTON_BACK, 0, controldevice_joystick);
    CONTROL_MapButton(gamefunc_Run, CONTROLLER_BUTTON_LEFTSHOULDER, 0, controldevice_joystick);
    CONTROL_MapButton(gamefunc_Fire, CONTROLLER_BUTTON_RIGHTSHOULDER, 0, controldevice_joystick);
    for (int axis = 0; axis < MAXJOYAXES; ++axis)
    {
        CONTROL_MapAnalogAxis(axis, -1);
        CONTROL_MapDigitalAxis(axis, -1, axis_up);
        CONTROL_MapDigitalAxis(axis, -1, axis_down);
        JOYSTICK_SetDeadZone(axis, 1000, 9500);
    }
    CONTROL_MapDigitalAxis(CONTROLLER_AXIS_TRIGGERRIGHT, gamefunc_Fire, axis_down);
    CONTROL_MapAnalogAxis(CONTROLLER_AXIS_LEFTX, analog_strafing);
    CONTROL_MapAnalogAxis(CONTROLLER_AXIS_LEFTY, analog_moving);
    CONTROL_MapAnalogAxis(CONTROLLER_AXIS_RIGHTX, analog_turning);
    CONTROL_MapAnalogAxis(CONTROLLER_AXIS_RIGHTY, analog_lookingupanddown);
    CONTROL_BindsEnabled = true;
    OSD_CaptureKey(sc_Tilde);
}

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

    int const mouseScale = clamp<int>(ud.mouse_sensitivity, 0, 255) + 129;
    int const mouseTurn = int(int64_t(axes.mousex) * mouseScale / 2048);
    syncvel[player] = commandByte(vel - axes.dz / 256);
    syncsvel[player] = commandByte(svel - axes.dx / 256 - (strafe ? mouseTurn : 0));
    syncangvel[player] = commandByte(angvel + axes.dyaw / 256 + (strafe ? 0 : mouseTurn));

    uint32_t bits = 0;
    for (auto const &command : commands)
        if (BUTTON(command.function))
            bits |= command.bit;

    // Recorded commands have two discrete pitch steps. Keep the keyboard in
    // control if its pitch keys are held and apply only one direction per step.
    if (!(bits & (SB_LOOK_UP | SB_LOOK_DOWN)))
    {
        int const mousePitch = int(int64_t(axes.mousey) * mouseScale / 16384);
        int const pitch = mousePitch ? mousePitch : axes.dpitch / 4096;
        if (pitch < 0) bits |= SB_LOOK_UP;
        if (pitch > 0) bits |= SB_LOOK_DOWN;
    }
    syncbits[player] = bits;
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
