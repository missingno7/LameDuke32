//-------------------------------------------------------------------------
/*
Copyright (C) 2010 EDuke32 developers and contributors

This file is part of EDuke32.

EDuke32 is free software; you can redistribute it and/or
modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.

See the GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, write to the Free Software
Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.
*/
//-------------------------------------------------------------------------

#include "game_engine.h"
#include "common.h"
#include "config.h"
#include "demo.h"
#include "fx_man.h"
#include "input.h"
#include "osdcmds.h"
#include "view.h"

#include <string>

namespace lameduke
{
#include "ld_savegame.h"
extern user_defs ud;
extern player_struct ps[];
extern const char *userMapFile;

namespace
{
bool godMode, noClipping;

short fullHealth()
{
    auto const *player = ld_con_actor_header(283); // APLAYER
    return player ? short(player[0]) : 100;
}

bool cheatAllowed()
{
    if (frontendReady() && ld_game_live_singleplayer() && ps[0].health > 0)
        return true;
    OSD_Printf("Cheats require a live single-player game.\n");
    return false;
}

int osdcmd_god(osdcmdptr_t command)
{
    if (command->numparms)
        return OSDCMD_SHOWHELP;
    if (cheatAllowed())
    {
        godMode = !godMode;
        auto const *text = godMode ? "God mode ON" : "God mode OFF";
        OSD_Printf("%s\n", text);
        ld_input_show_quote(text);
    }
    return OSDCMD_OK;
}

int osdcmd_noclip(osdcmdptr_t command)
{
    if (command->numparms)
        return OSDCMD_SHOWHELP;
    if (cheatAllowed())
    {
        noClipping = !noClipping;
        auto const *text = noClipping ? "Clipping OFF" : "Clipping ON";
        OSD_Printf("%s\n", text);
        ld_input_show_quote(text);
    }
    return OSDCMD_OK;
}

int osdcmd_give(osdcmdptr_t command)
{
    static const char *const names[] = {"all", "health", "weapons", "ammo", "armor", "keys", "inventory"};
    enum { All, Health, Weapons, Ammo, Armor, Keys, Inventory };
    if (command->numparms != 1)
        return OSDCMD_SHOWHELP;
    int item = 0;
    while (item < ARRAY_SSIZE(names) && Bstrcasecmp(command->parms[0], names[item]))
        ++item;
    if (item == ARRAY_SSIZE(names))
        return OSDCMD_SHOWHELP;
    if (!cheatAllowed())
        return OSDCMD_OK;

    auto &player = ps[0];
    if (item == All || item == Health)
        player.health = fullHealth();
    if (item == All || item == Weapons)
        memset(player.gotweapon, 1, sizeof(player.gotweapon));
    if (item == All || item == Ammo)
        player.ammo_amount = player.ammo_bat_amount = player.ammo_h_amount = player.ammo_r_amount = 99;
    if (item == All || item == Inventory)
        memset(player.inventory, 1, sizeof(player.inventory));
    if (item == All || item == Armor)
    {
        player.inventory[3] = 1;
        player.shield_amount = 32;
    }
    if (item == Keys)
        OSD_Printf("This prototype has no access-card inventory.\n");
    else
        OSD_Printf("Granted %s.\n", names[item]);
    return OSDCMD_OK;
}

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

int osdcmd_warp(osdcmdptr_t command)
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
    userMapFile = nullptr;
    ld_game_start(episode - 1, level - 1, skill);
    OSD_Printf("Warp to %s requested.\n", board);
    return OSDCMD_OK;
}

int osdcmd_saveload(osdcmdptr_t command)
{
    bool const saving = !Bstrcasecmp(command->name, "save");
    int slot;
    if (command->numparms != 1 ||
        !parseNumber(command->parms[0], 0, (saving ? LD_SAVEGAME_MANUAL_SLOTS : LD_SAVEGAME_SLOTS) - 1, slot))
        return OSDCMD_SHOWHELP;
    if (!frontendReady())
        return OSDCMD_OK;

    if (!saving)
        ld_demo_end_level();
    if (saving ? ld_savegame_write(slot) : ld_savegame_read(slot))
        OSD_Printf("%s game slot %d.\n", saving ? "Saved" : "Loaded", slot);
    else
        OSD_Printf("^10%s\n", ld_savegame_error());
    return OSDCMD_OK;
}

int osdcmd_bindkey(osdcmdptr_t command)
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

int osdcmd_debug(osdcmdptr_t command)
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

static int osdcmd_vidmode(osdcmdptr_t parm)
{
    int32_t newbpp = gSetup.bpp, newwidth = gSetup.xdim,
            newheight = gSetup.ydim, newfs = gSetup.fullscreen;

    if (parm->numparms < 1 || parm->numparms > 4) return OSDCMD_SHOWHELP;

    switch (parm->numparms)
    {
    case 1: // bpp switch
        if (!parseNumber(parm->parms[0], 8, 32, newbpp))
            return OSDCMD_SHOWHELP;
        break;
    case 2: // res switch
        if (!parseNumber(parm->parms[0], 640, MAXXDIM, newwidth) ||
            !parseNumber(parm->parms[1], 400, MAXYDIM, newheight))
            return OSDCMD_SHOWHELP;
        break;
    case 3: // res & bpp switch
    case 4:
        if (!parseNumber(parm->parms[0], 640, MAXXDIM, newwidth) ||
            !parseNumber(parm->parms[1], 400, MAXYDIM, newheight))
            return OSDCMD_SHOWHELP;
        if (!parseNumber(parm->parms[2], 8, 32, newbpp) ||
            (parm->numparms == 4 && !parseNumber(parm->parms[3], 0, 1, newfs)))
            return OSDCMD_SHOWHELP;
        break;
    }

    if (newbpp != 8 && newbpp != 32)
        return OSDCMD_SHOWHELP;
    if (!frontendSetVideoMode(newwidth, newheight, newbpp, newfs))
        OSD_Printf("^10Unable to set the requested video mode.\n");
    return OSDCMD_OK;
}

static int osdcmd_addpath(osdcmdptr_t parm)
{
    if (parm->numparms != 1)
        return OSDCMD_SHOWHELP;

    addsearchpath(parm->parms[0]);

    return OSDCMD_OK;
}

static int osdcmd_button(osdcmdptr_t parm)
{
    static char const s_gamefunc_[] = "gamefunc_";
    int constexpr strlen_gamefunc_  = ARRAY_SIZE(s_gamefunc_) - 1;

    char const *p = parm->name + strlen_gamefunc_;

    int const function = CONFIG_FunctionNameToNum(p);
    if (function >= 0)
        CONTROL_ButtonFlags[function] = 1;

    return OSDCMD_OK;
}

const char *const ConsoleButtons[] =
{
    "mouse1", "mouse2", "mouse3", "mouse4", "mwheelup",
    "mwheeldn", "mouse5", "mouse6", "mouse7", "mouse8"
};

static int osdcmd_bind(osdcmdptr_t parm)
{
    if (parm->numparms==1 && !Bstrcasecmp(parm->parms[0],"showkeys"))
    {
        for (auto & s : sctokeylut)
            OSD_Printf("%s\n", s.key);
        for (auto ConsoleButton : ConsoleButtons)
            OSD_Printf("%s\n",ConsoleButton);
        return OSDCMD_OK;
    }

    if (parm->numparms==0)
    {
        int j=0;

        OSD_Printf("Current key bindings:\n");

        for (int i=0; i<MAXBOUNDKEYS+MAXMOUSEBUTTONS; i++)
            if (CONTROL_KeyIsBound(i))
            {
                j++;
                OSD_Printf("%-9s %s\"%s\"\n", CONTROL_KeyBinds[i].key, CONTROL_KeyBinds[i].repeat?"":"norepeat ",
                           CONTROL_KeyBinds[i].cmdstr);
            }

        if (j == 0)
            OSD_Printf("No binds found.\n");

        return OSDCMD_OK;
    }

    int i;
    for (i=0; i < ARRAY_SSIZE(sctokeylut); i++)
    {
        if (!Bstrcasecmp(parm->parms[0], sctokeylut[i].key))
            break;
    }

    bool const mouse = i == ARRAY_SSIZE(sctokeylut);
    if (mouse)
    {
        for (i=0; i<MAXMOUSEBUTTONS; i++)
            if (!Bstrcasecmp(parm->parms[0], ConsoleButtons[i]))
                break;

        if (i >= MAXMOUSEBUTTONS)
            return OSDCMD_SHOWHELP;
    }

    int const key = mouse ? MAXBOUNDKEYS + i : sctokeylut[i].sc;
    char const *name = mouse ? ConsoleButtons[i] : sctokeylut[i].key;
    if (parm->numparms == 1)
    {
        if (CONTROL_KeyIsBound(key))
            OSD_Printf("%-9s %s\"%s\"\n", name, CONTROL_KeyBinds[key].repeat ? "" : "norepeat ",
                       CONTROL_KeyBinds[key].cmdstr);
        else
            OSD_Printf("%s is unbound\n", name);
        return OSDCMD_OK;
    }

    int arg = 1;
    bool const repeat = Bstrcasecmp(parm->parms[arg], "norepeat") != 0;
    if (!repeat && ++arg == parm->numparms)
        return OSDCMD_SHOWHELP;

    std::string command = parm->parms[arg++];
    for (; arg < parm->numparms; arg++)
    {
        command += ' ';
        command += parm->parms[arg];
    }

    if (mouse)
        CONTROL_BindMouse(i, command.c_str(), repeat, name);
    else
        CONTROL_BindKey(key, command.c_str(), repeat, name);

    if (!OSD_ParsingScript())
        OSD_Printf("%s\n", parm->raw);

    return OSDCMD_OK;
}

static int osdcmd_unbindall(osdcmdptr_t UNUSED(parm))
{
    UNREFERENCED_CONST_PARAMETER(parm);

    for (int i = 0; i < MAXBOUNDKEYS; ++i)
        CONTROL_FreeKeyBind(i);

    for (int i = 0; i < MAXMOUSEBUTTONS; ++i)
        CONTROL_FreeMouseBind(i);

    for (int i=0; i<NUMGAMEFUNCTIONS; i++)
        CONFIG_MapKey(i, 0, 0);

    if (!OSD_ParsingScript())
        OSD_Printf("unbound all controls\n");

    return OSDCMD_OK;
}

static int osdcmd_unbind(osdcmdptr_t parm)
{
    if (parm->numparms != 1)
        return OSDCMD_SHOWHELP;

    for (auto & ConsoleKey : sctokeylut)
    {
        if (ConsoleKey.key && !Bstrcasecmp(parm->parms[0], ConsoleKey.key))
        {
            CONTROL_FreeKeyBind(ConsoleKey.sc);
            for (int i=0; i<NUMGAMEFUNCTIONS; i++)
            {
                auto const &keys = KeyboardKeys[i];
                if (keys[0] == ConsoleKey.sc || keys[1] == ConsoleKey.sc)
                    CONFIG_MapKey(i, keys[0] == ConsoleKey.sc ? 0 : keys[0], keys[1] == ConsoleKey.sc ? 0 : keys[1]);
            }
            OSD_Printf("unbound key %s\n", ConsoleKey.key);
            return OSDCMD_OK;
        }
    }

    for (int i = 0; i < MAXMOUSEBUTTONS; i++)
    {
        if (!Bstrcasecmp(parm->parms[0], ConsoleButtons[i]))
        {
            CONTROL_FreeMouseBind(i);
            OSD_Printf("unbound %s\n", ConsoleButtons[i]);
            return OSDCMD_OK;
        }
    }

    return OSDCMD_SHOWHELP;
}

int osdcmd_screenshot(osdcmdptr_t command)
{
    if (command->numparms)
        return OSDCMD_SHOWHELP;
    if (in3dmode())
        ld_view_request_screenshot();
    return OSDCMD_OK;
}

int osdcmd_restartsound(osdcmdptr_t command)
{
    if (command->numparms)
        return OSDCMD_SHOWHELP;
    S_Restart();
    return OSDCMD_OK;
}

int osdcmd_quit(osdcmdptr_t command)
{
    if (command->numparms)
        return OSDCMD_SHOWHELP;
    quitevent = 1;
    return OSDCMD_OK;
}

static int osdcmd_cvar_set_game(osdcmdptr_t parm)
{
    int const r = osdcmd_cvar_set(parm);

    if (r != OSDCMD_OK || !parm->numparms) return r;

    if (!Bstrcasecmp(parm->name, "in_mouse"))
    {
        CONTROL_MouseEnabled = (gSetup.usemouse && CONTROL_MousePresent);
        option[3] = gSetup.usemouse;
    }
    else if (!Bstrcasecmp(parm->name, "in_joystick"))
    {
        CONTROL_JoystickEnabled = (gSetup.usejoystick && CONTROL_JoyPresent);
    }
    else if (!Bstrcasecmp(parm->name, "snd_fxvolume") || !Bstrcasecmp(parm->name, "mus_volume"))
    {
        ud.sound_volume = gSetup.effectsVolume;
        ud.music_volume = gSetup.musicVolume;
        S_ApplyVolume();
    }

    return r;
}

} // namespace

