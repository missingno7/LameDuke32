// Host responsibilities extracted from the SDL frontend; shared by both worlds.
#include "compat.h"
#if defined RENDERTYPESDL
#include "sdl2host.h"
#if SDL_MAJOR_VERSION >= 2
#include "softsurface.h"

static SDL_Window *window;
static bool video_owned, focused, minimized, closing, grab_requested, relative_active;
static void (*reset_input)();

static void resetInput() { if (reset_input) reset_input(); }

void sdl2Prepare()
{
    SDL_SetMainReady();
#if defined _WIN32 && !defined _MSC_VER
# if defined SDL_HINT_WINDOWS_DISABLE_THREAD_NAMING
    SDL_SetHint(SDL_HINT_WINDOWS_DISABLE_THREAD_NAMING, "1");
# endif
# if defined SDL_HINT_XINPUT_ENABLED
    if (Bgetenv("EDUKE32_NO_XINPUT")) SDL_SetHint(SDL_HINT_XINPUT_ENABLED, "0");
# endif
#endif
#ifdef SDL_HINT_NO_SIGNAL_HANDLERS
    SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
#endif
#ifdef SDL_HINT_VIDEO_HIGHDPI_DISABLED
    SDL_SetHint(SDL_HINT_VIDEO_HIGHDPI_DISABLED, "1");
#endif
#ifdef SDL_HINT_MOUSE_FOCUS_CLICKTHROUGH
    SDL_SetHint(SDL_HINT_MOUSE_FOCUS_CLICKTHROUGH, "0");
#endif
#ifdef SDL_HINT_AUDIO_RESAMPLING_MODE
    SDL_SetHint(SDL_HINT_AUDIO_RESAMPLING_MODE, "3");
#endif
#ifdef SDL_HINT_MOUSE_RELATIVE_SCALING
    SDL_SetHint(SDL_HINT_MOUSE_RELATIVE_SCALING, "0");
#endif
}

int sdl2InitVideo()
{
    if (video_owned) return 0;
    if (SDL_InitSubSystem(SDL_INIT_VIDEO) != 0) return -1;
    video_owned = true;
    return 0;
}

static int syncRelativeMouse()
{
    bool const active = window && grab_requested && focused && !minimized && !closing;
    if (active == relative_active) return 0;
    if (window)
    {
#if defined _WIN32 && !SDL_VERSION_ATLEAST(2, 0, 13)
        // Same pre-2.0.13 SDL workaround as the frontend, with client geometry
        // supplied by the window rather than engine viewport globals.
        SDL_SysWMinfo wm{};
        SDL_VERSION(&wm.version);
        if (SDL_GetWindowWMInfo(window, &wm) && wm.subsystem == SDL_SYSWM_WINDOWS)
        {
            RECT rect;
            GetClientRect(wm.info.win.window, &rect);
            MapWindowPoints(wm.info.win.window, nullptr, (POINT *)&rect, 2);
            ClipCursor(active ? &rect : nullptr);
        }
#else
        SDL_SetWindowGrab(window, active ? SDL_TRUE : SDL_FALSE);
#endif
    }
    if (SDL_SetRelativeMouseMode(active ? SDL_TRUE : SDL_FALSE) != 0)
    {
        if (window) SDL_SetWindowGrab(window, SDL_FALSE);
#ifdef _WIN32
        ClipCursor(nullptr);
#endif
        resetInput();
        return -1;
    }
    relative_active = active;
    resetInput();
    return 0;
}

SDL_Window *sdl2CreateWindow(char const *title, int x, int y, int width, int height, uint32_t flags)
{
    if (window) { SDL_SetError("application window already exists"); return nullptr; }
    window = SDL_CreateWindow(title, x, y, width, height, flags);
    if (!window) return nullptr;
    uint32_t state = SDL_GetWindowFlags(window);
    focused = (state & SDL_WINDOW_INPUT_FOCUS) != 0;
    minimized = (state & SDL_WINDOW_MINIMIZED) != 0;
    closing = grab_requested = relative_active = false;
    return window;
}

