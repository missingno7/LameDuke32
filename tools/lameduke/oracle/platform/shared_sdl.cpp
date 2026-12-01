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

static ld_render_target target = {LD_CLASSIC_WIDTH, LD_CLASSIC_HEIGHT, LD_CLASSIC_PITCH, nullptr, nullptr};
static unsigned char *allocation;
static long *rows;
static unsigned char palette[256][4];
static unsigned width = LD_CLASSIC_WIDTH, height = LD_CLASSIC_HEIGHT;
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
    if (!target.pixels)
    {
        const size_t extent = size_t(target.pitch) * target.height;
        const size_t guard = target.pitch;
        allocation = static_cast<unsigned char *>(std::calloc(extent + 2 * guard, 1));
        rows = static_cast<long *>(std::malloc(sizeof(*rows) * target.height));
        if (!allocation || !rows) ld_fatal("cannot allocate indexed render target");
        target.pixels = allocation + guard;
        target.rows = rows;
        std::memset(allocation, 0xa5, guard);
        std::memset(target.pixels + extent, 0xa5, guard);
        for (long y = 0; y < target.height; ++y)
        {
            rows[y] = y * target.pitch;
            std::memset(target.pixels + rows[y] + target.width, 0xa5, target.pitch - target.width);
        }
    }
    ld_video_set_size(target.width, target.height);
    if (ld_headless) return 0;
    if (sdl2InitVideo() != 0) return -1;
    sdl2SetInputResetCallback(reset_input);
    const bool classic = target.width == LD_CLASSIC_WIDTH && target.height == LD_CLASSIC_HEIGHT;
    int windowWidth = classic ? 800 : int(600 * target.width / target.height);
    if (windowWidth < 1) windowWidth = 1;
    if (windowWidth > 1920) windowWidth = 1920;
    if (!sdl2GetWindow() && !sdl2CreateWindow("LameDuke32 - software renderer",
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, windowWidth, 600, SDL_WINDOW_RESIZABLE)) return -1;
    sdl2_window_mode request = {windowWidth, 600, 0, 0, 0, 0, 0, 0, 0};
    sdl2_window_result result;
    if (sdl2SetWindowMode(request, &result) != 0) return -1;
    quitting = false;
    return sdl2SetRelativeMouse(true);
}

void *ld_window_handle(void) { return sdl2NativeWindow(); }
unsigned char *ld_framebuffer(void) { return target.pixels; }
const ld_render_target *ld_video_target(void) { return &target; }

void ld_video_configure(unsigned x, unsigned y)
{
    if (target.pixels || x < 2 || y < 2 || x > LD_MAX_RENDER_DIMENSION || y > LD_MAX_RENDER_DIMENSION)
        ld_fatal("invalid render target dimensions");
    target.width = x;
    target.height = y;
    target.pitch = (x + 3u) & ~3u;
}

void ld_video_check_target(void)
{
#ifndef NDEBUG
    const size_t extent = size_t(target.pitch) * target.height;
    for (long x = 0; x < target.pitch; ++x)
        if (allocation[x] != 0xa5 || target.pixels[extent + x] != 0xa5)
            ld_fatal("render target row guard overwritten");
    if (target.pitch != target.width)
        for (long y = 0; y < target.height; ++y)
            for (long x = target.width; x < target.pitch; ++x)
                if (target.pixels[rows[y] + x] != 0xa5)
                    ld_fatal("render target pitch guard overwritten");
#endif
}

