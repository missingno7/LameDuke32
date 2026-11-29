/* Deterministic host test for the shared Win32 mouse service. */
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "winmouse.h"

#define RegisterRawInputDevices test_RegisterRawInputDevices
#define GetForegroundWindow test_GetForegroundWindow
#define GetFocus test_GetFocus
#define IsIconic test_IsIconic
#define IsWindow test_IsWindow
#define GetClientRect test_GetClientRect
#define GetCursorPos test_GetCursorPos
#define ClientToScreen test_ClientToScreen
#define SetCursorPos test_SetCursorPos
#define ShowCursor test_ShowCursor
#define GetCapture test_GetCapture
#define ReleaseCapture test_ReleaseCapture
#define SetCursor test_SetCursor
#define LoadCursorA test_LoadCursorA

BOOL WINAPI test_RegisterRawInputDevices(PCRAWINPUTDEVICE, UINT, UINT);
HWND WINAPI test_GetForegroundWindow(void);
HWND WINAPI test_GetFocus(void);
BOOL WINAPI test_IsIconic(HWND);
BOOL WINAPI test_IsWindow(HWND);
BOOL WINAPI test_GetClientRect(HWND, LPRECT);
BOOL WINAPI test_GetCursorPos(LPPOINT);
BOOL WINAPI test_ClientToScreen(HWND, LPPOINT);
BOOL WINAPI test_SetCursorPos(int, int);
int WINAPI test_ShowCursor(BOOL);
HWND WINAPI test_GetCapture(void);
BOOL WINAPI test_ReleaseCapture(void);
HCURSOR WINAPI test_SetCursor(HCURSOR);
HCURSOR WINAPI test_LoadCursorA(HINSTANCE, LPCSTR);

#include "../src/winmouse.c"

static HWND fake_window = (HWND)(uintptr_t)0x1234;
static HWND fake_window2 = (HWND)(uintptr_t)0x5678;
static HWND fake_foreground, fake_focus, fake_capture;
static POINT fake_pointer = { 17, 29 };
static RECT fake_client = { 0, 0, 800, 600 };
static int fake_cursor_count, fake_hide_calls, fake_show_calls, fake_warps;
static int fake_registration_count, fake_fail_capture_registration, fake_fail_normal_registration;
static int fake_fail_warp, fake_iconic;
static RAWINPUTDEVICE fake_last_registration;

#define CHECK(condition, message) do { \
    if (!(condition)) { fprintf(stderr, "winmouse test failed: %s (line %d)\n", message, __LINE__); return 1; } \
} while (0)

BOOL WINAPI test_RegisterRawInputDevices(PCRAWINPUTDEVICE devices, UINT count, UINT size)
{
    if (!devices || count != 1 || size != sizeof(RAWINPUTDEVICE)) return FALSE;
    fake_last_registration = devices[0];
    ++fake_registration_count;
    if ((devices[0].dwFlags & RIDEV_REMOVE) && devices[0].hwndTarget != NULL) return FALSE;
    if ((devices[0].dwFlags & RIDEV_NOLEGACY) && fake_fail_capture_registration) return FALSE;
    if (!(devices[0].dwFlags & (RIDEV_NOLEGACY|RIDEV_REMOVE)) && fake_fail_normal_registration) return FALSE;
    return TRUE;
}

HWND WINAPI test_GetForegroundWindow(void) { return fake_foreground; }
HWND WINAPI test_GetFocus(void) { return fake_focus; }
BOOL WINAPI test_IsIconic(HWND hwnd) { (void)hwnd; return fake_iconic != 0; }
BOOL WINAPI test_IsWindow(HWND hwnd) { return hwnd == fake_window || hwnd == fake_window2; }
BOOL WINAPI test_GetClientRect(HWND hwnd, LPRECT rect)
{ if (!test_IsWindow(hwnd)) return FALSE; *rect = fake_client; return TRUE; }
BOOL WINAPI test_GetCursorPos(LPPOINT point) { *point = fake_pointer; return TRUE; }
BOOL WINAPI test_ClientToScreen(HWND hwnd, LPPOINT point)
{ if (!test_IsWindow(hwnd)) return FALSE; point->x += 100; point->y += 200; return TRUE; }
BOOL WINAPI test_SetCursorPos(int x, int y)
{ if (fake_fail_warp) return FALSE; fake_pointer.x = x; fake_pointer.y = y; ++fake_warps; return TRUE; }
int WINAPI test_ShowCursor(BOOL show)
{
    if (show) { ++fake_cursor_count; ++fake_show_calls; }
    else { --fake_cursor_count; ++fake_hide_calls; }
    return fake_cursor_count;
}
HWND WINAPI test_GetCapture(void) { return fake_capture; }
BOOL WINAPI test_ReleaseCapture(void) { fake_capture = NULL; return TRUE; }
HCURSOR WINAPI test_SetCursor(HCURSOR cursor) { return cursor; }
HCURSOR WINAPI test_LoadCursorA(HINSTANCE instance, LPCSTR name)
{ (void)instance; (void)name; return (HCURSOR)(uintptr_t)1; }

