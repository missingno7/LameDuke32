#include "lameduke.h"

#include "build.h"
#include "renderlayer.h"

#if __has_include("config.h")
#include "config.h"
#endif

namespace lameduke
{
int runInteractive(int argc, const char *const *argv);
}

const char *AppProperName = "LameDuke";
const char *AppTechnicalName = "lameduke32";

#if defined RENDERTYPESDL && !defined __APPLE__ && !defined EDUKE32_TOUCH_DEVICES && !__has_include("startwin.game.h")
extern "C" {
static Uint8 iconPixel[] = { 0, 0, 0, 0 };
struct sdlappicon sdlappicon = { 1, 1, iconPixel };
}
#endif

// TODO(cp2-merge): remove the standalone-lane startwin placeholders.
#if defined STARTUP_SETUP_WINDOW && !__has_include("startwin.game.h")
int32_t startwin_open(void) { return 0; }
int32_t startwin_close(void) { return 0; }
int32_t startwin_puts(const char *) { return 0; }
int32_t startwin_settitle(const char *) { return 0; }
int32_t startwin_idle(void *) { return 0; }
int32_t startwin_run(void) { return 0; }
bool startwin_isopen(void) { return false; }
#endif

void app_crashhandler(void) {}
void faketimerhandler(void) {}
const char *G_DefaultDefFile(void) { return "lameduke.def"; }
extern "C" void M32RunScript(const char *) {}
#ifdef POLYMER
void G_Polymer_UnInit(void) {}
#endif

int app_main(int argc, char const *const *argv)
{
    for (int i = 1; i < argc; ++i)
        if (!strcmp(argv[i], "--headless"))
            return lameduke::runHeadlessReplay(argc, argv);
    for (int i = 1; i < argc; ++i)
    {
        if (!strcmp(argv[i], "--smoke"))
            return lameduke::runInteractive(argc, argv);
        if (!strcmp(argv[i], "--map-view") || !strcmp(argv[i], "--capture") || argv[i][0] != '-')
            return lameduke::runMapViewer(argc, argv);
        if (!strcmp(argv[i], "--assets") || !strcmp(argv[i], "--data") ||
            !strcmp(argv[i], "--userdir") || !strcmp(argv[i], "--exec"))
            ++i;
    }

#if __has_include("config.h")
    return lameduke::runFrontend(argc, argv);
#else
    // TODO(cp2-merge): retain this fallback only for the SDL smoke harness.
    return lameduke::runInteractive(argc, argv);
#endif
}
