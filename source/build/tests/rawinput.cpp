/* Focused adapter regression test. Includes the real rawinput.cpp and replaces
   only the Win32 registration and shared winmouse service boundary. */
#include "windows_inc.h"
BOOL WINAPI TestRegisterRawInputDevices(PCRAWINPUTDEVICE, UINT, UINT);
SHORT WINAPI TestGetAsyncKeyState(int);
BOOL WINAPI TestClientToScreen(HWND, LPPOINT);
UINT WINAPI TestGetRawInputData(HRAWINPUT, UINT, LPVOID, PUINT, UINT);
LRESULT WINAPI TestDefWindowProc(HWND, UINT, WPARAM, LPARAM);
#define RegisterRawInputDevices TestRegisterRawInputDevices
#define GetAsyncKeyState TestGetAsyncKeyState
#define ClientToScreen TestClientToScreen
#define GetRawInputData TestGetRawInputData
#define DefWindowProcA TestDefWindowProc
#include "../src/rawinput.cpp"
#undef RegisterRawInputDevices
#undef GetAsyncKeyState
#undef ClientToScreen
#undef GetRawInputData
#undef DefWindowProcA

#include <assert.h>
#include <string.h>

bool g_mouseEnabled = true;
bool g_mouseGrabbed = false;
vec2_t g_mousePos = { 0, 0 };
int32_t g_mouseBits = 0;
void (*g_mouseCallback)(int32_t, int32_t) = NULL;
int32_t xdim = 640, ydim = 480;
char appactive = 1;
bool g_mouseLockedToWindow = true;
int32_t inputchecked = 0;
char g_keyAsciiFIFO[KEYFIFOSIZ] = {};
uint8_t g_keyAsciiPos = 0, g_keyAsciiEnd = 0;
void (*keypresscallback)(int32_t, int32_t) = NULL;

static int key_set_calls;
void keySetState(int32_t, int32_t) { ++key_set_calls; }
int OSD_HandleScanCode(uint8_t, int) { return 1; }
int OSD_OSDKey(void) { return 0; }
int OSD_HandleChar(char) { return 1; }
void OSD_HandleWheel(void) { }

static HWND active_window;
static int fail_next_init;
static int registration_count;
static int removal_count;
static HWND last_keyboard_target;
static int callback_count;
static int callback_id[128];
static int callback_state[128];
static RAWINPUT delivered_packet;
static UINT delivered_bytes;

HWND win_gethwnd(void) { return active_window; }

BOOL WINAPI TestRegisterRawInputDevices(PCRAWINPUTDEVICE devices, UINT count, UINT size)
{
    assert(count == 1 && size == sizeof(RAWINPUTDEVICE));
    ++registration_count;
    if (devices[0].dwFlags & RIDEV_REMOVE)
    {
        assert(devices[0].hwndTarget == NULL);
        ++removal_count;
        last_keyboard_target = NULL;
    }
    else
        last_keyboard_target = devices[0].hwndTarget;
    return TRUE;
}

SHORT WINAPI TestGetAsyncKeyState(int) { return 0; }

BOOL WINAPI TestClientToScreen(HWND, LPPOINT) { return TRUE; }
LRESULT WINAPI TestDefWindowProc(HWND, UINT, WPARAM, LPARAM) { return 0; }
UINT WINAPI TestGetRawInputData(HRAWINPUT, UINT, LPVOID data, PUINT capacity, UINT)
{
    if (delivered_bytes == (UINT)-1) return (UINT)-1;
    assert(delivered_bytes <= *capacity && delivered_bytes <= sizeof(delivered_packet));
    memcpy(data, &delivered_packet, delivered_bytes);
    return delivered_bytes;
}

static void capture_callback(int32_t id, int32_t state)
{
    assert(callback_count < (int)(sizeof(callback_id) / sizeof(callback_id[0])));
    callback_id[callback_count] = id;
    callback_state[callback_count] = state;
    ++callback_count;
}

extern "C" int winmouse_init(winmouse_state_t *s, HWND w)
{
    memset(s, 0, sizeof(*s));
    if (fail_next_init)
    {
        --fail_next_init;
        return 0;
    }
    s->window = w;
    s->initialized = 1;
    s->focused = 1;
    return 1;
}

