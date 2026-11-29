#define LD_PLATFORM_IMPLEMENTATION
#include "ld_platform.h"
#include "ld_clock.h"
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "winmouse.h"
#include <errno.h>

int ld_headless;
uint32_t ld_libc_rand_state = 1;
static HWND window;
static unsigned char framebuffer[640 * 480];
static uint32_t rgbframe[640 * 480], colors[256];
static unsigned video_width = 320, video_height = 200;
static BITMAPINFO bitmap;
static char data_root[4096], user_root[4096], map_alias[4096];
static char map_alias_name[16];
static int quitting, timer_running, timer_live;
static LARGE_INTEGER frequency, timer_origin;
static uint64_t timer_delivered;
static unsigned timer_rate = 120, timer_divisor = 1;
static short mouse_x, mouse_y, mouse_buttons;
static int mouse_available;
static winmouse_state_t mouse;
static unsigned mouse_suspended;
extern volatile unsigned char keystatus[256];
extern void timerhandler(void);
extern void ld_game_timer_tick(void);
extern void ld_audio_poll(void);
extern void ld_game_reset_mouse(void);

static void clear_mouse(void)
{
    mouse_x = mouse_y = mouse_buttons = 0;
    ld_game_reset_mouse();
}

static void suspend_mouse(unsigned reason, int suspended)
{
    if (suspended) mouse_suspended |= reason;
    else mouse_suspended &= ~reason;
    winmouse_suspend(&mouse, mouse_suspended != 0);
    clear_mouse();
}

static void make_directories(const char *path)
{
    char copy[4096]; size_t i;
    snprintf(copy, sizeof(copy), "%s", path);
    for (i = 3; copy[i]; ++i) {
        if (copy[i] == '/' || copy[i] == '\\') {
            char saved = copy[i]; copy[i] = 0;
            CreateDirectoryA(copy, NULL); copy[i] = saved;
        }
    }
    CreateDirectoryA(copy, NULL);
}

static int absolute_path(const char *path)
{
    return path[0] == '/' || path[0] == '\\' || (path[0] && path[1] == ':');
}

static int within_directory(const char *path, const char *directory)
{
    size_t length = strlen(directory);
    if (_strnicmp(path, directory, length)) return 0;
    if (length && (directory[length-1] == '\\' || directory[length-1] == '/')) return 1;
    return path[length] == 0 || path[length] == '\\' || path[length] == '/';
}

static int join_path(char *output, size_t size, const char *directory, const char *path)
{
    size_t root_length = strlen(directory), path_length = strlen(path);
    if (path_length >= size || root_length >= size-path_length-1) {
        errno = ENAMETOOLONG; return -1;
    }
    memcpy(output, directory, root_length);
    output[root_length] = '/';
    memcpy(output+root_length+1, path, path_length+1);
    return 0;
}

static int resolve_path(char *result, size_t size, const char *path, int writing)
{
    char candidate[4096], full[4096];
    DWORD resolved;
    if (!path || !path[0]) { errno = EINVAL; return -1; }
    if (absolute_path(path)) {
        if (strlen(path) >= sizeof(candidate)) { errno = ENAMETOOLONG; return -1; }
        strcpy(candidate, path);
    } else if (join_path(candidate, sizeof(candidate), writing ? user_root : data_root, path)) return -1;
    resolved = GetFullPathNameA(candidate, sizeof(full), full, NULL);
    if (!resolved || resolved >= sizeof(full)) { errno = ENAMETOOLONG; return -1; }
    if (writing) {
        if (within_directory(full, data_root)) {
            errno = EACCES; return -1;
        }
        if (!absolute_path(path)) {
            if (!within_directory(full, user_root) || !_stricmp(full, user_root)) {
                errno = EACCES; return -1;
            }
        }
    }
    if (strlen(full) >= size) { errno = ENAMETOOLONG; return -1; }
    strcpy(result, full); return 0;
}

const char *ld_read_path(const char *path)
{
    static char result[4096];
    char overlay[4096];
    if (map_alias[0] && !_stricmp(path, map_alias_name)) path = map_alias;
    if (!absolute_path(path)) {
        if (join_path(overlay, sizeof(overlay), user_root, path)) return NULL;
        if (GetFileAttributesA(overlay) != INVALID_FILE_ATTRIBUTES) {
            snprintf(result, sizeof(result), "%s", overlay); return result;
        }
    }
    if (resolve_path(result, sizeof(result), path, 0)) return NULL;
    return result;
}

