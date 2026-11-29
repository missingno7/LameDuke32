
#include "windows_inc.h"

#include "compat.h"
#include "rawinput.h"
#include "winlayer.h"
#include "scancodes.h"
#include "build.h"
#include "winmouse.h"

static BOOL rawinput_started = 0;
static uint8_t KeyboardState[256] = {0}; // VKeys
static winmouse_state_t RawMouseState;
static HWND RawKeyboardTarget;
static BOOL rawkeyboard_started;
static BOOL RawMouseRequested;
static unsigned int RawMouseSuspendReasons;

extern bool g_mouseEnabled, g_mouseGrabbed;
extern void keySetState(int32_t key, int32_t state);

//#define MASK_DOWN (1<<(i<<1))
//#define MASK_UP (MASK_DOWN<<1)
#ifndef GET_RAWINPUT_CODE_WPARAM
#define GET_RAWINPUT_CODE_WPARAM(wParam)    ((wParam) & 0xff)
#endif

static inline void RI_ProcessMouse(const RAWMOUSE *rmouse)
{
    static const DWORD masks[] = { WINMOUSE_LEFT, WINMOUSE_RIGHT, WINMOUSE_MIDDLE, WINMOUSE_X1, WINMOUSE_X2 };
    static const int32_t indices[] = { 0, 1, 2, 3, 6 };
    winmouse_event_t event;
    int32_t i;

    if (!winmouse_process_raw(&RawMouseState, rmouse, &event))
        return;

    g_mousePos.x += event.dx;
    g_mousePos.y += event.dy;

    if (event.absolute)
    {
        // untested... maybe devices like wacom tablets set this flag?
        POINT pos = { xdim>>1, ydim>>1 };

        ClientToScreen((HWND)win_gethwnd(), &pos);

        g_mousePos.x -= pos.x;
        g_mousePos.y -= pos.y;
    }

    for (i = 0; i < (int32_t)(sizeof(masks)/sizeof(masks[0])); ++i)
    {
        if (event.button_down & masks[i])
        {
            if (g_mouseCallback)
                g_mouseCallback(indices[i]+1, 1);
            g_mouseBits |= 1<<indices[i];
        }
        else if (event.button_up & masks[i])
        {
            if (g_mouseCallback)
                g_mouseCallback(indices[i]+1, 0);
            g_mouseBits &= ~(1<<indices[i]);
        }
    }

    if (event.wheel > 0)
    {
        g_mouseBits |= 16;
        if (g_mouseCallback) g_mouseCallback(5, 1);
    }
    else if (event.wheel < 0)
    {
        g_mouseBits |= 32;
        if (g_mouseCallback) g_mouseCallback(6, 1);
    }
}

static void RI_ClearMouseInput(void)
{
    static const int32_t indices[] = { 0, 1, 2, 3, 6 };
    int32_t i;
    if (g_mouseCallback)
    {
        for (i = 0; i < (int32_t)(sizeof(indices)/sizeof(indices[0])); ++i)
            if (g_mouseBits & (1 << indices[i])) g_mouseCallback(indices[i] + 1, 0);
        if (g_mouseBits & 16) g_mouseCallback(5, 0);
        if (g_mouseBits & 32) g_mouseCallback(6, 0);
    }
    g_mousePos.x = g_mousePos.y = 0;
    g_mouseBits = 0;
}

