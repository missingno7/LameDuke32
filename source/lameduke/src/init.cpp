#include "lameduke.h"

#include "config.h"
#include "osdcmds.h"
#include "game_engine.h"
#include "osd.h"
#ifdef USE_OPENGL
#include "polymost.h"
#endif
#include "startwin.game.h"
#include "screenshot.h"
#include "timer.h"

#include <string>

extern "C" void FX_InitCvars();
namespace lameduke
{
namespace
{
bool loadArt()
{
    constexpr char kArtPattern[] = "TILES%03i.ART";
    for (int i = 0; i < 8; ++i)
    {
        char name[16];
        Bsnprintf(name, sizeof(name), kArtPattern, i);
        auto const file = kopen4load(name, 0);
        if (file == buildvfs_kfd_invalid)
        {
            LOG_F(ERROR, "Missing %s", name);
            return false;
        }
        if (kfilelength(file) < 16)
        {
            kclose(file);
            LOG_F(ERROR, "Truncated ART header in %s", name);
            return false;
        }
        artheader_t header;
        if (artReadHeader(file, name, &header) != 0)
            return false;
        kclose(file);
    }
    return artLoadFiles(kArtPattern, 32 << 20) == 0;
}

bool loadTables()
{
    auto const file = kopen4load("TABLES.DAT", 0);
    if (file == buildvfs_kfd_invalid)
        return false;

    constexpr int kTableBytes = 2 * 4096 + 320 * 2 + 3 * 1024;
    int16_t sine[2048], angles[320];
    bool const valid = kfilelength(file) == kTableBytes &&
                       !kread_and_test(file, sine, sizeof(sine)) &&
                       !klseek_and_test(file, 4096, SEEK_CUR) &&
                       !kread_and_test(file, angles, sizeof(angles));
    kclose(file);
    if (valid)
    {
        for (auto &value : sine)
            value = B_LITTLE16(value);
        for (auto &value : angles)
            value = B_LITTLE16(value);
        engineSet19941230Tables(sine, angles);
    }
    return valid;
}

bool loadLookups()
{
    auto const file = kopen4load("LOOKUP.DAT", 0);
    if (file == buildvfs_kfd_invalid)
        return false;

    uint8_t count;
    bool valid = !kread_and_test(file, &count, sizeof(count)) &&
                 kfilelength(file) == 1 + count * 257;
    for (int i = 0; valid && i < count; ++i)
    {
        uint8_t paletteIndex;
        char remap[256];
        valid = !kread_and_test(file, &paletteIndex, sizeof(paletteIndex)) &&
                paletteIndex > 0 &&
                !kread_and_test(file, remap, sizeof(remap));
        if (valid)
            paletteMakeLookupTable(paletteIndex, remap, 0, 0, 0, 0);
    }
    kclose(file);
    return valid;
}

bool ready;

int executeConfig(const char *path)
{
    auto const previous = pathsearchmode;
    pathsearchmode = 1;
    int const result = OSD_Exec(path);
    pathsearchmode = previous;
    return result;
}

bool loadContent()
{
    enginecompatibilitymode = ENGINE_19941230;
    if (!loadArt() || engineInit() != 0 || enginePostInit() != 0)
    {
        LOG_F(ERROR, "Could not initialize Build content: %s", engineerrstr);
        return false;
    }
    if (!loadTables() || !loadLookups())
    {
        LOG_F(ERROR, "Missing or invalid TABLES.DAT or LOOKUP.DAT.");
        return false;
    }
    palettePostLoadLookups();

    resetparallax();
    parallaxtype = 0;
    return true;
}

} // namespace

bool initializeContent(const char *assets, const char *userdir)
{
    if (addsearchpath(assets) != 0 || (userdir && addsearchpath(userdir) != 0) || enginePreInit())
        return false;
    if (loadContent())
        return true;
    engineUnInit();
    return false;
}

bool frontendReady() { return ready; }

bool frontendSetVideoMode(int width, int height, int depth, int full)
{
    auto const previousWidth = xres, previousHeight = yres, previousDepth = bpp, previousFull = fullscreen;
    bool const previousMode = in3dmode();
    if (videoSetGameMode(full, width, height, depth, 1) == 0 && bpp == depth)
    {
        frontendSyncVideoMode();
        return true;
    }
    if (previousMode)
    {
        videoResetMode();
        if (videoSetGameMode(previousFull, previousWidth, previousHeight, previousDepth, 1))
            quitevent = 1;
    }
    return false;
}

void frontendSyncVideoMode()
{
    if (in3dmode())
    {
        gSetup.width = xres;
        gSetup.height = yres;
        gSetup.depth = bpp;
        gSetup.fullscreen = fullscreen;
    }
}

int runFrontend(int argc, const char *const *argv)
{
    const char *assetsOverride = nullptr, *userdirOverride = nullptr, *startupScript = nullptr;
    const char *smokeDir = nullptr;
    int depthOverride = 0, fullscreenOverride = -1, launcherOverride = -1;
    for (int i = 1; i < argc; ++i)
    {
        auto const *arg = argv[i];
        if (!strcmp(arg, "--help"))
        {
            printf("%s [--data DIR] [--userdir DIR] [--setup|--no-setup] "
                   "[--classic|--polymost] [--original-water] [--fullscreen|--windowed] [--exec FILE]\n",
                   AppTechnicalName);
            printf("  --demo FILE --screenshot-at CURSOR FILE.ppm [--resolution WxH]\n");
            return 0;
        }
        if (!strcmp(arg, "--smoke"))
        {
            if (++i == argc)
                return 2;
            smokeDir = argv[i];
            continue;
        }
        if (!strcmp(arg, "--data") || !strcmp(arg, "--assets") || !strcmp(arg, "--userdir") || !strcmp(arg, "--exec"))
        {
            if (++i == argc)
            {
                LOG_F(ERROR, "Missing value for %s", arg);
                return 2;
            }
            if (!strcmp(arg, "--userdir"))
                userdirOverride = argv[i];
            else if (!strcmp(arg, "--exec"))
                startupScript = argv[i];
            else
                assetsOverride = argv[i];
        }
        else if (!strcmp(arg, "--classic") || !strcmp(arg, "--polymost"))
            depthOverride = !strcmp(arg, "--classic") ? 8 : 32;
        else if (!strcmp(arg, "--original-water"))
            waterreflectionoriginal_19941230 = true;
        else if (!strcmp(arg, "--fullscreen") || !strcmp(arg, "--windowed"))
            fullscreenOverride = !strcmp(arg, "--fullscreen");
        else if (!strcmp(arg, "--setup") || !strcmp(arg, "--no-setup"))
            launcherOverride = !strcmp(arg, "--setup");
        else
        {
            LOG_F(ERROR, "Unknown option %s", arg);
            return 2;
        }
    }

    std::string const smokeProfile = smokeDir ? std::string(smokeDir) + "/user" : "";
    if (!CONFIG_SetUserDirectory(smokeDir && !userdirOverride ? smokeProfile.c_str() : userdirOverride))
        return 1;
    auto const *userdir = CONFIG_UserDirectory();
    bool const haveConfig = CONFIG_ReadSetup();
    std::string const initialAssets = assetsOverride ? assetsOverride : gSetup.content;
    if (!haveConfig)
        CONFIG_ImportLegacy(initialAssets.c_str());
    wm_setapptitle(AppProperName);

#ifdef STARTUP_SETUP_WINDOW
    if (!smokeDir && (launcherOverride == 1 || (launcherOverride < 0 && (!haveConfig || gSetup.showLauncher))))
    {
        startwin_set_content_override(assetsOverride);
        if (!startwin_run())
            return 0;
    }
#endif

    auto const *assets = assetsOverride ? assetsOverride : gSetup.content;
    if (ld_platform_init(assets, userdir, 0))
    {
        LOG_F(ERROR, "Could not initialize the content and profile paths.");
        return 1;
    }
    if (!haveConfig && initialAssets != assets)
    {
        int32_t const effects = gSetup.effects, music = gSetup.music;
        CONFIG_ImportLegacy(assets);
        gSetup.effects = effects;
        gSetup.music = music;
    }

    auto const log = std::string(userdir) + "/lameduke32.log";
    OSD_SetLogFile(log.c_str());
    if (enginePreInit())
        return 1;

    timerInit(120);
    if (CONTROL_Startup(controltype_keyboardandmouse, nullptr, 120))
    {
        engineUnInit();
        return 1;
    }
    CONFIG_ApplyControls();
    CONFIG_RegisterCvars();
    OSD_RegisterCommands();
    FX_InitCvars();
    auto const cvars = std::string(userdir) + "/lameduke32_cvars.cfg";
    if (auto *file = fopen(cvars.c_str(), "rb"))
    {
        fclose(file);
        executeConfig(cvars.c_str());
    }
    system_getcvars();

    int const width = gSetup.width, height = gSetup.height, depth = gSetup.depth, full = gSetup.fullscreen;
    bool const configuredMode = frontendSetVideoMode(width, height, depthOverride ? depthOverride : depth,
                                                     fullscreenOverride >= 0 ? fullscreenOverride : full);
    if (!configuredMode && (smokeDir || !frontendSetVideoMode(640, 480, 8, 0)))
    {
        LOG_F(ERROR, "Could not open a video mode.");
        CONTROL_Shutdown();
        engineUnInit();
        return 1;
    }

    S_Startup();
    CONFIG_ApplyGameSettings();
    int result = 1;
    if (addsearchpath(assets) == 0 && addsearchpath(userdir) == 0 && loadContent())
    {
        videoSetPalette(gSetup.brightness, 0, 0);
#ifdef USE_OPENGL
        if (videoGetRenderMode() == REND_POLYMOST)
        {
            // The window exists before content is loaded. Refresh the indexed
            // palette textures and shader shade-table dimensions now.
            polymost_glreset();
            polymost_glinit();
        }
#endif
        if (ld_game_init() == 0)
        {
            ready = true;
            if (smokeDir)
            {
                Bstrncpyz(screenshot_dir, smokeDir, sizeof(screenshot_dir));
                ld_enable_smoke_test();
            }
            if (startupScript && executeConfig(startupScript))
                LOG_F(ERROR, "Could not execute %s", startupScript);
            else
                result = quitevent ? 0 : lameduke_run_game();
            CONFIG_CaptureGameSettings();
            ready = false;
        }
        frontendSyncVideoMode();
        if (depthOverride && gSetup.depth == depthOverride)
            gSetup.depth = depth;
        if (fullscreenOverride >= 0 && gSetup.fullscreen == fullscreenOverride)
            gSetup.fullscreen = full;
        CONFIG_WriteSetup();
    }
    S_Shutdown();
    CONTROL_Shutdown();
    engineUnInit();
    return result;
}
} // namespace lameduke
