// Real SDL event queue and production adapter; no historical world linked.
#include "ld_host.h"
#include "ld_runtime.h"
#include "sdl2host.h"
#include "softsurface.h"
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#undef main

void test_softsurface();
static unsigned resets, clocks, audio_polls;
static bool capture_failure = true, captured;
extern "C" {
// The SDL dummy driver has no relative-mode implementation. Simulate only
// that hardware capability; events, windows and surfaces still use real SDL.
int __wrap_SDL_SetRelativeMouseMode(SDL_bool enabled)
{
    if (capture_failure && enabled) return SDL_SetError("injected capture failure");
    captured = enabled;
    return 0;
}
int ld_headless;
volatile unsigned char keystatus[256];
void ld_game_reset_mouse() { ++resets; }
void ld_clock_poll() { ++clocks; }
void ld_timer_stop() {}
void ld_audio_poll() { ++audio_polls; }
FILE *ld_fopen(char const *name, char const *mode) { return std::fopen(name, mode); }
}
static void check(bool value, char const *message)
{
    if (!value) { std::fprintf(stderr, "SDL adapter: %s (%s)\n", message, SDL_GetError()); std::abort(); }
}
static void push(SDL_Event event)
{
    check(SDL_PushEvent(&event) == 1, "cannot enqueue event");
    ld_pump_events();
}
static void window_event(uint8_t kind)
{
    SDL_Event event{};
    event.type = SDL_WINDOWEVENT;
    event.window.windowID = SDL_GetWindowID(sdl2GetWindow());
    event.window.event = kind;
    push(event);
}
static void key(uint32_t type, SDL_Scancode code, bool own = true)
{
    SDL_Event event{};
    event.type = type;
    event.key.windowID = SDL_GetWindowID(sdl2GetWindow()) + !own;
    event.key.keysym.scancode = code;
    push(event);
}
static void check_palette(SDL_Surface *surface, unsigned x, unsigned y)
{
    uint32_t pixel = 0;
    std::memcpy(&pixel, (uint8_t *)surface->pixels+y*surface->pitch+x*surface->format->BytesPerPixel,
                surface->format->BytesPerPixel);
    uint8_t red, green, blue;
    SDL_GetRGB(pixel, surface->format, &red, &green, &blue);
    auto view = softsurface_getDestinationBufferResolution();
    unsigned left = (surface->w - view.x) / 2, top = (surface->h - view.y) / 2;
    if (x < left || x >= left + unsigned(view.x) || y < top || y >= top + unsigned(view.y))
    {
        check(!red && !green && !blue, "black aspect bars");
        return;
    }
    const auto *source = ld_video_target();
    unsigned i = source->pixels[((y-top)*source->height/view.y)*source->pitch +
                                (x-left)*source->width/view.x];
    check(red == ((i*3)&63)*255/63 && green == ((i*3+1)&63)*255/63 &&
          blue == ((i*3+2)&63)*255/63, "DAC palette and nearest-neighbor source pixel");
}
static void check_native_hidden_window()
{
    check(sdl2InitVideo() == 0, "native video initialization");
    check(sdl2CreateWindow("LameDuke shared host test", 0, 0, 96, 64, SDL_WINDOW_HIDDEN) != nullptr,
          "native hidden window creation");
    capture_failure = false;
    check(ld_video_init() == 0, "native hidden game adapter initialization");
    check((SDL_GetWindowFlags(sdl2GetWindow()) & SDL_WINDOW_HIDDEN) != 0,
          "native test window must remain hidden");
    check(!sdl2WindowActive() && !captured, "hidden window must not capture desktop input");
    auto pixels = ld_framebuffer();
    for (unsigned i = 0; i < 320*200; ++i) pixels[i] = i&255;
    unsigned char palette[256*3];
    for (unsigned i = 0; i < sizeof(palette); ++i) palette[i] = i&63;
    ld_video_palette(palette);
    ld_video_present(pixels);
    SDL_Surface *surface = SDL_GetWindowSurface(sdl2GetWindow());
    check(surface && surface->pixels, "native window surface");
    check_palette(surface, 0, 0);
    check_palette(surface, surface->w-1, surface->h-1);
    SDL_SetWindowSize(sdl2GetWindow(), 73, 41);
    ld_video_present(pixels);
    check_palette(SDL_GetWindowSurface(sdl2GetWindow()), 72, 40);
    check_palette(SDL_GetWindowSurface(sdl2GetWindow()), 36, 20);
    check(!captured, "native presentation must not capture desktop input");
    ld_platform_shutdown();
    ld_runtime_shutdown();
    std::puts("shared SDL2 native hidden window, resize and palette checks passed");
}

