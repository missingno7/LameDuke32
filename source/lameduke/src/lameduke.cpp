#include "lameduke.h"
#include "demo.h"

#include "build.h"

#include <vector>

const char *AppProperName = "LameDuke";
const char *AppTechnicalName = "lameduke32";

void app_crashhandler(void) {}
void faketimerhandler(void) {}
const char *G_DefaultDefFile(void) { return "lameduke.def"; }
extern "C" void M32RunScript(const char *) {}
#ifdef POLYMER
void G_Polymer_UnInit(void) {}
#endif

int app_main(int argc, char const *const *args)
{
    std::vector<char const *> argv = { args[0] };
    for (int i = 1; i < argc; ++i)
    {
        int const parsed = lameduke::parseContentOption(argc, args, i);
        if (parsed < 0)
            return 2;
        if (!parsed)
            argv.push_back(args[i]);
    }
    argc = int(argv.size());
    argv.push_back(nullptr);
    for (int i = 1; i < argc; ++i)
        if (!strcmp(argv[i], "--headless") || !strcmp(argv[i], "--screenshot-at"))
            return lameduke::runHeadlessReplay(argc, argv.data());
    for (int i = 1; i < argc; ++i)
    {
        if (!strcmp(argv[i], "--map-view") || !strcmp(argv[i], "--capture") || argv[i][0] != '-')
            return lameduke::runMapViewer(argc, argv.data());
        if (!strcmp(argv[i], "--assets") || !strcmp(argv[i], "--data") ||
            !strcmp(argv[i], "--userdir") || !strcmp(argv[i], "--exec") || !strcmp(argv[i], "--smoke") || !strcmp(argv[i], "-map"))
            ++i;
    }

    return lameduke::runFrontend(argc, argv.data());
}