int main(void)
{
    winmouse_state_t state = {0};
    winmouse_event_t event;
    RAWMOUSE raw;
    int initial_warps, initial_registrations, hides_before_repeat;

    fake_foreground = fake_window;
    fake_focus = fake_window;
    fake_cursor_count = 3;
    CHECK(winmouse_init(&state, fake_window), "initialize registers ordinary raw mouse");
    CHECK(fake_last_registration.dwFlags == 0 && fake_last_registration.hwndTarget == fake_window,
          "initial registration targets only the foreground window");

    initial_warps = fake_warps;
    fake_fail_warp = 1;
    CHECK(!winmouse_set_grab(&state, 1) && !winmouse_is_grabbed(&state),
          "failed initial center warp rolls back capture");
    CHECK(fake_cursor_count == 3 && fake_show_calls == fake_hide_calls && fake_last_registration.dwFlags == 0,
          "failed initial center warp restores registration and cursor count");
    fake_fail_warp = 0;
    CHECK(winmouse_set_grab(&state, 1) && winmouse_is_grabbed(&state), "grab becomes active in foreground");
    CHECK(fake_last_registration.dwFlags == (RIDEV_NOLEGACY|RIDEV_CAPTUREMOUSE), "grab uses foreground raw capture flags");
    CHECK(fake_cursor_count == -1 && state.cursor_hide_calls == 4, "positive cursor count is fully hidden");
    CHECK(fake_pointer.x == 500 && fake_pointer.y == 500 && fake_warps == initial_warps + 1,
          "grab saves pointer and centers in client area");
    initial_registrations = fake_registration_count;
    hides_before_repeat = fake_hide_calls;
    CHECK(winmouse_set_grab(&state, 1) && fake_registration_count == initial_registrations &&
          fake_hide_calls == hides_before_repeat, "repeated grab is idempotent");
    winmouse_recenter(&state);
    CHECK(fake_warps == initial_warps + 2, "poll recenter uses current client center");

    memset(&raw, 0, sizeof(raw));
    raw.usFlags = MOUSE_MOVE_RELATIVE;
    raw.lLastX = -13; raw.lLastY = 27;
    raw.usButtonFlags = RI_MOUSE_LEFT_BUTTON_DOWN | RI_MOUSE_RIGHT_BUTTON_DOWN |
                        RI_MOUSE_MIDDLE_BUTTON_DOWN | RI_MOUSE_BUTTON_4_DOWN | RI_MOUSE_BUTTON_5_DOWN |
                        RI_MOUSE_WHEEL;
    raw.usButtonData = (USHORT)-120;
    CHECK(winmouse_process_raw(&state, &raw, &event), "decode active relative packet");
    CHECK(event.dx == -13 && event.dy == 27 && !event.absolute, "relative deltas pass through unchanged");
    CHECK(event.button_down == (WINMOUSE_LEFT|WINMOUSE_RIGHT|WINMOUSE_MIDDLE|WINMOUSE_X1|WINMOUSE_X2),
          "all raw button downs use stable physical masks");
    CHECK(event.wheel == -120, "signed wheel delta passes through");
    raw.usButtonFlags = RI_MOUSE_LEFT_BUTTON_UP | RI_MOUSE_RIGHT_BUTTON_UP |
                        RI_MOUSE_MIDDLE_BUTTON_UP | RI_MOUSE_BUTTON_4_UP | RI_MOUSE_BUTTON_5_UP;
    CHECK(winmouse_process_raw(&state, &raw, &event), "decode active button-up packet");
    CHECK(event.button_up == (WINMOUSE_LEFT|WINMOUSE_RIGHT|WINMOUSE_MIDDLE|WINMOUSE_X1|WINMOUSE_X2),
          "all raw button releases use stable physical masks");
    raw.usFlags = MOUSE_MOVE_ABSOLUTE;
    raw.lLastX = 100; raw.lLastY = 200;
    CHECK(winmouse_process_raw(&state, &raw, &event) && event.absolute && event.dx == 100 && event.dy == 200,
          "absolute packet coordinates remain explicitly marked and unchanged");

    CHECK(winmouse_set_focus(&state, 0) && !winmouse_is_grabbed(&state) && state.requested,
          "focus loss releases active grab but retains request");
    CHECK(fake_cursor_count == 3 && fake_pointer.x == 17 && fake_pointer.y == 29,
          "focus loss restores the exact ShowCursor count and pointer position");
    CHECK(fake_last_registration.dwFlags == 0, "focus loss restores ordinary raw registration");
    CHECK(!winmouse_process_raw(&state, &raw, &event), "unfocused packets are rejected");
    CHECK(winmouse_set_focus(&state, 1) && winmouse_is_grabbed(&state), "focus regain restores requested grab");

    CHECK(winmouse_suspend(&state, 1) && !winmouse_is_grabbed(&state), "suspend releases active capture");
    CHECK(winmouse_suspend(&state, 1) && !winmouse_is_grabbed(&state), "repeated suspend remains idempotent");
    CHECK(winmouse_suspend(&state, 0) && winmouse_is_grabbed(&state), "resume restores requested capture");

    fake_fail_normal_registration = 1;
    CHECK(!winmouse_set_grab(&state, 0) && !winmouse_is_grabbed(&state) && fake_cursor_count == 3,
          "failed legacy-flag restore still releases active capture");
    CHECK(fake_last_registration.dwFlags == RIDEV_REMOVE && fake_last_registration.hwndTarget == NULL,
          "failed legacy-flag restore falls back to unregistering mouse");
    fake_fail_normal_registration = 0;
    fake_fail_capture_registration = 1;
    CHECK(!winmouse_set_grab(&state, 1) && !winmouse_is_grabbed(&state) && fake_cursor_count == 3,
          "failed raw registration never hides cursor or reports active capture");
    fake_fail_capture_registration = 0;
    CHECK(winmouse_set_focus(&state, 1) && winmouse_is_grabbed(&state), "foreground retry restores grab after registration failure");
    CHECK(winmouse_set_grab(&state, 0) && !winmouse_is_grabbed(&state) && fake_cursor_count == 3,
          "explicit ungrab restores cursor state");

    CHECK(winmouse_init(&state, fake_window2), "retarget reinitializes shared service");
    CHECK(fake_last_registration.dwFlags == 0 && fake_last_registration.hwndTarget == fake_window2,
          "retarget registers new foreground window after teardown");
    CHECK(fake_cursor_count == 3 && fake_show_calls == fake_hide_calls,
          "retarget balances cursor counter across old capture");
    CHECK(winmouse_set_grab(&state, 1) && !winmouse_is_grabbed(&state),
          "retarget cannot capture while old window remains foreground");
    fake_foreground = fake_window2;
    fake_focus = fake_window2;
    CHECK(winmouse_set_focus(&state, 1), "retargeted window accepts foreground focus");
    CHECK(winmouse_set_grab(&state, 1) && winmouse_is_grabbed(&state), "retargeted window can capture");
    winmouse_shutdown(&state);
    CHECK(fake_last_registration.dwFlags == RIDEV_REMOVE && fake_last_registration.hwndTarget == NULL,
          "shutdown removes raw registration with null target");
    CHECK(fake_cursor_count == 3 && fake_show_calls == fake_hide_calls && !state.initialized,
          "shutdown restores cursor count and clears state");

    fake_fail_normal_registration = 1;
    memset(&state, 0, sizeof(state));
    CHECK(!winmouse_init(&state, fake_window), "initial registration failure is propagated");
    CHECK(!state.initialized && fake_cursor_count == 3, "failed initialization leaves no active cursor state");
    printf("shared Win32 mouse lifecycle and packet checks passed\n");
    return 0;
}