int main(int argc, char **argv)
{
    bool native_hidden = argc == 2 && std::strcmp(argv[1], "--native-hidden") == 0;
#ifdef _WIN32
    if (native_hidden) SDL_setenv("SDL_VIDEODRIVER", "windows", 1);
    else
#endif
    // A real SDL dummy device keeps automation from capturing the desktop cursor.
    SDL_setenv("SDL_VIDEODRIVER", "dummy", 1);
    ld_runtime_init();
    test_softsurface();
    if (native_hidden) { check_native_hidden_window(); return 0; }
    check(ld_video_init() != 0 && !captured, "capture failure must not select a fallback");
    capture_failure = false;
    check(ld_video_init() == 0, "video initialization");
    ld_pump_events();
    window_event(SDL_WINDOWEVENT_FOCUS_GAINED);
    check(sdl2WindowActive(), "focus activation");
    check(sdl2RelativeMouseActive(), "relative capture");
    key(SDL_KEYDOWN, SDL_SCANCODE_W);
    key(SDL_KEYDOWN, SDL_SCANCODE_UP);
    check(keystatus[0x11] && keystatus[0xc8], "shared scancode translation");
    key(SDL_KEYUP, SDL_SCANCODE_W, false);
    check(keystatus[0x11], "other-window event isolation");
    key(SDL_KEYUP, SDL_SCANCODE_W);
    check(!keystatus[0x11], "key release");
    key(SDL_KEYDOWN, SDL_SCANCODE_UNKNOWN);
    check(!keystatus[0], "unmapped key");
    SDL_Event event{};
    event.type = SDL_MOUSEMOTION;
    event.motion.windowID = SDL_GetWindowID(sdl2GetWindow());
    event.motion.xrel = INT_MAX;
    event.motion.yrel = INT_MIN;
    push(event);
    event = {};
    event.type = SDL_MOUSEBUTTONDOWN;
    event.button.windowID = SDL_GetWindowID(sdl2GetWindow());
    event.button.button = SDL_BUTTON_RIGHT;
    push(event);
    short x, y, buttons;
    ld_mouse_read(&x, &y, &buttons);
    check(x == SHRT_MAX && y == SHRT_MIN && buttons == 2, "historical mouse accumulation");
    ld_mouse_read(&x, &y, &buttons);
    check(!x && !y && buttons == 2, "deltas consumed, buttons retained");
    unsigned before = resets;
    window_event(SDL_WINDOWEVENT_FOCUS_LOST);
    check(!sdl2RelativeMouseActive() && !sdl2WindowActive(), "focus capture release");
    ld_mouse_read(&x, &y, &buttons);
    check(!keystatus[0xc8] && !x && !y && !buttons && resets > before, "focus clears held input and menu latches");
    key(SDL_KEYDOWN, SDL_SCANCODE_W);
    check(!keystatus[0x11], "inactive key suppression");
    window_event(SDL_WINDOWEVENT_FOCUS_GAINED);
    window_event(SDL_WINDOWEVENT_MINIMIZED);
    check(!sdl2RelativeMouseActive(), "minimized capture release");
    window_event(SDL_WINDOWEVENT_RESTORED);
    check(sdl2RelativeMouseActive(), "restored capture");
    auto screen = ld_framebuffer();
    ld_video_set_size(640, 350);
    check(screen == ld_framebuffer(), "stable historical screen backing");
    ld_video_set_size(320, 200);
    for (unsigned i = 0; i < 320*200; ++i) screen[i] = i&255;
    unsigned char palette[256*3];
    for (unsigned i = 0; i < sizeof(palette); ++i) palette[i] = i&63;
    ld_video_palette(palette);
    ld_video_present(screen);
    SDL_Surface *surface = SDL_GetWindowSurface(sdl2GetWindow());
    check(surface && surface->pixels, "shared software presentation");
    check_palette(surface, 0, 0);
    check_palette(surface, surface->w-1, surface->h-1);
    check(softsurface_getDestinationBufferResolution().x == surface->w, "actual destination dimensions");
    SDL_SetWindowSize(sdl2GetWindow(), 31, 17);
    ld_video_present(screen);
    check_palette(SDL_GetWindowSurface(sdl2GetWindow()), 30, 16);
    check_palette(SDL_GetWindowSurface(sdl2GetWindow()), 15, 8);
    check(softsurface_getDestinationBufferResolution().x == 17 * 4 / 3 && screen == ld_framebuffer(), "resize preserves renderer buffer");
    window_event(SDL_WINDOWEVENT_CLOSE);
    check(ld_quit_requested() && !sdl2RelativeMouseActive(), "close releases capture");
    // Existing ports can turn a close request into a menu and keep playing.
    // The shared host must not leave capture permanently disabled afterwards.
    check(sdl2SetRelativeMouse(true) == 0 && sdl2RelativeMouseActive(),
          "explicit capture request resumes after cancelled close");
    window_event(SDL_WINDOWEVENT_CLOSE);
    check(!sdl2RelativeMouseActive(), "a later close releases capture again");
    check(audio_polls && clocks, "owner-thread audio and clock polling");
    ld_platform_shutdown();
    check(!sdl2GetWindow() && !SDL_WasInit(SDL_INIT_VIDEO), "video ownership teardown");
    ld_runtime_shutdown();
    std::puts("shared SDL2 host and LameDuke input/presentation adapter checks passed");
    return 0;
}