extern "C" int winmouse_set_grab(winmouse_state_t *s, int grab)
{
    if (!s->initialized) return 0;
    s->requested = grab != 0;
    s->grabbed = s->requested && s->focused && !s->suspended;
    return 1;
}

extern "C" int winmouse_set_focus(winmouse_state_t *s, int focused)
{
    s->focused = focused != 0;
    s->grabbed = s->requested && s->focused && !s->suspended;
    return 1;
}

extern "C" int winmouse_suspend(winmouse_state_t *s, int suspended)
{
    s->suspended = suspended != 0;
    s->grabbed = s->requested && s->focused && !s->suspended;
    return 1;
}

extern "C" int winmouse_process_raw(const winmouse_state_t *s, const RAWMOUSE *r,
                                     winmouse_event_t *e)
{
    memset(e, 0, sizeof(*e));
    if (!s->grabbed) return 0;
    e->dx = r->lLastX;
    e->dy = r->lLastY;
    if (r->usButtonFlags & RI_MOUSE_LEFT_BUTTON_DOWN) e->button_down |= WINMOUSE_LEFT;
    if (r->usButtonFlags & RI_MOUSE_LEFT_BUTTON_UP) e->button_up |= WINMOUSE_LEFT;
    if (r->usButtonFlags & RI_MOUSE_RIGHT_BUTTON_DOWN) e->button_down |= WINMOUSE_RIGHT;
    if (r->usButtonFlags & RI_MOUSE_RIGHT_BUTTON_UP) e->button_up |= WINMOUSE_RIGHT;
    if (r->usButtonFlags & RI_MOUSE_MIDDLE_BUTTON_DOWN) e->button_down |= WINMOUSE_MIDDLE;
    if (r->usButtonFlags & RI_MOUSE_MIDDLE_BUTTON_UP) e->button_up |= WINMOUSE_MIDDLE;
    if (r->usButtonFlags & RI_MOUSE_BUTTON_4_DOWN) e->button_down |= WINMOUSE_X1;
    if (r->usButtonFlags & RI_MOUSE_BUTTON_4_UP) e->button_up |= WINMOUSE_X1;
    if (r->usButtonFlags & RI_MOUSE_BUTTON_5_DOWN) e->button_down |= WINMOUSE_X2;
    if (r->usButtonFlags & RI_MOUSE_BUTTON_5_UP) e->button_up |= WINMOUSE_X2;
    if (r->usButtonFlags & RI_MOUSE_WHEEL)
        e->wheel = (SHORT)r->usButtonData;
    return 1;
}

extern "C" void winmouse_recenter(const winmouse_state_t *) { }
extern "C" int winmouse_is_grabbed(const winmouse_state_t *s) { return s->grabbed; }
extern "C" void winmouse_shutdown(winmouse_state_t *s) { memset(s, 0, sizeof(*s)); }

static void reset_callbacks(void) { callback_count = 0; }

static RAWMOUSE raw(DWORD flags, LONG dx = 0, LONG dy = 0)
{
    RAWMOUSE r = {};
    r.usButtonFlags = (USHORT)flags;
    r.lLastX = dx;
    r.lLastY = dy;
    return r;
}

static void check_button(DWORD flag, int bit, int callback_id_expected)
{
    RAWMOUSE r = raw(flag);
    reset_callbacks();
    RI_ProcessMouse(&r);
    assert(g_mouseBits & bit);
    assert(callback_count == 1 && callback_id[0] == callback_id_expected && callback_state[0] == 1);
    r = raw(flag << 1);
    reset_callbacks();
    RI_ProcessMouse(&r);
    assert(!(g_mouseBits & bit));
    assert(callback_count == 1 && callback_id[0] == callback_id_expected && callback_state[0] == 0);
}