bool ld_cheat_noclip()
{
    return noClipping && ld_game_live_singleplayer();
}

void ld_cheat_refresh_god()
{
    if (godMode && ld_game_live_singleplayer())
        ps[0].health = max(ps[0].health, fullHealth());
}

void GAME_clearbackground(int numcols, int numrows)
{
    COMMON_clearbackground(numcols, numrows);
}

void registerosdcommands(void)
{
    ld_demo_register_commands();
    ld_view_register_cvars();
    FX_InitCvars();
    char tempbuf[256];
    OSD_SetVersion("LameDuke", 0, 0);
    OSD_SetParameters(0, 0, 0, 0, 0, 0, "^10", "^11", "^12", 0);
    static osdcvardata_t cvars_game[] =
    {
        { "cl_autorun", "enable/disable autorun", (void *)&ud.auto_run, CVAR_BOOL, 0, 1 },
        { "cl_autosave", "save at the beginning of each level", &cl_autosave, CVAR_BOOL, 0, 1 },
        { "r_interpolate", "interpolate the game view between simulation updates", (void *)&r_interpolate, CVAR_BOOL, 0, 1 },
        { "in_joystick","enables input from the joystick if it is present",(void *)&gSetup.usejoystick, CVAR_BOOL|CVAR_FUNCPTR|CVAR_NOSAVE, 0, 1 },
        { "in_mouse","enables input from the mouse if it is present",(void *)&gSetup.usemouse, CVAR_BOOL|CVAR_FUNCPTR|CVAR_NOSAVE, 0, 1 },
        { "in_aimmode", "0:toggle, 1:hold to aim", (void *)&ud.mouseaiming, CVAR_BOOL, 0, 1 },
        { "in_mousebias", "weight movement toward the dominant mouse axis", (void *)&MouseBias, CVAR_INT, 0, 32 },
        { "in_mouseflip", "invert vertical mouse movement", (void *)&ud.mouseflip, CVAR_BOOL, 0, 1 },
        { "in_mousemode", "toggles vertical mouse view", (void *)&aimmode, CVAR_BOOL, 0, 1 },
        { "mus_enabled", "enables/disables music", (void *)&gSetup.music, CVAR_BOOL|CVAR_NOSAVE, 0, 1 },
        { "mus_volume", "controls music volume", (void *)&gSetup.musicVolume, CVAR_INT|CVAR_FUNCPTR|CVAR_NOSAVE, 0, 255 },
        { "snd_enabled", "enables/disables sound effects", (void *)&gSetup.effects, CVAR_BOOL|CVAR_NOSAVE, 0, 1 },
        { "snd_fxvolume", "controls volume for sound effects", (void *)&gSetup.effectsVolume, CVAR_INT|CVAR_FUNCPTR|CVAR_NOSAVE, 0, 255 },
        { "snd_mixrate", "sound mixing rate", (void *)&gSetup.mixRate, CVAR_INT|CVAR_NOSAVE, 8000, 48000 },
        { "snd_numchannels", "the number of sound channels", (void *)&gSetup.channels, CVAR_INT|CVAR_NOSAVE, 1, 2 },
        { "snd_numvoices", "the number of concurrent sounds", (void *)&gSetup.voices, CVAR_INT|CVAR_NOSAVE, 1, 128 },
    };

    for (auto & cv : cvars_game)
    {
        switch (cv.flags & (CVAR_FUNCPTR|CVAR_MULTI))
        {
            case CVAR_FUNCPTR:
                OSD_RegisterCvar(&cv, osdcmd_cvar_set_game); break;
            default:
                OSD_RegisterCvar(&cv, osdcmd_cvar_set); break;
        }
    }

    OSD_RegisterFunction("warp", "warp <episode> <level> [skill]: start a built-in level (1-based)", osdcmd_warp);
    OSD_RegisterFunction("save", "save <0-7>: save the current game", osdcmd_saveload);
    OSD_RegisterFunction("load", "load <0-9>: load a game (8 quicksave, 9 autosave)", osdcmd_saveload);
    OSD_RegisterFunction("god", "god: toggle god mode", osdcmd_god);
    OSD_RegisterFunction("noclip", "noclip: toggle clipping", osdcmd_noclip);
    OSD_RegisterFunction("give", "give <all|health|weapons|ammo|armor|keys|inventory>", osdcmd_give);
    OSD_RegisterFunction("bindkey", "bindkey <gamefunc> <key|none> [secondary key]", osdcmd_bindkey);
    OSD_RegisterFunction("ld_debug", "ld_debug [0|1]: original /d debug controls", osdcmd_debug);
    OSD_RegisterFunction("restartsound", "restartsound: reinitialize the sound and music devices", osdcmd_restartsound);
    OSD_RegisterFunction("addpath","addpath <path>: adds path to game filesystem", osdcmd_addpath);
    OSD_RegisterFunction("bind",R"(bind <key> <string>: associates a keypress with a string of console input. Type "bind showkeys" for a list of keys and "listsymbols" for a list of valid console commands.)", osdcmd_bind);

    for (int i=0; i<NUMGAMEFUNCTIONS; i++)
    {
        if (i == gamefunc_Show_Console)
            continue;

        Bsprintf(tempbuf, "gamefunc_%s", gamefunctions[i]);

        char *const t = Bstrtolower(Xstrdup(tempbuf));

        Bstrcat(tempbuf, ": game button");

        OSD_RegisterFunction(t, Xstrdup(tempbuf), osdcmd_button);
    }

    OSD_RegisterFunction("quit","quit: exits the game", osdcmd_quit);
    OSD_RegisterFunction("exit","exit: exits the game", osdcmd_quit);

    OSD_RegisterFunction("restartvid","restartvid: reinitializes the video mode",osdcmd_restartvid);
    OSD_RegisterFunction("screenshot","screenshot: capture the current screen", osdcmd_screenshot);

    OSD_RegisterFunction("unbind","unbind <key>: unbinds a key", osdcmd_unbind);
    OSD_RegisterFunction("unbindall","unbindall: unbinds all keys", osdcmd_unbindall);

    OSD_RegisterFunction("vidmode","vidmode <bpp> or <width> <height> [8|32] [fullscreen 0|1]",osdcmd_vidmode);
#ifdef USE_OPENGL
    baselayer_osdcmd_vidmode_func = osdcmd_vidmode;
#endif
}

} // namespace lameduke

int osdcmd_restartvid(osdcmdptr_t)
{
    if (in3dmode())
    {
        videoResetMode();
        lameduke::frontendSetVideoMode(xres, yres, bpp, fullscreen);
    }
    return OSDCMD_OK;
}