SDL_Window *sdl2GetWindow() { return window; }
bool sdl2WindowActive() { return window && focused && !minimized && !closing; }
bool sdl2WindowMinimized() { return minimized; }
bool sdl2RelativeMouseActive() { return relative_active && grab_requested && sdl2WindowActive(); }
void sdl2SetInputResetCallback(void (*callback)()) { reset_input = callback; }
int sdl2SetRelativeMouse(bool requested)
{
    // The application owns quit confirmation. A close event suspends capture;
    // an explicit later request may resume it without recreating the window.
    if (requested) closing = false;
    grab_requested = requested;
    return syncRelativeMouse();
}

void sdl2DestroyWindow()
{
    closing = true;
    grab_requested = false;
    syncRelativeMouse();
    if (window) SDL_DestroyWindow(window);
    window = nullptr;
    focused = minimized = relative_active = false;
    resetInput();
}

void sdl2QuitVideo()
{
    sdl2DestroyWindow();
    if (video_owned) SDL_QuitSubSystem(SDL_INIT_VIDEO);
    video_owned = false;
    reset_input = nullptr;
}

void *sdl2NativeWindow()
{
#ifdef _WIN32
    SDL_SysWMinfo wm{};
    SDL_VERSION(&wm.version);
    if (window && SDL_GetWindowWMInfo(window, &wm) && wm.subsystem == SDL_SYSWM_WINDOWS)
        return wm.info.win.window;
#endif
    return nullptr;
}

bool sdl2EventForWindow(SDL_Event const &event)
{
    if (!window) return false;
    uint32_t id = SDL_GetWindowID(window);
    switch (event.type)
    {
    case SDL_WINDOWEVENT: return event.window.windowID == id;
    case SDL_KEYDOWN: case SDL_KEYUP: return event.key.windowID == id;
    case SDL_TEXTINPUT: return event.text.windowID == id;
    case SDL_MOUSEMOTION: return event.motion.windowID == id;
    case SDL_MOUSEBUTTONDOWN: case SDL_MOUSEBUTTONUP: return event.button.windowID == id;
    case SDL_MOUSEWHEEL: return event.wheel.windowID == id;
    default: return true;
    }
}

int sdl2PollEvent(SDL_Event *event)
{
    if (!SDL_PollEvent(event)) return 0;
    if (event->type == SDL_QUIT)
    {
        closing = true;
        syncRelativeMouse();
        resetInput();
    }
    else if (event->type == SDL_WINDOWEVENT && sdl2EventForWindow(*event))
    {
        bool reset = false;
        switch (event->window.event)
        {
        case SDL_WINDOWEVENT_FOCUS_GAINED: focused = true; break;
        case SDL_WINDOWEVENT_FOCUS_LOST: focused = false; reset = true; break;
        case SDL_WINDOWEVENT_MINIMIZED: minimized = true; reset = true; break;
        case SDL_WINDOWEVENT_RESTORED: case SDL_WINDOWEVENT_MAXIMIZED: minimized = false; break;
        case SDL_WINDOWEVENT_CLOSE: closing = true; reset = true; break;
        }
        syncRelativeMouse();
        if (reset) resetInput();
    }
    return 1;
}

