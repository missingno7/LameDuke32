/* Translate historical framebuffer/palette/input semantics to the shared host.
 * Window management, event collection, cursor capture and scaling live there. */
#include "ld_host.h"
#include "ld_runtime.h"
#include "sdl2host.h"
#include "softsurface.h"
#include <climits>
#include <cstdio>
#include <cstring>
#include <cstdlib>

extern "C" {
extern volatile unsigned char keystatus[256];
void ld_game_reset_mouse(void);
void ld_clock_poll(void);
void ld_audio_poll(void);
}

// Stable historical screen backing: VGA/map modes share this address.
static unsigned char framebuffer[640*480];
static unsigned char palette[256][4];
static unsigned width = 320, height = 200;
static short mouse_x, mouse_y, mouse_buttons;
static bool quitting;

static void reset_input()
{
    for (unsigned i = 0; i < 256; ++i) keystatus[i] = 0;
    mouse_x = mouse_y = mouse_buttons = 0;
    ld_game_reset_mouse();
}

int ld_video_init(void)
{
    if (!ld_runtime_ready()) return -1;
    ld_video_set_size(width, height);
    if (ld_headless) return 0;
    if (sdl2InitVideo() != 0) return -1;
    sdl2SetInputResetCallback(reset_input);
    if (!sdl2GetWindow() && !sdl2CreateWindow("LameDuke32 - historical software renderer",
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 960, 600, SDL_WINDOW_RESIZABLE)) return -1;
    sdl2_window_mode request = {960, 600, 0, 0, 0, 0, 0, 0, 0};
    sdl2_window_result result;
    if (sdl2SetWindowMode(request, &result) != 0) return -1;
    quitting = false;
    return sdl2SetRelativeMouse(true);
}

void *ld_window_handle(void) { return sdl2NativeWindow(); }
unsigned char *ld_framebuffer(void) { return framebuffer; }

void ld_video_set_size(unsigned x, unsigned y)
{
    if (!((x == 320 && y == 200) || (x == 640 && (y == 350 || y == 480))))
        ld_fatal("unsupported historical display dimensions");
    vec2_t source = softsurface_getBufferResolution();
    if (source.x != (int)x || source.y != (int)y)
    {
        if (!softsurface_initialize({(int)x, (int)y}, {(int)x, (int)y}))
            ld_fatal("cannot initialize the shared indexed surface");
        softsurface_setPalette(palette, 0xff0000, 0xff00, 0xff);
    }
    width = x;
    height = y;
}

static void set_palette(unsigned char const *dac, unsigned count)
{
    for (unsigned i = 0; i < count; ++i)
        for (unsigned channel = 0; channel < 3; ++channel)
            palette[i][channel] = (dac[i*3+channel] & 63)*255/63;
    softsurface_setPalette(palette, 0xff0000, 0xff00, 0xff);
}
void ld_video_palette16(unsigned char const *dac) { set_palette(dac, 16); }
void ld_video_palette(unsigned char const *dac) { set_palette(dac, 256); }
void ld_video_present(unsigned char const *pixels) { ld_video_present_size(pixels, 320, 200); }

void ld_video_present_size(unsigned char const *pixels, unsigned x, unsigned y)
{
    ld_video_set_size(x, y);
    if (pixels != framebuffer) std::memcpy(framebuffer, pixels, size_t(x)*y);
    std::memcpy(softsurface_getBuffer(), framebuffer, size_t(x)*y);
    if (sdl2GetWindow() && !sdl2WindowMinimized())
    {
        SDL_Surface *surface;
        if (sdl2PresentSoftware(&surface) != 0) ld_fatal(SDL_GetError());
    }
    ld_pump_events();
}

static short add_delta(short previous, int delta)
{
    int64_t sum = int64_t(previous)+delta;
    return short(sum < SHRT_MIN ? SHRT_MIN : sum > SHRT_MAX ? SHRT_MAX : sum);
}

void ld_pump_events(void)
{
    ld_audio_poll();
    SDL_Event event;
    while (sdl2PollEvent(&event))
    {
        if (!sdl2EventForWindow(event)) continue;
        switch (event.type)
        {
        case SDL_QUIT: quitting = true; break;
        case SDL_WINDOWEVENT:
            if (event.window.event == SDL_WINDOWEVENT_CLOSE) quitting = true;
            break;
        case SDL_KEYDOWN: case SDL_KEYUP:
            if (sdl2WindowActive() && (unsigned)event.key.keysym.scancode < SDL_NUM_SCANCODES)
            {
                unsigned code = sdl2KeyTranslation()[event.key.keysym.scancode];
                if (code) keystatus[code] = event.type == SDL_KEYDOWN;
            }
            break;
        case SDL_MOUSEMOTION:
            if (sdl2RelativeMouseActive())
            {
                mouse_x = add_delta(mouse_x, event.motion.xrel);
                mouse_y = add_delta(mouse_y, event.motion.yrel);
            }
            break;
        case SDL_MOUSEBUTTONDOWN: case SDL_MOUSEBUTTONUP:
            if (sdl2RelativeMouseActive())
            {
                unsigned bit = event.button.button == SDL_BUTTON_LEFT ? 1 : event.button.button == SDL_BUTTON_RIGHT ? 2 : 0;
                if (event.type == SDL_MOUSEBUTTONDOWN) mouse_buttons |= bit;
                else mouse_buttons &= ~bit;
            }
            break;
        case SDL_DROPFILE: case SDL_DROPTEXT: SDL_free(event.drop.file); break;
        }
    }
    ld_clock_poll();
}

int ld_quit_requested(void) { return quitting; }
int ld_mouse_available(void) { return !ld_headless && sdl2GetWindow(); }
void ld_mouse_read(short *x, short *y, short *buttons)
{
    *x = mouse_x; *y = mouse_y; *buttons = mouse_buttons;
    mouse_x = mouse_y = 0;
}
void ld_sleep(unsigned milliseconds) { SDL_Delay(milliseconds); ld_pump_events(); }
int ld_kbhit(void)
{
    ld_pump_events();
    for (unsigned i = 0; i < 256; ++i) if (keystatus[i]) return 1;
    return 0;
}
int ld_getch(void)
{
    if (ld_headless) ld_fatal("keyboard confirmation requested during headless validation");
    while (!ld_kbhit() && !quitting) ld_sleep(1);
    return 13;
}
void ld_fatal(char const *message)
{
    std::fprintf(stderr, "LameDuke32: %s\n", message);
    std::fflush(stderr);
    std::exit(3);
}
void ld_platform_shutdown(void)
{
    ld_timer_stop();
    sdl2QuitVideo();
    softsurface_destroy();
    reset_input();
}
int ld_save_screenshot(char const *path)
{
    FILE *file = ld_fopen(path, "wb");
    if (!file) return -1;
    std::fprintf(file, "P6\n%u %u\n255\n", width, height);
    for (unsigned i = 0; i < width*height; ++i)
        if (std::fwrite(palette[framebuffer[i]], 1, 3, file) != 3) { std::fclose(file); return -1; }
    return std::fclose(file);
}