void ld_video_set_size(unsigned x, unsigned y)
{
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
static void present_pixels(unsigned char const *pixels, unsigned x, unsigned y, size_t pitch)
{
    ld_video_set_size(x, y);
    auto *surfacePixels = softsurface_getBuffer();
    for (unsigned row = 0; row < y; ++row)
        std::memcpy(surfacePixels + size_t(row) * x, pixels + row * pitch, x);
    if (sdl2GetWindow() && !sdl2WindowMinimized())
    {
        SDL_Surface *surface;
        const bool classic = x == LD_CLASSIC_WIDTH && y == LD_CLASSIC_HEIGHT;
        if (sdl2PresentSoftwareAspect(&surface, classic ? 4 : x, classic ? 3 : y) != 0)
            ld_fatal(SDL_GetError());
    }
    ld_pump_events();
}

void ld_video_present(unsigned char const *pixels)
{
    ld_video_check_target();
    present_pixels(pixels, target.width, target.height, target.pitch);
}

void ld_video_present_size(unsigned char const *pixels, unsigned x, unsigned y)
{
    // The VGA map used the same backing as the classic game screen.
    if (target.width == LD_CLASSIC_WIDTH && target.height == LD_CLASSIC_HEIGHT &&
        pixels != target.pixels && size_t(x) * y >= size_t(target.pitch) * target.height)
        std::memcpy(target.pixels, pixels, size_t(target.pitch) * target.height);
    present_pixels(pixels, x, y, x);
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
    std::free(allocation);
    std::free(rows);
    allocation = nullptr;
    rows = nullptr;
    target.pixels = nullptr;
    target.rows = nullptr;
    reset_input();
}
static const unsigned char *screenshot_pixels(size_t &pitch)
{
    const bool game = width == target.width && height == target.height;
    pitch = game ? target.pitch : width;
    return game ? target.pixels : softsurface_getBuffer();
}

static bool capture_overlay, overlay_baseline_valid;
static unsigned char overlay_baseline[LD_CLASSIC_WIDTH * LD_CLASSIC_HEIGHT];

void ld_capture_frame_begin(int enabled)
{
    capture_overlay = enabled;
    overlay_baseline_valid = false;
}

void ld_capture_frame_before_overlay()
{
    if (!capture_overlay || target.width != LD_CLASSIC_WIDTH || target.height != LD_CLASSIC_HEIGHT)
        return;
    for (unsigned y = 0; y < LD_CLASSIC_HEIGHT; ++y)
        std::memcpy(overlay_baseline + y * LD_CLASSIC_WIDTH, target.pixels + y * target.pitch, LD_CLASSIC_WIDTH);
    overlay_baseline_valid = true;
}

int ld_write_indexed_frame(FILE *file)
{
    const bool planar = width != LD_CLASSIC_WIDTH || height != LD_CLASSIC_HEIGHT;
    if (std::fputc(planar, file) == EOF)
        return -1;
    unsigned char rgb[256 * 3];
    for (unsigned i = 0; i < 256; ++i)
        std::memcpy(rgb + 3*i, palette[i], 3);
    if (std::fwrite(rgb, 1, sizeof(rgb), file) != sizeof(rgb))
        return -1;
    size_t pitch;
    auto const *pixels = screenshot_pixels(pitch);
    unsigned char overlay_mask[sizeof(overlay_baseline) / 8] = {};
    for (unsigned y = 0; y < LD_CLASSIC_HEIGHT; ++y)
    {
        auto const *row = pixels + (y * height / LD_CLASSIC_HEIGHT) * pitch;
        if (planar)
        {
            // The legacy automap presents a 640x350 planar surface. Sample
            // the actual presented image into the comparison dimensions.
            unsigned char sampled[LD_CLASSIC_WIDTH];
            for (unsigned x = 0; x < LD_CLASSIC_WIDTH; ++x)
                sampled[x] = row[x * width / LD_CLASSIC_WIDTH];
            if (std::fwrite(sampled, 1, sizeof(sampled), file) != sizeof(sampled))
                return -1;
            continue;
        }
        if (std::fwrite(row, 1, LD_CLASSIC_WIDTH, file) != LD_CLASSIC_WIDTH)
            return -1;
        if (overlay_baseline_valid)
            for (unsigned x = 0; x < LD_CLASSIC_WIDTH; ++x)
            {
                unsigned const i = y * LD_CLASSIC_WIDTH + x;
                if (row[x] != overlay_baseline[i])
                    overlay_mask[i >> 3] |= 1u << (i & 7);
            }
    }
    return std::fwrite(overlay_mask, 1, sizeof(overlay_mask), file) == sizeof(overlay_mask) ? 0 : -1;
}

int ld_save_screenshot(char const *path)
{
    FILE *file = ld_fopen(path, "wb");
    if (!file) return -1;
    std::fprintf(file, "P6\n%u %u\n255\n", width, height);
    size_t pitch;
    const unsigned char *pixels = screenshot_pixels(pitch);
    for (unsigned y = 0; y < height; ++y)
        for (unsigned x = 0; x < width; ++x)
            if (std::fwrite(palette[pixels[y * pitch + x]], 1, 3, file) != 3) {
                std::fclose(file);
                return -1;
            }
    return std::fclose(file);
}