int ld_open(const char *path, int flags, ...)
{
    char result[4096]; const char *readpath;
    int mode = _S_IREAD | _S_IWRITE;
    int writing = flags & (O_CREAT | O_TRUNC | O_APPEND | O_WRONLY);
    if (flags & O_CREAT) {
        va_list ap; va_start(ap, flags); mode = va_arg(ap, int); va_end(ap);
    }
    if (writing) {
        if (resolve_path(result, sizeof(result), path, 1)) return -1;
        return _open(result, flags | O_BINARY, mode);
    }
    readpath = ld_read_path(path);
    if (!readpath) return -1;
    /* DOS source uses O_RDWR for read-only asset loads. */
    return _open(readpath, (flags & ~O_RDWR) | O_RDONLY | O_BINARY);
}

FILE *ld_fopen(const char *path, const char *mode)
{
    char result[4096]; const char *readpath;
    if (strchr(mode, 'w') || strchr(mode, 'a') || strchr(mode, '+')) {
        if (resolve_path(result, sizeof(result), path, 1)) return NULL;
        return fopen(result, mode);
    }
    readpath = ld_read_path(path);
    return readpath ? fopen(readpath, mode) : NULL;
}

int ld_unlink(const char *path)
{
    char result[4096];
    if (resolve_path(result, sizeof(result), path, 1)) return -1;
    return _unlink(result);
}

void ld_set_map_alias(const char *path, const char *legacy_name)
{
    if (!path) { map_alias[0] = map_alias_name[0] = 0; return; }
    if (!legacy_name || strlen(path) >= sizeof(map_alias) ||
        strlen(legacy_name) >= sizeof(map_alias_name)) ld_fatal("selected map path is too long");
    strcpy(map_alias, path); strcpy(map_alias_name, legacy_name);
}

int ld_rand(void)
{
    ld_libc_rand_state = ld_libc_rand_state * UINT32_C(1103515245) + UINT32_C(12345);
    return (ld_libc_rand_state >> 16) & 32767;
}
void ld_srand(unsigned seed) { ld_libc_rand_state = seed; }

static LRESULT CALLBACK window_proc(HWND hwnd, UINT message, WPARAM wp, LPARAM lp)
{
    switch (message) {
    case WM_CLOSE:
        winmouse_set_grab(&mouse, 0); clear_mouse(); quitting = 1; return 0;
    case WM_DESTROY:
        winmouse_shutdown(&mouse); clear_mouse(); quitting = 1; return 0;
    case WM_SETFOCUS:
        winmouse_set_focus(&mouse, 1); clear_mouse(); return 0;
    case WM_KILLFOCUS:
        winmouse_set_focus(&mouse, 0);
        memset((void *)keystatus, 0, 256);
        clear_mouse();
        return 0;
    case WM_SIZE:
        suspend_mouse(1, wp == SIZE_MINIMIZED); break;
    case WM_ENTERSIZEMOVE: suspend_mouse(2, 1); return 0;
    case WM_EXITSIZEMOVE: suspend_mouse(2, 0); return 0;
    case WM_ENTERMENULOOP: suspend_mouse(4, 1); return 0;
    case WM_EXITMENULOOP: suspend_mouse(4, 0); return 0;
    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT && winmouse_is_grabbed(&mouse)) {
            SetCursor(NULL); return TRUE;
        }
        break;
    case WM_INPUT: {
        RAWINPUT raw; UINT bytes = sizeof(raw);
        winmouse_event_t event;
        if (GET_RAWINPUT_CODE_WPARAM(wp) == RIM_INPUT &&
            GetRawInputData((HRAWINPUT)lp, RID_INPUT, &raw, &bytes, sizeof(RAWINPUTHEADER)) == sizeof(raw) &&
            raw.header.dwType == RIM_TYPEMOUSE && winmouse_process_raw(&mouse, &raw.data.mouse, &event)) {
            if (!event.absolute) {
                int64_t x = (int64_t)mouse_x + event.dx;
                int64_t y = (int64_t)mouse_y + event.dy;
                mouse_x = (short)(x < SHRT_MIN ? SHRT_MIN : x > SHRT_MAX ? SHRT_MAX : x);
                mouse_y = (short)(y < SHRT_MIN ? SHRT_MIN : y > SHRT_MAX ? SHRT_MAX : y);
            }
            /* DOS button order is left=1/right=2. Keep the original game's
             * menu and getinput consumers; no new gameplay bindings. */
            mouse_buttons |= (short)(event.button_down & 3);
            mouse_buttons &= (short)~(event.button_up & 3);
        }
        return DefWindowProcA(hwnd, message, wp, lp);
    }
    case WM_KEYDOWN: case WM_SYSKEYDOWN: case WM_KEYUP: case WM_SYSKEYUP: {
        unsigned scan = ((unsigned long)lp >> 16) & 127;
        if (lp & (1L << 24)) scan |= 128;
        if (scan < 256) keystatus[scan] = !(lp & (1L << 31));
        return 0;
    }
    case WM_PAINT: {
        PAINTSTRUCT paint; RECT client;
        HDC dc = BeginPaint(hwnd, &paint);
        GetClientRect(hwnd, &client);
        StretchDIBits(dc, 0, 0, client.right, client.bottom, 0, 0, video_width, video_height,
                      rgbframe, &bitmap, DIB_RGB_COLORS, SRCCOPY);
        EndPaint(hwnd, &paint); return 0;
    }
    }
    return DefWindowProcA(hwnd, message, wp, lp);
}

