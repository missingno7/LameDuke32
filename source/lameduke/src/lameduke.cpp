#include "lameduke.h"

#include "build.h"
#include "renderlayer.h"

const char *AppProperName = "LameDuke";
const char *AppTechnicalName = "lameduke32";

#if defined RENDERTYPESDL && !defined __APPLE__ && !defined EDUKE32_TOUCH_DEVICES
extern "C" {
static Uint8 iconPixel[] = { 0, 0, 0, 0 };
struct sdlappicon sdlappicon = { 1, 1, iconPixel };
}
#endif

// This viewer has no startup dialog.
#ifdef STARTUP_SETUP_WINDOW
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

    return lameduke::runMapViewer(argc, argv);
}
