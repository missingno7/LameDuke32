#include "lameduke.h"

#include "config.h"
#include "common.h"
#include "content.h"
#include "grpscan.h"
#include "osdcmds.h"
#include "game_engine.h"
#include "osd.h"
#include "startwin.game.h"
#include "scriptfile.h"
#include "screenshot.h"
#include "timer.h"

#include <string>
#include <vector>

namespace lameduke
{
const char *userMapFile;

int32_t lavanumdrops, lavanumframes;
unsigned char lavabakpic[LD_LAVA_FIELD_BYTES];
int32_t lavadropx[16], lavadropy[16], lavadropsiz[16], lavadropsizlookup[16];
int32_t lavaradcnt[32], lavaradx[32][128], lavarady[32][128];
unsigned char lavainc[LD_LAVA_SIZE];

/* Ken Silverman's lava/water effect (Ken-Build GAME.C initlava/movelava; BUILD.TXT 9/29/94). LameDuke uses
   at most 16 drops and the palette base 64 where Ken's June-1995 GAME.C has 32 drops and 192. */
/* Ken's lava/slime effect: precompute drop rings and the per-row wave ramp (K95 GAME.C initlava). */
void initlava(void)
{
    int32_t x, y, z, r;

    for (x = -16; x <= 16; x++)
        for (y = -16; y <= 16; y++)
        {
            r = ksqrt(x * x + y * y);
            lavaradx[r][lavaradcnt[r]] = x;
            lavarady[r][lavaradcnt[r]] = y;
            lavaradcnt[r]++;
        }

    for (z = 0; z < 16; z++)
        lavadropsizlookup[z] = 8 / (ksqrt(z) + 1);

    for (z = 0; z < LD_LAVA_SIZE; z++)
        lavainc[z] = klabs((((z ^ 17) >> 4) & 7) - 4) + 12;

    lavanumdrops = 0;
    lavanumframes = 0;
}

/* Reset the parallaxing sky (pskyoff[0]=0, pskybits=3). */
void resetparallax(void)
{
    auto *sky = tileSetupSky(0);
    memset(sky->tileofs, 0, sizeof sky->tileofs);
    sky->lognumtiles = 3;
    sky->horizfrac = 65536;
}

namespace
{
std::vector<const char *> commandPaths;
std::vector<std::string> commandGroups;
int32_t artCacheSize = 32 << 20;
bool noAutoLoad;

const char *G_DefFile()
{
    return g_defNamePtr ? g_defNamePtr : gSetup.defFile[0] ? gSetup.defFile : G_DefaultDefFile();
}

void G_LoadGroupsInDir(const char *dirname)
{
    static const char *extensions[] = { "*.grp", "*.zip", "*.ssi", "*.pk3", "*.pk4" };
    char path[BMAX_PATH];
    fnlist_t fnlist = FNLIST_INITIALIZER;
    for (auto extension : extensions)
    {
        fnlist_getnames(&fnlist, dirname, extension, -1, 0);
        for (auto rec = fnlist.findfiles; rec; rec = rec->next)
        {
            Bsnprintf(path, sizeof(path), "%s/%s", dirname, rec->name);
            if (initgroupfile(path) != -1)
                LOG_F(INFO, "Using group file \"%s\".", path);
        }
    }
    fnlist_clearnames(&fnlist);
}

void G_LoadGroup(const char *filename, bool autoload)
{
    auto const previous = pathsearchmode;
    pathsearchmode = 1;
    int const result = initgroupfile(filename);
    pathsearchmode = 0;
    if (result == -1)
        LOG_F(WARNING, "Could not find file \"%s\".", filename);
    else
    {
        LOG_F(INFO, "Using file \"%s\" as game data.", filename);
        if (autoload)
        {
            std::string const path = filename;
            G_LoadGroupsInDir(("autoload/" + path.substr(path.find_last_of("/\\") + 1)).c_str());
        }
    }
    pathsearchmode = previous;
}

// PCExhumed's first DEF pass mounts groups and sets the ART cache size.
// The shared parser handles the replacement definitions after ART and palettes.
void loaddefinitions_game(const char *filename, bool autoload, int depth = 0)
{
    enum { T_INCLUDE, T_INCLUDEDEFAULT, T_LOADGRP, T_CACHESIZE };
    static const tokenlist tokens[] =
    {
        { "include",         T_INCLUDE },
        { "#include",        T_INCLUDE },
        { "includedefault",  T_INCLUDEDEFAULT },
        { "#includedefault", T_INCLUDEDEFAULT },
        { "loadgrp",         T_LOADGRP },
        { "cachesize",       T_CACHESIZE },
    };

    auto *script = scriptfile_fromfile(filename);
    if (!script)
        return;

    while (!scriptfile_eof(script))
    {
        char *name;
        int32_t size;
        switch (getatoken(script, tokens, ARRAY_SIZE(tokens)))
        {
        case T_INCLUDE:
            if (!scriptfile_getstring(script, &name) && depth < 32)
                loaddefinitions_game(name, autoload, depth + 1);
            break;
        case T_INCLUDEDEFAULT:
            if (depth < 32)
                loaddefinitions_game(G_DefaultDefFile(), autoload, depth + 1);
            break;
        case T_LOADGRP:
            if (!scriptfile_getstring(script, &name))
                G_LoadGroup(name, autoload);
            break;
        case T_CACHESIZE:
            if (!scriptfile_getnumber(script, &size) && size > 0 && size <= (INT32_MAX >> 10))
                artCacheSize = size << 10;
            break;
        default:
            if (*script->ltextptr == '{')
            {
                script->textptr = script->ltextptr;
                char *end = script->eof - 1;
                if (!scriptfile_getbraces(script, &end))
                    script->textptr = end + 1;
            }
            break;
        }
    }
    scriptfile_close(script);
}

void G_LoadGroups(bool autoload)
{
    for (auto path : commandPaths)
        if (addsearchpath(path) != 0)
            LOG_F(WARNING, "Could not add search path \"%s\".", path);

    if (autoload)
    {
        G_LoadGroupsInDir("autoload");
        G_LoadGroupsInDir("autoload/lameduke");
    }

    auto const previous = pathsearchmode;
    pathsearchmode = 1;
    loaddefinitions_game(G_DefFile(), autoload);
    for (auto module : g_defModules)
        loaddefinitions_game(module, autoload);
    pathsearchmode = previous;

    for (auto const &group : commandGroups)
        G_LoadGroup(group.c_str(), autoload);
}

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
    return artLoadFiles(kArtPattern, artCacheSize) == 0;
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
    if (!loadArt() || engineInit() != 0)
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

