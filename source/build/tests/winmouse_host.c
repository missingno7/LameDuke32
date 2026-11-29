/* Real registration smoke test. Windows stay hidden and never acquire capture,
 * so this check does not hide or move the user's desktop cursor. */
#include "winmouse.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void check(int condition, const char *message)
{
    if (!condition) { fprintf(stderr, "shared mouse host: %s\n", message); exit(1); }
}

static HWND registered_mouse(void)
{
    UINT count = 0;
    RAWINPUTDEVICE *devices;
    HWND result = NULL;
    check(GetRegisteredRawInputDevices(NULL, &count, sizeof(*devices)) != (UINT)-1,
          "cannot query registered devices");
    if (!count) return NULL;
    devices = (RAWINPUTDEVICE *)malloc(count * sizeof(*devices));
    check(devices != NULL, "allocation failed");
    check(GetRegisteredRawInputDevices(devices, &count, sizeof(*devices)) != (UINT)-1,
          "cannot enumerate registered devices");
    for (UINT i = 0; i < count; ++i)
        if (devices[i].usUsagePage == 1 && devices[i].usUsage == 2) {
            check(devices[i].dwFlags == 0, "inactive registration requested capture or background input");
            result = devices[i].hwndTarget;
        }
    free(devices);
    return result;
}

int main(void)
{
    WNDCLASSA wc;
    HWND first, second;
    winmouse_state_t state = {0};
    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = DefWindowProcA;
    wc.hInstance = GetModuleHandleA(NULL);
    wc.lpszClassName = "BuildSharedMouseHostTest";
    check(RegisterClassA(&wc) != 0, "cannot register window class");
    first = CreateWindowA(wc.lpszClassName, "", WS_OVERLAPPEDWINDOW, 0, 0, 100, 100,
                          NULL, NULL, wc.hInstance, NULL);
    second = CreateWindowA(wc.lpszClassName, "", WS_OVERLAPPEDWINDOW, 0, 0, 100, 100,
                           NULL, NULL, wc.hInstance, NULL);
    check(first && second, "cannot create hidden windows");
    check(winmouse_init(&state, first), "cannot initialize foreground raw input");
    check(registered_mouse() == first, "mouse registered to wrong window");
    check(winmouse_set_grab(&state, 1) && !winmouse_is_grabbed(&state),
          "hidden background window acquired capture");
    check(winmouse_init(&state, second), "cannot retarget registration");
    check(registered_mouse() == second, "retarget retained old window");
    winmouse_shutdown(&state);
    check(registered_mouse() == NULL, "shutdown retained registration");
    winmouse_shutdown(&state);
    DestroyWindow(second); DestroyWindow(first);
    UnregisterClassA(wc.lpszClassName, wc.hInstance);
    puts("Build shared mouse real registration checks passed");
    return 0;
}
