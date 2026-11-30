#include "game_engine.h"

#include "config.h"
#include "osdcmds.h"
#include "osd.h"
#include "screenshot.h"

namespace lameduke
{
#include "ld_savegame.h"
extern user_defs ud;
extern player_struct ps[];

namespace
{
bool parseNumber(const char *text, int minimum, int maximum, int &value)
{
    char *end;
    errno = 0;
    auto const number = strtol(text, &end, 10);
    if (end == text || *end || errno == ERANGE || number < minimum || number > maximum)
        return false;
    value = int(number);
    return true;
}

int consoleVideoMode(osdcmdptr_t command)
{
    int width = gSetup.width, height = gSetup.height, depth = gSetup.depth, full = gSetup.fullscreen;
    int const count = command->numparms;
    if (count < 1 || count > 4)
        return OSDCMD_SHOWHELP;
    auto const args = command->parms;
    if (count == 1)
    {
        if (!parseNumber(args[0], 8, 32, depth))
            return OSDCMD_SHOWHELP;
    }
    else if (!parseNumber(args[0], 640, MAXXDIM, width) || !parseNumber(args[1], 400, MAXYDIM, height) ||
             (count >= 3 && !parseNumber(args[2], 8, 32, depth)) || (count == 4 && !parseNumber(args[3], 0, 1, full)))
        return OSDCMD_SHOWHELP;
    if (depth != 8 && depth != 32)
        return OSDCMD_SHOWHELP;
    if (!frontendSetVideoMode(width, height, depth, full))
        OSD_Printf("^10Unable to set the requested video mode.\n");
    return OSDCMD_OK;
}

int consoleScreenshot(osdcmdptr_t command)
{
    if (command->numparms)
        return OSDCMD_SHOWHELP;
    if (in3dmode())
        videoCaptureScreen("lameduke0000.png", 0);
    return OSDCMD_OK;
}

int consoleRestartSound(osdcmdptr_t command)
{
    if (command->numparms)
        return OSDCMD_SHOWHELP;
    S_Restart();
    return OSDCMD_OK;
}

int consoleQuit(osdcmdptr_t command)
{
    if (command->numparms)
        return OSDCMD_SHOWHELP;
    quitevent = 1;
    return OSDCMD_OK;
}

int consoleWarp(osdcmdptr_t command)
{
    if (!frontendReady())
        return OSDCMD_OK;

    int episode, level, skill = ps[0].skill <= 3 ? ps[0].skill : 1;
    if (command->numparms < 2 || command->numparms > 3 ||
        !parseNumber(command->parms[0], 1, LD_MUSIC_EPISODES, episode) ||
        !parseNumber(command->parms[1], 1, LD_MUSIC_LEVELS, level) ||
        (command->numparms == 3 && !parseNumber(command->parms[2], 1, 4, skill)))
        return OSDCMD_SHOWHELP;
    if (command->numparms == 3)
        --skill;

    char board[] = {char('L' + episode - 1), char('1' + level - 1), '.', 'M', 'A', 'P', 0};
    auto const file = kopen4load(board, 0);
    uint8_t version[4];
    if (file == buildvfs_kfd_invalid)
    {
        OSD_Printf("^10Map %s is missing.\n", board);
        return OSDCMD_OK;
    }
    bool const valid = !kread_and_test(file, version, sizeof(version)) && ld_v5_read_i32(version) == 5;
    kclose(file);
    if (!valid)
    {
        OSD_Printf("^10Map %s has an invalid version.\n", board);
        return OSDCMD_OK;
    }
#if __has_include("gamefunc.h")
    ld_game_start(episode - 1, level - 1, skill);
#else
    // TODO(cp2-merge): the live loop queues the warp and handles level entry.
    auto const debug = ud.debug;
    ud.debug = 1;
    ld_game_start(episode - 1, level - 1, skill);
    ud.debug = debug;
#endif
    OSD_Printf("Warp to %s requested.\n", board);
    return OSDCMD_OK;
}

int consoleSaveLoad(osdcmdptr_t command)
{
    int slot;
    if (command->numparms != 1 || !parseNumber(command->parms[0], 0, LD_SAVEGAME_SLOTS - 1, slot))
        return OSDCMD_SHOWHELP;
    if (!frontendReady())
        return OSDCMD_OK;

    bool const saving = !Bstrcasecmp(command->name, "save");
    if (saving ? ld_savegame_write(slot) : ld_savegame_read(slot))
        OSD_Printf("%s game slot %d.\n", saving ? "Saved" : "Loaded", slot);
    else
        OSD_Printf("^10%s\n", ld_savegame_error());
    return OSDCMD_OK;
}

int consoleBindKey(osdcmdptr_t command)
{
    if (command->numparms < 2 || command->numparms > 3)
        return OSDCMD_SHOWHELP;
    int const function = CONFIG_FunctionNameToNum(command->parms[0]);
    if (function < 0)
        return OSDCMD_SHOWHELP;
    kb_scancode keys[2]{};
    for (int i = 1; i < command->numparms; ++i)
    {
        if (!Bstrcasecmp(command->parms[i], "none"))
            continue;
        keys[i-1] = KB_StringToScanCode(command->parms[i]);
        if (!keys[i-1] || keys[i-1] == 0xff)
            return OSDCMD_SHOWHELP;
    }
    CONFIG_MapKey(function, keys[0], keys[1]);
    return OSDCMD_OK;
}

int consoleDebug(osdcmdptr_t command)
{
    if (command->numparms > 1)
        return OSDCMD_SHOWHELP;
    int value;
    if (command->numparms)
    {
        if (!parseNumber(command->parms[0], 0, 1, value))
            return OSDCMD_SHOWHELP;
        ud.debug = value;
    }
    OSD_Printf("ld_debug %d\n", !!ud.debug);
    return OSDCMD_OK;
}
}

void OSD_RegisterCommands()
{
    OSD_SetVersion("LameDuke", 0, 0);
    OSD_SetParameters(0, 0, 0, 0, 0, 0, "^10", "^11", "^12", 0);
    OSD_RegisterFunction("vidmode", "vidmode <bpp> or <width> <height> [8|32] [fullscreen 0|1]", consoleVideoMode);
    OSD_RegisterFunction("restartvid", "restartvid: reinitialize video", osdcmd_restartvid);
    OSD_RegisterFunction("screenshot", "screenshot: capture the current screen", consoleScreenshot);
    OSD_RegisterFunction("restartsound", "restartsound: reinitialize the sound and music devices", consoleRestartSound);
    OSD_RegisterFunction("warp", "warp <episode> <level> [skill]: start a built-in level (1-based)", consoleWarp);
    OSD_RegisterFunction("save", "save <0-7>: save the current game", consoleSaveLoad);
    OSD_RegisterFunction("load", "load <0-7>: load a game", consoleSaveLoad);
    OSD_RegisterFunction("bindkey", "bindkey <gamefunc> <key|none> [secondary key]", consoleBindKey);
    OSD_RegisterFunction("ld_debug", "ld_debug [0|1]: original /d debug controls", consoleDebug);
    OSD_RegisterFunction("quit", "quit: exit LameDuke", consoleQuit);
    baselayer_osdcmd_vidmode_func = consoleVideoMode;
}
}

#if __has_include("gamefunc.h")
int osdcmd_restartvid(osdcmdptr_t)
{
    if (in3dmode())
    {
        videoResetMode();
        lameduke::frontendSetVideoMode(xres, yres, bpp, fullscreen);
    }
    return OSDCMD_OK;
}
#endif
