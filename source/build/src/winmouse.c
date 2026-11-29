/* Shared Win32 raw-mouse lifecycle for the modern Build ports and LameDuke. */
#include "winmouse.h"
#include <string.h>

static int winmouse_has_foreground(winmouse_state_t const *state)
{
    return state && state->window && !IsIconic(state->window) &&
           GetForegroundWindow() == state->window && GetFocus() == state->window;
}

static int winmouse_register(winmouse_state_t *state, DWORD flags)
{
    RAWINPUTDEVICE device;
    if (!state || !state->window) return 0;
    device.usUsagePage = 1;
    device.usUsage = 2;
    device.dwFlags = flags;
    device.hwndTarget = flags & RIDEV_REMOVE ? NULL : state->window;
    if (!RegisterRawInputDevices(&device, 1, sizeof(device))) return 0;
    state->raw_registered = (flags & RIDEV_REMOVE) == 0;
    return 1;
}

static void winmouse_hide_cursor(winmouse_state_t *state)
{
    int visible;
    if (state->cursor_hide_calls) return;
    do {
        visible = ShowCursor(FALSE);
        ++state->cursor_hide_calls;
    } while (visible >= 0);
}

static void winmouse_show_cursor(winmouse_state_t *state)
{
    while (state->cursor_hide_calls > 0) {
        ShowCursor(TRUE);
        --state->cursor_hide_calls;
    }
}

static int winmouse_release(winmouse_state_t *state, int restore_position)
{
    int was_grabbed;
    int success = 1;
    if (!state) return 0;
    was_grabbed = state->grabbed;
    state->grabbed = 0;
    if (!was_grabbed) return 1;

    /* Restore ordinary foreground raw input before releasing the visible cursor. */
    if (state->raw_registered && !winmouse_register(state, 0)) {
        success = 0;
        /* If clearing NOLEGACY fails, remove the device registration entirely. */
        if (!winmouse_register(state, RIDEV_REMOVE)) success = 0;
    }
    if (GetCapture() == state->window) ReleaseCapture();
    winmouse_show_cursor(state);
    SetCursor(LoadCursorA(NULL, IDC_ARROW));
    if (restore_position && state->window)
        SetCursorPos(state->restore_position.x, state->restore_position.y);
    return success;
}

static int winmouse_reconcile(winmouse_state_t *state)
{
    RECT client;
    POINT center;
    int eligible;
    if (!state || !state->initialized) return 0;
    eligible = state->requested && state->focused && !state->suspended && winmouse_has_foreground(state);
    if (!eligible) {
        return winmouse_release(state, 1);
    }
    if (state->grabbed) return 1;
    if (!GetClientRect(state->window, &client) || client.right <= client.left || client.bottom <= client.top ||
        !GetCursorPos(&state->restore_position))
        return 0;
    center.x = (client.left + client.right) / 2;
    center.y = (client.top + client.bottom) / 2;
    if (!ClientToScreen(state->window, &center)) return 0;
    if (!winmouse_register(state, RIDEV_NOLEGACY | RIDEV_CAPTUREMOUSE)) return 0;

    state->grabbed = 1;
    winmouse_hide_cursor(state);
    if (!SetCursorPos(center.x, center.y)) {
        winmouse_release(state, 1);
        return 0;
    }
    return 1;
}

int winmouse_init(winmouse_state_t *state, HWND window)
{
    if (!state || !window || !IsWindow(window)) return 0;
    if (state->initialized) winmouse_shutdown(state);
    memset(state, 0, sizeof(*state));
    state->window = window;
    state->focused = winmouse_has_foreground(state);
    if (!winmouse_register(state, 0)) {
        memset(state, 0, sizeof(*state));
        return 0;
    }
    state->initialized = 1;
    return 1;
}

int winmouse_set_grab(winmouse_state_t *state, int grab)
{
    if (!state || !state->initialized) return 0;
    state->requested = grab != 0;
    return winmouse_reconcile(state);
}

int winmouse_set_focus(winmouse_state_t *state, int focused)
{
    if (!state || !state->initialized) return 0;
    state->focused = focused != 0;
    return winmouse_reconcile(state);
}

int winmouse_suspend(winmouse_state_t *state, int suspended)
{
    if (!state || !state->initialized) return 0;
    state->suspended = suspended != 0;
    return winmouse_reconcile(state);
}

static int winmouse_decode_raw(const RAWMOUSE *raw, winmouse_event_t *event)
{
    USHORT flags;
    if (!raw || !event) return 0;
    memset(event, 0, sizeof(*event));
    event->dx = raw->lLastX;
    event->dy = raw->lLastY;
    event->absolute = (raw->usFlags & MOUSE_MOVE_ABSOLUTE) != 0;
    flags = raw->usButtonFlags;
    if (flags & RI_MOUSE_LEFT_BUTTON_DOWN) event->button_down |= WINMOUSE_LEFT;
    if (flags & RI_MOUSE_LEFT_BUTTON_UP) event->button_up |= WINMOUSE_LEFT;
    if (flags & RI_MOUSE_RIGHT_BUTTON_DOWN) event->button_down |= WINMOUSE_RIGHT;
    if (flags & RI_MOUSE_RIGHT_BUTTON_UP) event->button_up |= WINMOUSE_RIGHT;
    if (flags & RI_MOUSE_MIDDLE_BUTTON_DOWN) event->button_down |= WINMOUSE_MIDDLE;
    if (flags & RI_MOUSE_MIDDLE_BUTTON_UP) event->button_up |= WINMOUSE_MIDDLE;
    if (flags & RI_MOUSE_BUTTON_4_DOWN) event->button_down |= WINMOUSE_X1;
    if (flags & RI_MOUSE_BUTTON_4_UP) event->button_up |= WINMOUSE_X1;
    if (flags & RI_MOUSE_BUTTON_5_DOWN) event->button_down |= WINMOUSE_X2;
    if (flags & RI_MOUSE_BUTTON_5_UP) event->button_up |= WINMOUSE_X2;
    if (flags & RI_MOUSE_WHEEL) event->wheel = (SHORT)raw->usButtonData;
    return 1;
}

int winmouse_process_raw(const winmouse_state_t *state, const RAWMOUSE *raw, winmouse_event_t *event)
{
    if (!event) return 0;
    memset(event, 0, sizeof(*event));
    if (!state || !raw || !state->grabbed || !state->focused || !winmouse_has_foreground(state)) return 0;
    return winmouse_decode_raw(raw, event);
}

void winmouse_recenter(const winmouse_state_t *state)
{
    RECT client;
    POINT center;
    if (!state || !state->grabbed || !state->focused || !winmouse_has_foreground(state) ||
        !GetClientRect(state->window, &client)) return;
    center.x = (client.left + client.right) / 2;
    center.y = (client.top + client.bottom) / 2;
    if (ClientToScreen(state->window, &center)) SetCursorPos(center.x, center.y);
}

int winmouse_is_grabbed(const winmouse_state_t *state)
{
    return state && state->grabbed;
}

void winmouse_shutdown(winmouse_state_t *state)
{
    if (!state || !state->initialized) return;
    state->requested = 0;
    (void)winmouse_release(state, 1);
    if (state->raw_registered) winmouse_register(state, RIDEV_REMOVE);
    winmouse_show_cursor(state);
    memset(state, 0, sizeof(*state));
}
