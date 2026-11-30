#include "lameduke.h"

#include "build.h"
#include "control.h"
#include "keyboard.h"
#include "osd.h"
#include "renderlayer.h"
#include "screenshot.h"
#include "timer.h"
#include "vfs.h"

#include "game_engine.h"
#include "input.h"
#include "view.h"

#if __has_include("config.h")
#include "config.h"
#endif

#include <string>
#include <vector>

namespace lameduke
{
#include "ld_game.h"
int runInteractive(int argc, const char *const *argv);
int lameduke_run_game();
void ld_enable_smoke_test();
void ld_toggle_fullscreen();
}

namespace
{
constexpr char kConfig[] = "lameduke32.cfg";
constexpr int kTimerRate = 120;

struct VideoMode
{
    int width = 1280;
    int height = 720;
    int depth = 8;
    int full = 0;
};

struct Camera
{
    vec3_t position = {};
    int16_t angle = 0;
    int16_t sector = -1;
    int16_t horizon = 100;
};

VideoMode preferredMode;
bool captureRequested;
bool playingGame;

VideoMode currentMode()
{
    if (!in3dmode())
        return preferredMode;
    return { xres, yres, bpp, fullscreen };
}

bool setMode(const VideoMode &mode)
{
    if (!in3dmode())
    {
        preferredMode = mode;
        return true;
    }
    auto const previous = currentMode();
    if (videoSetGameMode(mode.full, mode.width, mode.height, mode.depth, 1) == 0 &&
        bpp == mode.depth)
        return true;

    LOG_F(ERROR, "Unable to set %dx%dx%d (%s).", mode.width, mode.height,
          mode.depth, mode.full ? "fullscreen" : "windowed");
    // The SDL layer can tear down the old drawing surface during a failed mode change.
    videoResetMode();
    if (videoSetGameMode(previous.full, previous.width, previous.height, previous.depth, 1) != 0)
    {
        LOG_F(ERROR, "Unable to restore the previous video mode.");
        quitevent = 1;
    }
    else if (g_mouseLockedToWindow && !(osd->flags & OSD_CAPTURE))
        mouseGrabInput(true);
    return false;
}

int consoleVideoMode(osdcmdptr_t command)
{
    auto mode = currentMode();
    switch (command->numparms)
    {
    case 1:
        mode.depth = atoi_safe(command->parms[0]);
        break;
    case 4:
        mode.full = atoi_safe(command->parms[3]);
        fallthrough__;
    case 3:
        mode.depth = atoi_safe(command->parms[2]);
        fallthrough__;
    case 2:
        mode.width = atoi_safe(command->parms[0]);
        mode.height = atoi_safe(command->parms[1]);
        break;
    default:
        return OSDCMD_SHOWHELP;
    }
    if (mode.width < 640 || mode.width > MAXXDIM || mode.height < 400 || mode.height > MAXYDIM ||
        (mode.depth != 8 && mode.depth != 32) || (unsigned)mode.full > 1)
        return OSDCMD_SHOWHELP;
    return setMode(mode) ? OSDCMD_OK : OSDCMD_SHOWHELP;
}

int consoleScreenshot(osdcmdptr_t)
{
    if (playingGame)
        lameduke::ld_view_request_screenshot();
    else
        captureRequested = true;
    return OSDCMD_OK;
}

int consoleQuit(osdcmdptr_t)
{
    quitevent = 1;
    return OSDCMD_OK;
}

int restartViewerVideo(osdcmdptr_t)
{
    if (in3dmode())
    {
        videoResetMode();
        setMode(currentMode());
    }
    return OSDCMD_OK;
}

void registerConsole()
{
    OSD_SetVersion("LameDuke", 0, 0);
    OSD_CaptureKey(sc_Tilde);
    OSD_RegisterFunction("vidmode", "vidmode <width> <height> [8|32] [fullscreen 0|1]", consoleVideoMode);
    OSD_RegisterFunction("restartvid", "restartvid: reapply the current video mode", restartViewerVideo);
    OSD_RegisterFunction("screenshot", "screenshot: save a PNG after drawing the scene", consoleScreenshot);
    OSD_RegisterFunction("quit", "quit: close LameDuke", consoleQuit);
    baselayer_osdcmd_vidmode_func = consoleVideoMode;
}

void saveConfig(const char *path = kConfig)
{
    auto file = buildvfs_fopen_write(path);
    if (!file)
    {
        LOG_F(WARNING, "Could not write %s", path);
        return;
    }
    auto const mode = currentMode();
    char line[80];
    Bsnprintf(line, sizeof(line), "vidmode %d %d %d %d\n", mode.width, mode.height, mode.depth, mode.full);
    OSD_WriteAliases(file);
    OSD_WriteCvars(file);
    buildvfs_fputs(line, file);
    buildvfs_fclose(file);
}

bool loadMap(const char *name, Camera &camera)
{
    int const removed = engineLoadBoardV5V6(name, 0, &camera.position, &camera.angle, &camera.sector);
    if (removed < 0 || (unsigned)camera.sector >= (unsigned)numsectors)
    {
        LOG_F(ERROR, "Could not load a valid start from %s (loader result %d)", name, removed);
        return false;
    }
    LOG_F(INFO, "%s: v%d, %d sectors, %d walls, %d sprites (%d removed), start %d %d %d %d %d",
          name, g_loadedMapVersion, numsectors, numwalls, Numsprites, removed,
          camera.position.x, camera.position.y, camera.position.z, camera.angle, camera.sector);
    return true;
}

void drawView(const Camera &camera)
{
    videoClearScreen(0);
    drawrooms(camera.position.x, camera.position.y, camera.position.z,
              camera.angle, camera.horizon, camera.sector);
    renderDrawMasks();
}

bool pressed(int key)
{
    if (!keyGetState(key))
        return false;
    keySetState(key, 0);
    return true;
}

void moveCamera(Camera &camera, const ControlInfo &input, unsigned elapsed)
{
    if (g_mouseGrabbed)
    {
        camera.angle = (camera.angle + input.mousex / 2) & 2047;
        camera.horizon = clamp(camera.horizon - input.mousey / 4, -100, 300);
    }
    int const turn = keyGetState(sc_RightArrow) - keyGetState(sc_LeftArrow);
    int const pitch = keyGetState(sc_UpArrow) - keyGetState(sc_DownArrow);
    camera.angle = (camera.angle + turn * (int)elapsed) & 2047;
    camera.horizon = clamp(camera.horizon + pitch * (int)elapsed / 4, -100, 300);
    int const forward = keyGetState(sc_W) - keyGetState(sc_S);
    int const strafe = keyGetState(sc_D) - keyGetState(sc_A);
    int const rise = keyGetState(sc_E) - keyGetState(sc_Q);
    auto next = camera.position;
    int const distance = 4 * (int)elapsed;
    auto const &sine = engineGetSineTable();
    auto const dx = sine[(camera.angle + 512) & 2047];
    auto const dy = sine[camera.angle];
    next.x += mulscale14(distance, forward * dx - strafe * dy);
    next.y += mulscale14(distance, forward * dy + strafe * dx);
    next.z -= rise * distance * 16;
    auto sector = camera.sector;
    updatesector(next.x, next.y, &sector);
    if (sector >= 0)
    {
        camera.position = next;
        camera.sector = sector;
    }
}

void viewMap(const Camera &start)
{
    Camera camera = start;
    mouseLockToWindow(1);
    OSD_Printf("WASD move, Q/E descend/ascend, mouse or arrows look, R resets the view.\n"
               "Tab toggles mouse capture, Alt+Enter toggles fullscreen, F12 saves a PNG.\n"
               "Backtick opens the console, Esc quits.\n");
    auto previous = timerGetTicks();
    while (!quitevent)
    {
        handleevents();
        OSD_DispatchQueued();
        if (quitevent)
            break;

        ControlInfo input;
        CONTROL_GetInput(&input);
        auto const now = timerGetTicks();
        auto const elapsed = min(now - previous, 32u);
        previous = now;
        if (appactive && !(osd->flags & OSD_CAPTURE))
        {
            if (pressed(sc_Escape))
                break;
            if ((keyGetState(sc_LeftAlt) || keyGetState(sc_RightAlt)) && pressed(sc_Enter))
            {
                auto mode = currentMode();
                mode.full ^= 1;
                setMode(mode);
            }
            if (pressed(sc_Tab))
                mouseLockToWindow(!g_mouseLockedToWindow);
            if (pressed(sc_R))
                camera = start;
            captureRequested |= pressed(sc_F12);
            moveCamera(camera, input, elapsed);
        }
        if (quitevent)
            break;

        drawView(camera);
        if (captureRequested)
        {
            videoCaptureScreen("lameduke0000.png", 0);
            captureRequested = false;
        }
        videoNextPage();
        idle_waitevent_timeout(8);
    }
}

bool captureMap(const char *name, const Camera &camera)
{
    std::string stem = name;
    auto const separator = stem.find_last_of("/\\");
    if (separator != std::string::npos)
        stem.erase(0, separator + 1);
    auto const dot = stem.find_last_of('.');
    if (dot != std::string::npos)
        stem.resize(dot);
    stem += videoGetRenderMode() == REND_CLASSIC ? "-classic0000.png" : "-polymost0000.png";
    handleevents();
    // Compare the same ART animation phase across renderers and batch orders.
    totalclock = 0;
    drawView(camera);
    bool const saved = videoCaptureScreen(stem.c_str(), 0) == 0;
    videoNextPage();
    return saved;
}
}  // namespace