static inline void RI_ProcessKeyboard(const RAWKEYBOARD *rkbd)
{
    uint8_t key = rkbd->MakeCode, VKey = rkbd->VKey;

    // for some reason rkbd->MakeCode is wrong for these
    // even though rkbd->VKey is right...

    switch (VKey)
    {
    case VK_SHIFT:
        if (rkbd->Flags & RI_KEY_E0)
            VKey = VK_RSHIFT, key = sc_RightShift;
        break;
    case VK_CONTROL:
        if (rkbd->Flags & RI_KEY_E0)
            VKey = VK_RCONTROL, key = sc_RightControl;
        break;
    case VK_MENU:
        if (rkbd->Flags & RI_KEY_E0)
            VKey = VK_RMENU, key = sc_RightAlt;
        break;
    case VK_UP:
    case VK_NUMPAD8:
        if (rkbd->Flags & RI_KEY_E0)
            VKey = VK_UP, key = sc_UpArrow;
        else
            VKey = VK_NUMPAD8, key = sc_kpad_8;
        break;
    case VK_DOWN:
    case VK_NUMPAD2:
        if (rkbd->Flags & RI_KEY_E0)
            VKey = VK_DOWN, key = sc_DownArrow;
        else
            VKey = VK_NUMPAD2, key = sc_kpad_2;
        break;
    case VK_LEFT:
    case VK_NUMPAD4:
        if (rkbd->Flags & RI_KEY_E0)
            VKey = VK_LEFT, key = sc_LeftArrow;
        else
            VKey = VK_NUMPAD4, key = sc_kpad_4;
        break;
    case VK_RIGHT:
    case VK_NUMPAD6:
        if (rkbd->Flags & RI_KEY_E0)
            VKey = VK_RIGHT, key = sc_RightArrow;
        else
            VKey = VK_NUMPAD6, key = sc_kpad_6;
        break;
    case VK_DIVIDE:
#if 0
        if (rkbd->Flags & RI_KEY_E0)
            key = sc_Slash;
        else
#endif
        key = sc_kpad_Slash;
        break;
    case VK_INSERT:
        key = sc_Insert;
        break;
    case VK_HOME:
        key = sc_Home;
        break;
    case VK_DELETE:
        key = sc_Delete;
        break;
    case VK_END:
        key = sc_End;
        break;
    case VK_PRIOR:
        key = sc_PgUp;
        break;
    case VK_NEXT:
        key = sc_PgDn;
        break;
    case VK_RETURN:
        if (rkbd->Flags & RI_KEY_E0)
            key = sc_kpad_Enter;
        break;
    case VK_PAUSE:
        KeyboardState[VKey] = 1 - (rkbd->Flags & RI_KEY_BREAK);
        if (rkbd->Flags & RI_KEY_BREAK)
            return;

        keySetState(sc_Pause, 1);

        if (keypresscallback)
            keypresscallback(sc_Pause, 1);
    case 0xFF:
        return;
    }

    KeyboardState[VKey] = 1 - (rkbd->Flags & RI_KEY_BREAK);

    if (OSD_HandleScanCode(key, KeyboardState[VKey] > 0))
    {
        keySetState(key, KeyboardState[VKey] != 0);

        if (keypresscallback)
            keypresscallback(key, KeyboardState[VKey] != 0);
    }

    if (rkbd->Flags & RI_KEY_BREAK) return;
    if (((g_keyAsciiEnd+1)&(KEYFIFOSIZ-1)) == g_keyAsciiPos) return;
    if ((g_keyAsciiEnd - g_keyAsciiPos) > 0) return;

    {
        uint8_t buf[2];

        if (ToAscii(VKey, key, &KeyboardState[0], (LPWORD)&buf[0], 0) != 1) return;
        if ((OSD_OSDKey() < 128) && (Btolower(g_keyAsciiTable[OSD_OSDKey()]) == Btolower(buf[0]))) return;
        if (OSD_HandleChar(buf[0]) == 0) return;

        g_keyAsciiFIFO[g_keyAsciiEnd] = buf[0];
        g_keyAsciiEnd = ((g_keyAsciiEnd+1)&(KEYFIFOSIZ-1));
    }
}

static BOOL RI_RegisterKeyboard(HWND target)
{
    RAWINPUTDEVICE keyboard;
    keyboard.usUsagePage = 0x01;
    keyboard.usUsage = 0x06;
    keyboard.dwFlags = 0;
    keyboard.hwndTarget = target;
    if (!RegisterRawInputDevices(&keyboard, 1, sizeof(keyboard))) return FALSE;
    RawKeyboardTarget = target;
    rawkeyboard_started = TRUE;
    return TRUE;
}

static BOOL RI_EnsureInput(HWND target)
{
    if (!target) return FALSE;
    if (RawMouseState.initialized && RawMouseState.window != target)
    {
        winmouse_shutdown(&RawMouseState);
        RI_ClearMouseInput();
        rawinput_started = FALSE;
    }
    if (!RawMouseState.initialized && !winmouse_init(&RawMouseState, target)) {
        g_mouseGrabbed = winmouse_is_grabbed(&RawMouseState);
        return FALSE;
    }
    if (RawMouseSuspendReasons && !winmouse_suspend(&RawMouseState, 1)) {
        g_mouseGrabbed = winmouse_is_grabbed(&RawMouseState);
        return FALSE;
    }
    if (!winmouse_set_grab(&RawMouseState, RawMouseRequested)) {
        g_mouseGrabbed = winmouse_is_grabbed(&RawMouseState);
        return FALSE;
    }
    if (!rawkeyboard_started || RawKeyboardTarget != target)
        if (!RI_RegisterKeyboard(target)) {
            g_mouseGrabbed = winmouse_is_grabbed(&RawMouseState);
            return FALSE;
        }
    g_mouseGrabbed = winmouse_is_grabbed(&RawMouseState);
    return TRUE;
}