int main(void)
{
    HWND first = (HWND)0x1234, second = (HWND)0x5678;
    RAWMOUSE r;

    g_mouseCallback = capture_callback;
    active_window = first;
    fail_next_init = 1;
    assert(RI_CaptureInput(TRUE, first) == TRUE);
    assert(RawMouseRequested && !g_mouseGrabbed && !RawMouseState.initialized);
    assert(RI_CaptureInput(TRUE, first) == FALSE);
    assert(RawMouseRequested && g_mouseGrabbed && RawMouseState.window == first);
    assert(last_keyboard_target == first);
    RI_PollDevices(FALSE);
    assert(rawinput_started);

    MSG message = {};
    message.message = WM_INPUT;
    message.wParam = RIM_INPUT;
    delivered_packet.header.dwType = RIM_TYPEMOUSE;
    delivered_packet.data.mouse.lLastX = 3;
    delivered_packet.data.mouse.lLastY = 4;
    delivered_bytes = (UINT)-1;
    RI_ProcessMessage(&message);
    delivered_bytes = sizeof(RAWINPUTHEADER);
    RI_ProcessMessage(&message);
    assert(g_mousePos.x == 0 && g_mousePos.y == 0);
    delivered_bytes = sizeof(RAWINPUTHEADER) + sizeof(RAWMOUSE);
    RI_ProcessMessage(&message);
    assert(g_mousePos.x == 3 && g_mousePos.y == 4);
    g_mousePos.x = g_mousePos.y = 0;
    memset(&delivered_packet, 0, sizeof(delivered_packet));
    delivered_packet.header.dwType = RIM_TYPEKEYBOARD;
    delivered_packet.data.keyboard.VKey = VK_PAUSE;
    delivered_bytes = sizeof(RAWINPUTHEADER) + sizeof(RAWKEYBOARD);
    RI_ProcessMessage(&message);
    assert(key_set_calls == 1);  // Keyboard records are shorter than RAWINPUT.

    check_button(RI_MOUSE_LEFT_BUTTON_DOWN, 1, 1);
    check_button(RI_MOUSE_RIGHT_BUTTON_DOWN, 2, 2);
    check_button(RI_MOUSE_MIDDLE_BUTTON_DOWN, 4, 3);
    check_button(RI_MOUSE_BUTTON_4_DOWN, 8, 4);
    check_button(RI_MOUSE_BUTTON_5_DOWN, 64, 7);

    r = raw(0, 7, -3);
    RI_ProcessMouse(&r);
    assert(g_mousePos.x == 7 && g_mousePos.y == -3);
    r = raw(RI_MOUSE_LEFT_BUTTON_DOWN, 2, 5);
    RI_ProcessMouse(&r);
    assert((g_mouseBits & 1) && g_mousePos.x == 9 && g_mousePos.y == 2);

    active_window = second;
    RI_PollDevices(FALSE);
    assert(RawMouseRequested && g_mouseGrabbed && RawMouseState.window == second);
    assert(last_keyboard_target == second);
    assert(g_mouseBits == 0 && g_mousePos.x == 0 && g_mousePos.y == 0);
    assert(callback_count >= 1 && callback_id[callback_count-1] == 1 && callback_state[callback_count-1] == 0);

    r = raw(RI_MOUSE_RIGHT_BUTTON_DOWN, 11, 12);
    RI_ProcessMouse(&r);
    assert((g_mouseBits & 2) && g_mousePos.x == 11 && g_mousePos.y == 12);
    RI_SetFocus(FALSE);
    assert(!g_mouseGrabbed && RawMouseRequested && g_mouseBits == 0 && g_mousePos.x == 0 && g_mousePos.y == 0);
    RI_SetFocus(TRUE);
    assert(g_mouseGrabbed && RawMouseRequested);

    RI_Suspend(RI_SUSPEND_MENU, TRUE);
    assert(!g_mouseGrabbed && (RawMouseSuspendReasons & RI_SUSPEND_MENU));
    RI_Suspend(RI_SUSPEND_SIZEMOVE, TRUE);
    RI_Suspend(RI_SUSPEND_MENU, FALSE);
    assert(!g_mouseGrabbed && RawMouseSuspendReasons == RI_SUSPEND_SIZEMOVE);
    RI_Suspend(RI_SUSPEND_SIZEMOVE, FALSE);
    assert(g_mouseGrabbed && RawMouseSuspendReasons == 0);

    RI_Shutdown();
    assert(!RawMouseRequested && !RawMouseSuspendReasons && !g_mouseGrabbed);
    assert(!RawMouseState.initialized && !rawkeyboard_started && RawKeyboardTarget == NULL);
    assert(g_mouseBits == 0 && g_mousePos.x == 0 && g_mousePos.y == 0);
    assert(removal_count == 1 && last_keyboard_target == NULL);
    puts("Build modern Raw Input adapter checks passed");
    return 0;
}
