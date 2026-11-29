/* Exercise the native window adapter without moving or hiding a desktop cursor.
 * The shared service has its own hardware/lifecycle tests. Here its events and
 * Win32 message delivery are controlled, while the actual adapter runs. */
#define LD_PLATFORM_IMPLEMENTATION
#include "ld_platform.h"
#include "winmouse.h"

volatile unsigned char keystatus[256];
static RAWINPUT packet;
static winmouse_event_t delivered_event;
static int packet_valid = 1;
static unsigned latch_resets;
void timerhandler(void) {}
void ld_game_timer_tick(void) {}
void ld_audio_poll(void) {}
void ld_game_reset_mouse(void) { ++latch_resets; }
/* This test injects input events, not elapsed wall time. */
void ld_clock_poll(void) {}
void ld_timer_stop(void) {}

static int test_init(winmouse_state_t *s, HWND hwnd)
{ memset(s, 0, sizeof(*s)); s->window = hwnd; s->initialized = 1; return 1; }
static int test_update(winmouse_state_t *s)
{ s->grabbed = s->initialized && s->requested && s->focused && !s->suspended; return 1; }
static int test_grab(winmouse_state_t *s, int grab)
{ s->requested = grab; return test_update(s); }
static int test_focus(winmouse_state_t *s, int focus)
{ s->focused = focus; return test_update(s); }
static int test_suspend(winmouse_state_t *s, int suspend)
{ s->suspended = suspend; return test_update(s); }
static int test_process(const winmouse_state_t *s, const RAWMOUSE *raw, winmouse_event_t *event)
{ (void)raw; *event = delivered_event; return s->grabbed; }
static int test_is_grabbed(const winmouse_state_t *s) { return s->grabbed; }
static void test_recenter(const winmouse_state_t *s) { (void)s; }
static void test_shutdown(winmouse_state_t *s) { memset(s, 0, sizeof(*s)); }
static UINT test_raw(HRAWINPUT handle, UINT command, LPVOID data, PUINT size, UINT header)
{
    (void)handle; (void)command; (void)header;
    if (!packet_valid || *size < sizeof(packet)) return (UINT)-1;
    memcpy(data, &packet, sizeof(packet)); *size = sizeof(packet); return sizeof(packet);
}
static LRESULT test_default(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{ (void)hwnd; (void)msg; (void)wp; (void)lp; return 0; }

#define winmouse_init test_init
#define winmouse_set_grab test_grab
#define winmouse_set_focus test_focus
#define winmouse_suspend test_suspend
#define winmouse_process_raw test_process
#define winmouse_is_grabbed test_is_grabbed
#define winmouse_recenter test_recenter
#define winmouse_shutdown test_shutdown
#define GetRawInputData test_raw
#define DefWindowProcA test_default
#include "../platform/win32.c"

static void check(int condition, const char *message)
{
    if (!condition) { fprintf(stderr, "native input: %s\n", message); exit(1); }
}
static void send_mouse(LONG x, LONG y, DWORD down, DWORD up, int absolute)
{
    memset(&delivered_event, 0, sizeof(delivered_event));
    delivered_event.dx = x; delivered_event.dy = y;
    delivered_event.button_down = down; delivered_event.button_up = up;
    delivered_event.absolute = absolute;
    window_proc(NULL, WM_INPUT, RIM_INPUT, 0);
}
static void expect(short x, short y, short buttons)
{
    short dx, dy, held;
    ld_mouse_read(&dx, &dy, &held);
    check(dx == x && dy == y && held == buttons, "wrong legacy motion/button values");
}

int main(void)
{
    unsigned before;
    packet.header.dwType = RIM_TYPEMOUSE;
    test_init(&mouse, NULL); test_grab(&mouse, 1);
    window_proc(NULL, WM_SETFOCUS, 0, 0);
    send_mouse(17, -9, WINMOUSE_LEFT | WINMOUSE_RIGHT | WINMOUSE_MIDDLE, 0, 0);
    expect(17, -9, 3); expect(0, 0, 3);
    send_mouse(0, 0, 0, WINMOUSE_LEFT, 0); expect(0, 0, 2);
    send_mouse(500, -500, 0, WINMOUSE_RIGHT, 1); expect(0, 0, 0);
    send_mouse(LONG_MAX, LONG_MIN, 0, 0, 0); expect(SHRT_MAX, SHRT_MIN, 0);
    send_mouse(SHRT_MAX, SHRT_MIN, 0, 0, 0);
    send_mouse(1, -1, 0, 0, 0); expect(SHRT_MAX, SHRT_MIN, 0);
    /* NOLEGACY registration makes these irrelevant; do not double count. */
    window_proc(NULL, WM_LBUTTONDOWN, 0, 0); expect(0, 0, 0);
    delivered_event.dx = 42;
    window_proc(NULL, WM_INPUT, RIM_INPUTSINK, 0); expect(0, 0, 0);
    packet_valid = 0; send_mouse(42, 42, 3, 0, 0); expect(0, 0, 0);
    packet_valid = 1;
    send_mouse(10, 20, 1, 0, 0); keystatus[30] = 1; before = latch_resets;
    window_proc(NULL, WM_KILLFOCUS, 0, 0);
    check(!mouse.grabbed && !keystatus[30] && latch_resets > before,
          "focus loss retained capture, key state, or menu latches");
    send_mouse(10, 20, 1, 0, 0); expect(0, 0, 0);
    window_proc(NULL, WM_SETFOCUS, 0, 0); expect(0, 0, 0);
    check(mouse.grabbed, "focus regain did not restore requested capture");
    window_proc(NULL, WM_ENTERSIZEMOVE, 0, 0);
    window_proc(NULL, WM_ENTERMENULOOP, 0, 0);
    window_proc(NULL, WM_EXITSIZEMOVE, 0, 0);
    check(!mouse.grabbed, "one suspension exit overrode another active suspension");
    window_proc(NULL, WM_EXITMENULOOP, 0, 0);
    check(mouse.grabbed, "final suspension exit did not restore capture");
    window_proc(NULL, WM_SIZE, SIZE_MINIMIZED, 0);
    check(!mouse.grabbed, "minimize retained capture");
    window_proc(NULL, WM_SIZE, SIZE_RESTORED, 0);
    check(mouse.grabbed, "restore failed to restore capture");
    window_proc(NULL, WM_CLOSE, 0, 0);
    check(!mouse.grabbed && !mouse.requested && ld_quit_requested(), "close retained capture");
    puts("LameDuke native input adapter checks passed");
    return 0;
}