// Keyboard raw input stays registered independently of the shared mouse service.
BOOL RI_CaptureInput(BOOL grab, HWND target)
{
    BOOL result;
    /* Keep intent across HWND changes and transient registration failures. */
    RawMouseRequested = grab != 0;
    if (!RI_EnsureInput(target)) {
        g_mouseGrabbed = winmouse_is_grabbed(&RawMouseState);
        if (!g_mouseGrabbed) RI_ClearMouseInput();
        return TRUE;
    }
    result = winmouse_set_grab(&RawMouseState, grab) ? FALSE : TRUE;
    g_mouseGrabbed = winmouse_is_grabbed(&RawMouseState);
    if (!grab || !g_mouseGrabbed) RI_ClearMouseInput();
    return result;
}

void RI_SetFocus(BOOL focused)
{
    if (!RawMouseState.initialized) return;
    winmouse_set_focus(&RawMouseState, focused);
    g_mouseGrabbed = winmouse_is_grabbed(&RawMouseState);
    if (!focused || !g_mouseGrabbed) RI_ClearMouseInput();
}

void RI_Suspend(unsigned int reason, BOOL suspended)
{
    if (!RawMouseState.initialized) return;
    if (suspended) RawMouseSuspendReasons |= reason;
    else RawMouseSuspendReasons &= ~reason;
    winmouse_suspend(&RawMouseState, RawMouseSuspendReasons != 0);
    g_mouseGrabbed = winmouse_is_grabbed(&RawMouseState);
    if (suspended || !g_mouseGrabbed) RI_ClearMouseInput();
}

void RI_Shutdown(void)
{
    RAWINPUTDEVICE keyboard;
    if (RawMouseState.initialized) winmouse_shutdown(&RawMouseState);
    if (rawkeyboard_started)
    {
        keyboard.usUsagePage = 0x01;
        keyboard.usUsage = 0x06;
        keyboard.dwFlags = RIDEV_REMOVE;
        keyboard.hwndTarget = NULL;
        RegisterRawInputDevices(&keyboard, 1, sizeof(keyboard));
    }
    RawKeyboardTarget = NULL;
    rawkeyboard_started = FALSE;
    rawinput_started = FALSE;
    RawMouseRequested = FALSE;
    RawMouseSuspendReasons = 0;
    g_mouseGrabbed = FALSE;
    RI_ClearMouseInput();
}

void RI_ProcessMessage(MSG *msg)
{
    if (GET_RAWINPUT_CODE_WPARAM(msg->wParam) == RIM_INPUT)
    {
        UINT dwSize = sizeof(RAWINPUT);
        RAWINPUT raw;

        UINT const bytes = GetRawInputData((HRAWINPUT)msg->lParam, RID_INPUT, &raw, &dwSize, sizeof(RAWINPUTHEADER));

        if (bytes != (UINT)-1 && bytes >= sizeof(RAWINPUTHEADER))
        {
            if (raw.header.dwType == RIM_TYPEKEYBOARD && bytes >= sizeof(RAWINPUTHEADER) + sizeof(RAWKEYBOARD))
                RI_ProcessKeyboard(&raw.data.keyboard);
            else if (raw.header.dwType == RIM_TYPEMOUSE && bytes >= sizeof(RAWINPUTHEADER) + sizeof(RAWMOUSE))
                RI_ProcessMouse(&raw.data.mouse);
        }
    }

    DefWindowProc(msg->hwnd, msg->message, msg->wParam, msg->lParam);
}

void RI_PollDevices(BOOL loop)
{
    int32_t i;
    MSG msg;

    if (!rawinput_started || RawMouseState.window != (HWND)win_gethwnd())
    {
        if (!RI_EnsureInput((HWND)win_gethwnd()))
            return;
        rawinput_started = 1;
    }

    if (inputchecked)
    {
        if (g_mouseCallback)
        {
            if (g_mouseBits & 16)
                g_mouseCallback(5, 0);
            if (g_mouseBits & 32)
                g_mouseCallback(6, 0);
        }

        OSD_HandleWheel();
        g_mouseBits &= ~(16|32);
    }

    // snapshot the whole keyboard state so we can translate key presses into ascii later
    for (i = 0; i < 256; i++)
        KeyboardState[i] = GetAsyncKeyState(i) >> 8;

    while (loop && PeekMessage(&msg, 0, WM_INPUT, WM_INPUT, PM_REMOVE | PM_QS_INPUT))
        RI_ProcessMessage(&msg);

    if (g_mouseGrabbed && appactive) winmouse_recenter(&RawMouseState);
}

void mouseInit(void)
{
    if (!g_mouseEnabled)
        mouseGrabInput(g_mouseEnabled = g_mouseLockedToWindow);
}

void mouseUninit(void)
{
    if (!g_mouseEnabled) return;
    mouseGrabInput(0);
    g_mouseEnabled = 0;
}

void mouseGrabInput(bool grab)
{
    if (!g_mouseEnabled) return;
    RI_CaptureInput(grab, (HWND)win_gethwnd());
}

void mouseLockToWindow(char a)
{
    UNREFERENCED_PARAMETER(a);
}
