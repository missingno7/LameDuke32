#ifndef BUILD_WINMOUSE_H_
#define BUILD_WINMOUSE_H_

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#ifdef __cplusplus
extern "C" {
#endif

enum
{
    WINMOUSE_LEFT   = 1u << 0,
    WINMOUSE_RIGHT  = 1u << 1,
    WINMOUSE_MIDDLE = 1u << 2,
    WINMOUSE_X1     = 1u << 3,
    WINMOUSE_X2     = 1u << 4,
};

typedef struct winmouse_event_s
{
    LONG dx, dy;
    DWORD button_down, button_up;
    SHORT wheel;
    int absolute;
} winmouse_event_t;

/* Hardware-only Win32 mouse state. No engine or UI globals are consulted.
   Calls are window-thread only; zero-initialize before the first init. */
typedef struct winmouse_state_s
{
    HWND window;
    POINT restore_position;
    int requested;
    int focused;
    int suspended;
    int grabbed;
    int initialized;
    int raw_registered;
    int cursor_hide_calls;
} winmouse_state_t;

/* Lifecycle operations return 1 on success, 0 on Win32/registration failure.
   winmouse_is_grabbed reports actual capture separately from requested state. */
int winmouse_init(winmouse_state_t *state, HWND window);
int winmouse_set_grab(winmouse_state_t *state, int grab);
int winmouse_set_focus(winmouse_state_t *state, int focused);
int winmouse_suspend(winmouse_state_t *state, int suspended);
int winmouse_process_raw(const winmouse_state_t *state, const RAWMOUSE *raw, winmouse_event_t *event);
void winmouse_recenter(const winmouse_state_t *state);
int winmouse_is_grabbed(const winmouse_state_t *state);
void winmouse_shutdown(winmouse_state_t *state);

#ifdef __cplusplus
}
#endif

#endif
