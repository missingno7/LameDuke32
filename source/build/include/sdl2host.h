// Shared SDL2 host operations. No Build world, simulation clock or OSD state.
#ifndef BUILD_SDL2HOST_H
#define BUILD_SDL2HOST_H
#include "sdl_inc.h"
#if SDL_MAJOR_VERSION >= 2

struct sdl2_window_mode
{
    int width, height, display, fullscreen, borderless, max_refresh;
    int x, y, position_valid;
};
struct sdl2_window_result
{
    int display, position_valid, refresh;
};

void sdl2Prepare();
int sdl2InitVideo();
void sdl2QuitVideo();
SDL_Window *sdl2CreateWindow(char const *title, int x, int y, int width, int height, uint32_t flags);
SDL_Window *sdl2GetWindow();
void sdl2DestroyWindow();
void *sdl2NativeWindow();
int sdl2SetWindowMode(sdl2_window_mode const &mode, sdl2_window_result *result);
int sdl2PollEvent(SDL_Event *event);
bool sdl2EventForWindow(SDL_Event const &event);
bool sdl2WindowActive();
bool sdl2WindowMinimized();
// A close request suspends capture; an explicit true request acknowledges
// continuing with this window (for example after cancelling a quit dialog).
int sdl2SetRelativeMouse(bool requested);
bool sdl2RelativeMouseActive();
void sdl2SetInputResetCallback(void (*callback)());
uint8_t const *sdl2KeyTranslation();
int sdl2PresentSoftware(SDL_Surface **surface);
int sdl2PresentSoftwareAspect(SDL_Surface **surface, int aspectWidth, int aspectHeight);
#endif // SDL 2
#endif