int ld_platform_init(const char *data, const char *userdir, int headless)
{
    DWORD data_length, user_length;
    ld_headless = headless;
    data_length = GetFullPathNameA(data, sizeof(data_root), data_root, NULL);
    user_length = GetFullPathNameA(userdir, sizeof(user_root), user_root, NULL);
    if (!data_length || data_length >= sizeof(data_root) ||
        !user_length || user_length >= sizeof(user_root)) { errno = ENAMETOOLONG; return -1; }
    if (within_directory(user_root, data_root)) { errno = EINVAL; return -1; }
    make_directories(user_root);
    QueryPerformanceFrequency(&frequency);
    memset(&bitmap, 0, sizeof(bitmap));
    bitmap.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bitmap.bmiHeader.biWidth = 320; bitmap.bmiHeader.biHeight = -200;
    bitmap.bmiHeader.biPlanes = 1; bitmap.bmiHeader.biBitCount = 32;
    bitmap.bmiHeader.biCompression = BI_RGB;
    return 0;
}

int ld_video_init(void)
{
    WNDCLASSA wc; RECT rect = {0, 0, 960, 600};
    if (ld_headless || window) return 0;
    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = window_proc; wc.hInstance = GetModuleHandleA(NULL);
    wc.lpszClassName = "LameDuke32Historical"; wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    RegisterClassA(&wc);
    AdjustWindowRect(&rect, WS_OVERLAPPEDWINDOW, FALSE);
    window = CreateWindowA(wc.lpszClassName, "LameDuke32 - 1994 software renderer",
        WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
        rect.right-rect.left, rect.bottom-rect.top, NULL, NULL, wc.hInstance, NULL);
    if (!window) return -1;
    mouse_available = winmouse_init(&mouse, window);
    if (mouse_available) winmouse_set_grab(&mouse, 1);
    ShowWindow(window, SW_SHOW); return 0;
}

void *ld_audio_window_handle(void) { return window; }

unsigned char *ld_framebuffer(void) { return framebuffer; }

void ld_video_set_size(unsigned width, unsigned height)
{
    if (!((width == 320 && height == 200) || (width == 640 && (height == 350 || height == 480))))
        ld_fatal("unsupported historical display dimensions");
    video_width = width; video_height = height;
    bitmap.bmiHeader.biWidth = (LONG)width;
    bitmap.bmiHeader.biHeight = -(LONG)height;
}

void ld_video_palette16(const unsigned char *dac)
{
    unsigned i;
    for (i = 0; i < 16; ++i) {
        unsigned r = (dac[i*3] & 63) * 255 / 63;
        unsigned g = (dac[i*3+1] & 63) * 255 / 63;
        unsigned b = (dac[i*3+2] & 63) * 255 / 63;
        colors[i] = (r << 16) | (g << 8) | b;
    }
}

void ld_video_palette(const unsigned char *dac)
{
    unsigned i;
    for (i = 0; i < 256; ++i) {
        unsigned r = (dac[i*3] & 63) * 255 / 63;
        unsigned g = (dac[i*3+1] & 63) * 255 / 63;
        unsigned b = (dac[i*3+2] & 63) * 255 / 63;
        colors[i] = (r << 16) | (g << 8) | b;
    }
}

void ld_video_present(const unsigned char *pixels)
{
    ld_video_present_size(pixels, 320, 200);
}