    auto const previous = pathsearchmode;
    pathsearchmode = 1;
    if (loaddefinitionsfile(G_DefFile()) && (g_defNamePtr || gSetup.defFile[0]))
        LOG_F(WARNING, "Could not find definitions file \"%s\".", G_DefFile());
    pathsearchmode = previous;

    if (enginePostInit() != 0)
    {
        LOG_F(ERROR, "Could not initialize Build content: %s", engineerrstr);
        return false;
    }

    resetparallax();
    parallaxtype = 0;
    return true;
}

} // namespace

int parseContentOption(int argc, const char *const *argv, int &i)
{
    auto const *arg = argv[i];
    if (!Bstrcasecmp(arg, "-noautoload"))
    {
        noAutoLoad = true;
        return 1;
    }

    bool const def = !Bstrcasecmp(arg, "-def") || !Bstrcasecmp(arg, "-h");
    bool const module = !Bstrcasecmp(arg, "-mh");
    bool const group = !Bstrcasecmp(arg, "-g");
    bool const path = !Bstrcasecmp(arg, "-j");
    if (!def && !module && !group && !path)
        return 0;
    if (++i == argc)
    {
        LOG_F(ERROR, "Missing value for %s", arg);
        return -1;
    }

    auto const *value = argv[i];
    if (def)
        G_AddDef(value);
    else if (module)
        G_AddDefModule(value);
    else if (group)
    {
        std::string name = value;
        if (name.find('.', name.find_last_of("/\\") + 1) == std::string::npos)
            name += ".grp";
        commandGroups.push_back(std::move(name));
    }
    else
        commandPaths.push_back(value);
    return 1;
}