int sdl2SetWindowMode(sdl2_window_mode const &mode, sdl2_window_result *result)
{
    if (!window || mode.width <= 0 || mode.height <= 0 || !result) return SDL_SetError("invalid window mode request");
    int current = SDL_GetWindowDisplayIndex(window);
    int display = mode.display >= 0 && mode.display < SDL_GetNumVideoDisplays() ? mode.display : current;
    SDL_DisplayMode desktop;
    if (SDL_GetDesktopDisplayMode(display, &desktop) != 0) return -1;
    bool position_valid = mode.position_valid && current == display &&
        mode.x+mode.width >= 0 && mode.y+mode.height >= 0 && mode.x <= desktop.w && mode.y <= desktop.h;
    int refresh = desktop.refresh_rate;
    if (mode.fullscreen)
    {
        SDL_DisplayMode requested = {0, mode.width, mode.height, mode.max_refresh, nullptr}, matched;
        if (!SDL_GetClosestDisplayMode(display, &requested, &matched)) return -1;
        if (SDL_SetWindowDisplayMode(window, &matched) != 0) return -1;
        refresh = matched.refresh_rate;
    }
    SDL_SetWindowSize(window, mode.width, mode.height);
    if (SDL_SetWindowFullscreen(window, mode.fullscreen ? SDL_WINDOW_FULLSCREEN : 0) != 0) return -1;
    if (mode.fullscreen)
        SDL_SetWindowPosition(window, SDL_WINDOWPOS_UNDEFINED_DISPLAY(display), SDL_WINDOWPOS_UNDEFINED_DISPLAY(display));
    else
    {
        bool borderless = mode.borderless == 1 || (mode.borderless == 2 && desktop.w == mode.width && desktop.h == mode.height);
        SDL_SetWindowBordered(window, borderless ? SDL_FALSE : SDL_TRUE);
        SDL_SetWindowPosition(window, position_valid ? mode.x : (int)SDL_WINDOWPOS_CENTERED_DISPLAY(display),
                            position_valid ? mode.y : (int)SDL_WINDOWPOS_CENTERED_DISPLAY(display));
    }
    SDL_FlushEvent(SDL_WINDOWEVENT);
    // A mode change can flush the focus event; synchronize actual host state.
    uint32_t state = SDL_GetWindowFlags(window);
    focused = (state & SDL_WINDOW_INPUT_FOCUS) != 0;
    minimized = (state & SDL_WINDOW_MINIMIZED) != 0;
    if (syncRelativeMouse() != 0) return -1;
    *result = {display, position_valid, refresh};
    return 0;
}

int sdl2PresentSoftware(SDL_Surface **surface)
{
    return sdl2PresentSoftwareAspect(surface, 0, 0);
}

int sdl2PresentSoftwareAspect(SDL_Surface **surface, int aspectWidth, int aspectHeight)
{
    if (!window || !surface) return SDL_SetError("no software window");
    *surface = SDL_GetWindowSurface(window);
    if (!*surface) return -1;
    SDL_Surface *target = *surface;
    if (target->w <= 0 || target->h <= 0) return 0;
    SDL_Rect view = {0, 0, target->w, target->h};
    if (aspectWidth > 0 && aspectHeight > 0)
    {
        if (int64_t(view.w) * aspectHeight > int64_t(view.h) * aspectWidth)
            view.w = int64_t(view.h) * aspectWidth / aspectHeight;
        else
            view.h = int64_t(view.w) * aspectHeight / aspectWidth;
        if (view.w < 1) view.w = 1;
        if (view.h < 1) view.h = 1;
        view.x = (target->w - view.w) / 2;
        view.y = (target->h - view.h) / 2;
        if ((view.w != target->w || view.h != target->h) &&
            SDL_FillRect(target, nullptr, SDL_MapRGB(target->format, 0, 0, 0)) != 0)
            return -1;
    }
    if (!softsurface_setDestinationResolution({view.w, view.h}) ||
        !softsurface_setFormat(target->format->Rmask, target->format->Gmask, target->format->Bmask))
        return SDL_SetError("unsupported software surface");
    if (SDL_MUSTLOCK(target) && SDL_LockSurface(target) != 0) return -1;
    auto *pixels = static_cast<uint8_t *>(target->pixels) +
        size_t(view.y) * target->pitch + size_t(view.x) * target->format->BytesPerPixel;
    bool success = softsurface_blitBufferPitch(pixels, target->format->BitsPerPixel, target->pitch);
    if (SDL_MUSTLOCK(target)) SDL_UnlockSurface(target);
    if (!success) return SDL_SetError("invalid software surface layout");
    return SDL_UpdateWindowSurface(window);
}
#endif // SDL 2
#endif // RENDERTYPESDL