#if !__has_include("osdcmds.h")
int osdcmd_restartvid(osdcmdptr_t command)
{
    return restartViewerVideo(command);
}
#endif

void lameduke::ld_toggle_fullscreen()
{
#if __has_include("config.h")
    if (frontendReady())
    {
        frontendSetVideoMode(xres, yres, bpp, fullscreen ^ 1);
        return;
    }
#endif
    // TODO(cp2-merge): this fallback is for the standalone smoke harness.
    auto mode = currentMode();
    mode.full ^= 1;
    setMode(mode);
}

int lameduke::runMapViewer(int argc, char const *const *argv)
{
    const char *assets = ".";

    const char *captureDir = nullptr;
    int depth = 0;
    bool startFullscreen = false;
    std::vector<const char *> maps;
    for (int i = 1; i < argc; ++i)
    {
        std::string const arg = argv[i];
        if (arg == "--map-view")
            continue;
        if ((arg == "--assets" || arg == "--data") && i + 1 < argc)
            assets = argv[++i];
        else if (arg == "--capture" && i + 1 < argc)
            captureDir = argv[++i];
        else if (arg == "--classic")
            depth = 8;
        else if (arg == "--polymost")
            depth = 32;
        else if (arg == "--fullscreen")
            startFullscreen = true;
        else if (!arg.empty() && arg[0] != '-')
            maps.push_back(argv[i]);
        else
        {
            LOG_F(INFO, "%s [--assets directory] [--classic|--polymost] [--fullscreen] "
                        "[--capture directory] MAP [MAP ...]", AppTechnicalName);
            LOG_F(INFO, "%s --headless --demo FILE [--data directory] "
                        "[--canonical-out FILE] [--schedule-out FILE]", AppTechnicalName);
            return arg == "--help" ? 0 : 1;
        }
    }
    if (maps.empty())
        maps.push_back("L1.MAP");
    if (!captureDir && maps.size() != 1)
    {
        LOG_F(ERROR, "Pass --capture to render multiple maps.");
        return 1;
    }

    OSD_SetLogFile("lameduke32.log");
    wm_setapptitle(AppProperName);
    if (!initializeContent(assets))
        return 1;

    registerConsole();
    timerInit(kTimerRate);
    if (CONTROL_Startup(controltype_keyboardandmouse, nullptr, kTimerRate))
    {
        engineUnInit();
        return 1;
    }

    if (!captureDir)
        OSD_Exec(kConfig);
    auto mode = preferredMode;
    if (depth)
        mode.depth = depth;
    if (startFullscreen)
        mode.full = 1;
    if (captureDir)
        Bstrncpyz(screenshot_dir, captureDir, sizeof(screenshot_dir));

    bool success = videoSetGameMode(mode.full, mode.width, mode.height, mode.depth, 1) == 0 &&
                   bpp == mode.depth && videoGetRenderMode() == (mode.depth == 8 ? REND_CLASSIC : REND_POLYMOST) &&
                   (!captureDir || (xdim == mode.width && ydim == mode.height));
    if (!success)
        LOG_F(ERROR, "Requested %dx%dx%d mode unavailable.", mode.width, mode.height, mode.depth);
    if (success)
    {
        for (auto name : maps)
        {
            Camera camera;
            if (!loadMap(name, camera) || (captureDir && !captureMap(name, camera)))
                success = false;
            else if (!captureDir)
                viewMap(camera);
        }
    }

    if (success && !captureDir)
        saveConfig();
    CONTROL_Shutdown();
    engineUnInit();
    return success ? 0 : 1;
}