bool initializeContent(const char *assets, const char *userdir)
{
    if (addsearchpath(assets) != 0 || (userdir && addsearchpath(userdir) != 0) || enginePreInit())
        return false;
    G_LoadGroups(false);
    if (loadContent())
        return true;
    engineUnInit();
    uninitgroupfile();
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
        gSetup.xdim = xres;
        gSetup.ydim = yres;
        gSetup.bpp = bpp;
        gSetup.fullscreen = fullscreen;
    }
}

int runFrontend(int argc, const char *const *argv)
{
    const char *assetsOverride = nullptr, *userdirOverride = nullptr, *startupScript = nullptr;
    const char *smokeDir = nullptr;
    int depthOverride = 0, fullscreenOverride = -1;
#ifdef STARTUP_SETUP_WINDOW
    int launcherOverride = -1;
#endif
    bool debugOverride = false;
    for (int i = 1; i < argc; ++i)
    {
        auto const *arg = argv[i];
        if (!strcmp(arg, "--help"))
        {
            LOG_F(INFO, "%s [--data DIR] [--userdir DIR] [--setup|--no-setup] "
                   "[--classic|--polymost] [--original-water] [--fullscreen|--windowed] [--exec FILE] [-map FILE] [--debug]",
                   AppTechnicalName);
            LOG_F(INFO, "  --demo FILE --screenshot-at CURSOR FILE.ppm [--resolution WxH]");
            LOG_F(INFO, "  [-def FILE | -h FILE] [-mh FILE] [-g ARCHIVE] [-j DIR] [-noautoload]");
            return 0;
        }
        if (!strcmp(arg, "--smoke"))
        {
            if (++i == argc)
                return 2;
            smokeDir = argv[i];
            continue;
        }
        if (!strcmp(arg, "--data") || !strcmp(arg, "--assets") || !strcmp(arg, "--userdir") ||
            !strcmp(arg, "--exec") || !strcmp(arg, "-map"))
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
            else if (!strcmp(arg, "-map"))
                userMapFile = argv[i];
            else
                assetsOverride = argv[i];
        }
        else if (!strcmp(arg, "--classic") || !strcmp(arg, "--polymost"))
            depthOverride = !strcmp(arg, "--classic") ? 8 : 32;
        else if (!strcmp(arg, "--original-water"))
            waterreflectionoriginal_19941230 = true;
        else if (!strcmp(arg, "--fullscreen") || !strcmp(arg, "--windowed"))
            fullscreenOverride = !strcmp(arg, "--fullscreen");
        else if (!strcmp(arg, "--debug"))
            debugOverride = true; // the original /d switch
        else if (!strcmp(arg, "-noinstancechecking"))
            continue; // Passed by Mapster32's playtest launcher.
        else if (!strcmp(arg, "--setup") || !strcmp(arg, "--no-setup"))
#ifdef STARTUP_SETUP_WINDOW
            launcherOverride = !strcmp(arg, "--setup");
#else
            continue;
#endif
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
    bool const haveConfig = CONFIG_ReadSetup() == 0;
    ScanGroups(assetsOverride, gSetup.content);
    wm_setapptitle(AppProperName);

    // SDL and the OpenGL driver must be ready for startwin's video mode list.
    if (enginePreInit())
    {
        FreeGroups();
        return 1;
    }

    int const initialMouse = gSetup.usemouse, initialJoystick = gSetup.usejoystick;
#ifdef STARTUP_SETUP_WINDOW
    if (!smokeDir && (!assetsOverride || g_selectedGrp) &&
        (launcherOverride == 1 || (launcherOverride < 0 && (!g_selectedGrp || !haveConfig || gSetup.forcesetup))))
    {
        startwin_set_content_override(assetsOverride != nullptr);
        int const start = startwin_run();
        if (start <= 0)
        {
            FreeGroups();
            startwin_close();
            engineUnInit();
            return start < 0;
        }
    }
#endif

    std::string const assets = g_selectedGrp ? g_selectedGrp->filename : "";
    FreeGroups();
    if (assets.empty())
    {
        LOG_F(ERROR, "Game data not found in %s. Use --data DIR"
#ifdef STARTUP_SETUP_WINDOW
                     " or --setup"
#endif
                     ".", assetsOverride ? assetsOverride : gSetup.content);
        engineUnInit();
        return 1;
    }
    if (!assetsOverride)
        Bstrncpyz(gSetup.content, assets.c_str(), sizeof(gSetup.content));

    if (ld_platform_init(assets.c_str(), userdir, 0) ||
        addsearchpath(assets.c_str()) != 0 || addsearchpath(userdir) != 0)
    {
        LOG_F(ERROR, "Could not initialize the content and profile paths.");
        engineUnInit();
        return 1;
    }
    if (!haveConfig)
    {
        int const mouse = gSetup.usemouse;
        CONFIG_ImportLegacy(assets.c_str());
        if (mouse != initialMouse || gSetup.usejoystick != initialJoystick)
            gSetup.usemouse = mouse;
    }

    auto const log = std::string(userdir) + "/lameduke32.log";
    OSD_SetLogFile(log.c_str());
    G_LoadGroups(!noAutoLoad && !gSetup.noautoload);

    timerInit(120);
    if (!SetupInput())
    {
        engineUnInit();
        uninitgroupfile();
        return 1;
    }
    registerosdcommands();
    OSD_SetFunctions(NULL, NULL, NULL, NULL, NULL, GAME_clearbackground, BGetTime, NULL);
    auto const cvars = std::string(userdir) + "/" kSettingsFilename;
    if (auto *file = fopen(cvars.c_str(), "rb"))
    {
        fclose(file);
        executeConfig(cvars.c_str());
    }
    system_getcvars();
    CONFIG_ApplyGameSettings();
    if (debugOverride)
        OSD_Dispatch("ld_debug 1", true);

#ifdef USE_OPENGL
    glrendmode = REND_POLYMOST;
#endif

    // The first Polymost mode builds voxel meshes registered during DEF loading.
    if (!loadContent())
    {
        CONTROL_Shutdown();
        engineUnInit();
        uninitgroupfile();
        return 1;
    }

    int const width = gSetup.xdim, height = gSetup.ydim, depth = gSetup.bpp, full = gSetup.fullscreen;
    bool const configuredMode = frontendSetVideoMode(width, height, depthOverride ? depthOverride : depth,
                                                     fullscreenOverride >= 0 ? fullscreenOverride : full);
    if (!configuredMode && (smokeDir || !frontendSetVideoMode(640, 480, 8, 0)))
    {
        LOG_F(ERROR, "Could not open a video mode.");
        CONTROL_Shutdown();
        engineUnInit();
        uninitgroupfile();
        return 1;
    }

    S_Startup();
    videoSetPalette(gSetup.brightness, 0, 0);
    int result = 1;
    if (ld_game_init() == 0)
    {
        ready = true;
        if (smokeDir)
        {
            Bstrncpyz(screenshot_dir, smokeDir, sizeof(screenshot_dir));
            ld_enable_smoke_test();
        }
        if (userMapFile)
            ld_game_start(0, 0, 1);
        if (startupScript && executeConfig(startupScript))
            LOG_F(ERROR, "Could not execute %s", startupScript);
        else
            result = quitevent ? 0 : lameduke_run_game();
        CONFIG_CaptureGameSettings();
        ready = false;
    }
    frontendSyncVideoMode();
    if (depthOverride && gSetup.bpp == depthOverride)
        gSetup.bpp = depth;
    if (fullscreenOverride >= 0 && gSetup.fullscreen == fullscreenOverride)
        gSetup.fullscreen = full;
    CONFIG_WriteSetup();
    S_Shutdown();
    CONTROL_Shutdown();
    engineUnInit();
    uninitgroupfile();
    return result;
}
} // namespace lameduke