void ld_video_present_size(const unsigned char *pixels, unsigned width, unsigned height)
{
    unsigned i;
    ld_video_set_size(width, height);
    if (pixels != framebuffer) memcpy(framebuffer, pixels, width * height);
    for (i = 0; i < width * height; ++i) rgbframe[i] = colors[framebuffer[i]];
    if (window) { InvalidateRect(window, NULL, FALSE); UpdateWindow(window); }
    ld_pump_events();
}

void ld_timer_start(void)
{
    QueryPerformanceCounter(&timer_origin); timer_delivered = 0; timer_live = 0; timer_running = 1;
}
void ld_timer_start_live(void)
{
    QueryPerformanceCounter(&timer_origin); timer_delivered = 0; timer_live = 1; timer_running = 1;
}
void ld_timer_stop(void) { timer_running = 0; }
void ld_timer_tick(void) { timerhandler(); }
double ld_timer_hz(void) { return (double)timer_rate / timer_divisor; }

void ld_timer_set_bios_chain(int enabled)
{
    unsigned rate = enabled ? 1193182u : 120u;
    unsigned divisor = enabled ? 65536u : 1u;
    if (timer_rate == rate && timer_divisor == divisor) return;
    /* TaskMan captures INT 8 when the first MIDI task starts. Its old-vector
     * chain runs once per 65536 PIT clocks; the game's handler itself still
     * performs the original six clock/input updates when music is enabled. */
    if (timer_running && !timer_live) ld_pump_events();
    timer_rate = rate; timer_divisor = divisor;
    if (!timer_live) { QueryPerformanceCounter(&timer_origin); timer_delivered = 0; }
}

void ld_pump_events(void)
{
    MSG message;
    ld_audio_poll();
    while (PeekMessageA(&message, NULL, 0, 0, PM_REMOVE)) {
        if (message.message == WM_QUIT) quitting = 1;
        TranslateMessage(&message); DispatchMessageA(&message);
    }
    winmouse_recenter(&mouse);
    if (timer_running) {
        LARGE_INTEGER now; uint64_t due;
        QueryPerformanceCounter(&now);
        due = (uint64_t)(now.QuadPart - timer_origin.QuadPart) * (timer_live ? LD_CLOCK_HZ : timer_rate) /
              ((uint64_t)frequency.QuadPart * (timer_live ? 1u : timer_divisor));
        while (timer_delivered < due) {
            ++timer_delivered;
            if (timer_live) ld_game_timer_tick(); else ld_timer_tick();
        }
    }
}

int ld_quit_requested(void) { return quitting; }
int ld_mouse_available(void) { return mouse_available; }
void ld_mouse_read(short *dx, short *dy, short *buttons)
{
    *dx = mouse_x; *dy = mouse_y; *buttons = mouse_buttons; mouse_x = mouse_y = 0;
}
void ld_sleep(unsigned milliseconds) { Sleep(milliseconds); ld_pump_events(); }
int ld_kbhit(void)
{
    unsigned i; ld_pump_events();
    for (i=0; i<256; ++i) if (keystatus[i]) return 1;
    return 0;
}
int ld_getch(void)
{
    if (ld_headless) ld_fatal("keyboard confirmation requested during headless validation");
    while (!ld_kbhit() && !quitting) ld_sleep(1);
    return 13;
}
void ld_fatal(const char *message)
{
    fprintf(stderr, "LameDuke32: %s\n", message); fflush(stderr);
    ld_platform_shutdown(); exit(3);
}

void ld_platform_shutdown(void)
{
    timer_running = 0;
    winmouse_shutdown(&mouse); clear_mouse(); mouse_available = 0;
    if (window) { DestroyWindow(window); window = NULL; }
}

int ld_save_screenshot(const char *path)
{
    FILE *file = ld_fopen(path, "wb"); unsigned i;
    if (!file) return -1;
    fprintf(file, "P6\n%u %u\n255\n", video_width, video_height);
    for (i=0; i<video_width*video_height; ++i) {
        uint32_t rgb = colors[framebuffer[i]];
        unsigned char triple[3] = {rgb>>16, rgb>>8, rgb};
        if (fwrite(triple, 1, 3, file) != 3) { fclose(file); return -1; }
    }
    return fclose(file);
}

/* Vector symbols remain for excluded DOS startup paths. The portable raster
 * unit models the VGA registers used by the game's sixteen-color map view. */
unsigned inp(unsigned port) { (void)port; ld_fatal("unexpected DOS port input"); return 0; }
void (*_dos_getvect(unsigned vector))(void) { (void)vector; return NULL; }
void _dos_setvect(unsigned vector, void (*handler)(void)) { (void)vector; (void)handler; }