// TODO(cp2-merge): replace this bootstrap with the frontend's init.cpp.
int lameduke::runInteractive(int argc, char const *const *argv)
{
    const char *assets = ".", *userdir = nullptr;
    const char *smokeDir = nullptr;
    int depth = 0;
    bool startFullscreen = false;
    for (int i = 1; i < argc; ++i)
    {
        std::string const arg = argv[i];
        if ((arg == "--assets" || arg == "--data") && i + 1 < argc)
            assets = argv[++i];
        else if (arg == "--userdir" && i + 1 < argc)
            userdir = argv[++i];
        else if (arg == "--smoke" && i + 1 < argc)
            smokeDir = argv[++i];
        else if (arg == "--classic")
            depth = 8;
        else if (arg == "--polymost")
            depth = 32;
        else if (arg == "--fullscreen")
            startFullscreen = true;
        else
        {
            LOG_F(INFO, "%s [--assets directory] [--userdir directory] [--classic|--polymost] "
                        "[--fullscreen] [--smoke screenshot-directory]", AppTechnicalName);
            LOG_F(INFO, "%s --map-view [--assets directory] [MAP]", AppTechnicalName);
            return arg == "--help" ? 0 : 1;
        }
    }

    std::string defaultUserdir;
    if (!userdir)
    {
        char *path = SDL_GetPrefPath("NBlood", "LameDuke");
        if (!path)
        {
            LOG_F(ERROR, "Could not locate the LameDuke profile: %s", SDL_GetError());
            return 1;
        }
        defaultUserdir = path;
        SDL_free(path);
        userdir = defaultUserdir.c_str();
    }

    wm_setapptitle(AppProperName);
    if (ld_platform_init(assets, userdir, 0))
    {
        LOG_F(ERROR, "Could not initialize the LameDuke profile.");
        return 1;
    }
    std::string const filePrefix = std::string(userdir) + "/";
    static std::string logPath;
    logPath = filePrefix + "lameduke32.log";
    OSD_SetLogFile(logPath.c_str());
    if (!readReplaySetup() || !initializeContent(assets, userdir))
    {
        LOG_F(ERROR, "Could not initialize LameDuke assets or user directory.");
        return 1;
    }

    playingGame = true;
    registerConsole();
    timerInit(kTimerRate);
    if (CONTROL_Startup(controltype_keyboardandmouse, nullptr, kTimerRate))
    {
        engineUnInit();
        return 1;
    }
    ld_input_defaults();

    std::string const configPath = filePrefix + kConfig;
    if (smokeDir)
    {
        Bstrncpyz(screenshot_dir, smokeDir, sizeof(screenshot_dir));
        ld_enable_smoke_test();
    }
    else
        OSD_Exec(configPath.c_str());
    auto mode = preferredMode;
    if (depth)
        mode.depth = depth;
    if (startFullscreen)
        mode.full = 1;

    int result = 1;
    if (videoSetGameMode(mode.full, mode.width, mode.height, mode.depth, 1) == 0 &&
        bpp == mode.depth && videoGetRenderMode() == (mode.depth == 8 ? REND_CLASSIC : REND_POLYMOST))
    {
        if (ld_game_init() == 0)
            result = lameduke_run_game();
        if (!smokeDir)
            saveConfig(configPath.c_str());
    }
    else
        LOG_F(ERROR, "Requested %dx%dx%d mode unavailable.", mode.width, mode.height, mode.depth);

    CONTROL_Shutdown();
    engineUnInit();
    return result;
}
