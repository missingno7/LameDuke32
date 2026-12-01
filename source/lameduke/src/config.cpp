//-------------------------------------------------------------------------
/*
Copyright (C) 2010-2019 EDuke32 developers and contributors
Copyright (C) 2019 sirlemonhead, Nuke.YKT

This file is part of PCExhumed.

PCExhumed is free software; you can redistribute it and/or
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

#include "compat.h"
#include "renderlayer.h"
#include "_control.h"
#include "input.h"
#include "osd.h"
#include "build.h"
#include "cache1d.h"
#include "keyboard.h"
#include "control.h"
#include "game_engine.h"
#include "hash.h"
#include "sndcards.h"

namespace lameduke
{
#include "ld_audio.h"
}
#include "scriplib.h"

#include "config.h"
#include "content.h"

#include <string>

namespace lameduke
{
extern user_defs ud;

static const char keydefaults[NUMGAMEFUNCTIONS * 2][kMaxGameFuncLen] =
{
    "W", "Kpad8", // Move_Forward
    "S", "Kpad2", // Move_Backward
    "Left", "Kpad4", // Turn_Left
    "Right", "Kpad6", // Turn_Right
    "LAlt", "RAlt", // Strafe
    "A", "", // Strafe_Left
    "D", "", // Strafe_Right
    "LShift", "RShift", // Run
    "Space", "", // Jump
    "LCtrl", "", // Crouch
    "RCtrl", "", // Fire
    "E", "", // Open
    "1", "", // Weapon_1
    "2", "", // Weapon_2
    "3", "", // Weapon_3
    "4", "", // Weapon_4
    "5", "", // Weapon_5
    "6", "", // Weapon_6
    "PgUp", "Kpad7", // Look_Up
    "PgDn", "Kpad1", // Look_Down
    "Kpad0", "Insert", // Look_Left
    "Kpad.", "Delete", // Look_Right
    "Kpad5", "Home", // Center_View
    "I", "", // Inventory
    "Tab", "", // Map
    "Kpad+", "=", // Enlarge_Screen
    "Kpad-", "-", // Shrink_Screen
    "P", "Pause", // Pause
    "Enter", "KpdEnt", // Holster_Weapon
    "C", "", // Knuckles
    "F1", "", // Steroids
    "F2", "", // Shield
    "F3", "", // Scuba
    "F4", "", // Holo_Duke
    "F5", "", // Jetpack
    "", "", // Debug_Doors
    "", "", // Debug_Toggle: off by default; use --debug or ld_debug
    "", "", // Debug_Warp
    "F6", "", // Quick_Save
    "F10", "", // Brightness
    "V", "", // Visibility
    "", "", // Toggle_Sound
    "M", "", // Toggle_Music
    "T", "", // Send_Message
    "K", "", // View_Player
    "F12", "", // Screenshot
    "Escape", "", // Menu
    "`", "", // Show_Console
    "F7", "", // Mouse_Aiming
    "CapLck", "", // AutoRun
    "'", "", // Next_Weapon
    ";", "", // Previous_Weapon
    "F9", "", // Quick_Load
};

static const char oldkeydefaults[NUMGAMEFUNCTIONS * 2][kMaxGameFuncLen] =
{
    "Up", "Kpad8", // Move_Forward
    "Down", "Kpad2", // Move_Backward
    "Left", "Kpad4", // Turn_Left
    "Right", "Kpad6", // Turn_Right
    "RCtrl", "", // Strafe
    "", "", // Strafe_Left
    "", "", // Strafe_Right
    "LShift", "RShift", // Run
    "A", "", // Jump
    "Z", "", // Crouch
    "LCtrl", "", // Fire
    "Space", "", // Open
    "1", "", // Weapon_1
    "2", "", // Weapon_2
    "3", "", // Weapon_3
    "4", "", // Weapon_4
    "5", "", // Weapon_5
    "6", "", // Weapon_6
    "PgUp", "Kpad7", // Look_Up
    "PgDn", "Kpad1", // Look_Down
    "Kpad0", "", // Look_Left
    "Kpad.", "", // Look_Right
    "Kpad5", "", // Center_View
    "I", "", // Inventory
    "Tab", "", // Map
    "Kpad+", "", // Enlarge_Screen
    "Kpad-", "-", // Shrink_Screen
    "P", "", // Pause
    "Enter", "KpdEnt", // Holster_Weapon
    "C", "", // Knuckles
    "F1", "", // Steroids
    "F2", "", // Shield
    "F3", "", // Scuba
    "F4", "", // Holo_Duke
    "F5", "", // Jetpack
    "U", "", // Debug_Doors
    "", "", // Debug_Toggle: off by default; use --debug or ld_debug
    "W", "", // Debug_Warp
    "F6", "", // Quick_Save
    "F10", "", // Brightness
    "V", "", // Visibility
    "S", "", // Toggle_Sound
    "M", "", // Toggle_Music
    "T", "", // Send_Message
    "K", "", // View_Player
    "F12", "", // Screenshot
    "Escape", "", // Menu
    "`", "", // Show_Console
    "F7", "", // Mouse_Aiming
    "CapLck", "", // AutoRun
    "'", "", // Next_Weapon
    ";", "", // Previous_Weapon
    "F9", "", // Quick_Load
};

// Reference game.c reads only these five configured slots. The remaining
// actions in oldkeydefaults use the effective fixed scans from the game.
static constexpr struct { unsigned slot; GameFunction action; } legacyKeySlots[] =
{
    {0, gamefunc_Move_Forward}, {1, gamefunc_Move_Backward},
    {2, gamefunc_Turn_Left}, {3, gamefunc_Turn_Right}, {5, gamefunc_Strafe},
};
static kb_scancode legacyKeys[] = {sc_UpArrow, sc_DownArrow, sc_LeftArrow, sc_RightArrow, sc_RightControl};
static_assert(ARRAY_SIZE(legacyKeys) == ARRAY_SIZE(legacyKeySlots), "one key per legacy slot");
bool ld_input_classic_keys;
static kb_scancode legacyMovementKeys[4][2];

static const char *mousedefaults[MAXMOUSEBUTTONS] =
{
    "Fire",
    "Open",
    "Jump",
    nullptr,
    "Previous_Weapon",
    "Next_Weapon",
};

ud_setup_t gSetup;

static std::string userDirectory, setupfilename;
static int32_t scripthandle = -1;
static int32_t setupread;

// JBF 20031211: Store the input settings because
// (currently) mact can't regurgitate them
int32_t MouseFunctions[MAXMOUSEBUTTONS][2];
int32_t JoystickFunctions[MAXJOYBUTTONSANDHATS][2];
int32_t JoystickDigitalFunctions[MAXJOYAXES][2];
int32_t JoystickAnalogueAxes[MAXJOYAXES];
int32_t JoystickAnalogueScale[MAXJOYAXES];
int32_t JoystickAnalogueInvert[MAXJOYAXES];
int32_t JoystickAnalogueDead[MAXJOYAXES];
int32_t JoystickAnalogueSaturate[MAXJOYAXES];
kb_scancode KeyboardKeys[NUMGAMEFUNCTIONS][2];

static void SetupGameButtons()
{
    for (int i = 0; i < NUMGAMEFUNCTIONS; i++)
        CONTROL_DefineFlag(i, false);
}

static hashtable_t h_gamefuncs = { NUMGAMEFUNCTIONS<<1, NULL };

int32_t CONFIG_FunctionNameToNum(const char *func)
{
    if (!func)
        return -1;

    return hash_findcase(&h_gamefuncs, func);
}


static char const * CONFIG_FunctionNumToName(int32_t func)
{
    if ((unsigned)func >= (unsigned)NUMGAMEFUNCTIONS)
        return "";
    return gamefunctions[func];
}


int32_t CONFIG_AnalogNameToNum(const char *func)
{
    if (!func)
        return -1;
    else if (!Bstrcasecmp(func, "analog_turning"))
        return analog_turning;
    else if (!Bstrcasecmp(func, "analog_strafing"))
        return analog_strafing;
    else if (!Bstrcasecmp(func, "analog_elevation"))
        return analog_elevation;
    else if (!Bstrcasecmp(func, "analog_rolling"))
        return analog_rolling;
    else if (!Bstrcasecmp(func, "analog_moving"))
        return analog_moving;
    else if (!Bstrcasecmp(func, "analog_lookingupanddown"))
        return analog_lookingupanddown;
    else
        return -1;
}


static char const * CONFIG_AnalogNumToName(int32_t func)
{
    switch (func)
    {
    case analog_turning:
        return "analog_turning";
    case analog_strafing:
        return "analog_strafing";
    case analog_elevation:
        return "analog_elevation";
    case analog_rolling:
        return "analog_rolling";
    case analog_moving:
        return "analog_moving";
    case analog_lookingupanddown:
        return "analog_lookingupanddown";
    }

    return "";
}


void CONFIG_SetDefaultKeys(const char (*keyptr)[kMaxGameFuncLen])
{
    CONTROL_ClearAllBinds();

    for (int i=0; i < ARRAY_SSIZE(gamefunctions); ++i)
    {
        if (gamefunctions[i][0] == '\0')
            continue;

        int const default0 = KB_StringToScanCode(keyptr[i<<1]);
        int const default1 = KB_StringToScanCode(keyptr[(i<<1)+1]);
        CONFIG_MapKey(i, default0, default1);
    }
}

static void applyKeyDefaults(bool classic)
{
    ld_input_classic_keys = classic;
    CONFIG_SetDefaultKeys(classic ? oldkeydefaults : keydefaults);
    if (classic)
        for (unsigned i = 0; i < ARRAY_SIZE(legacyKeySlots); ++i)
        {
            auto const action = legacyKeySlots[i].action;
            if (legacyKeys[i] != KeyboardKeys[action][1] || action == gamefunc_Strafe)
                CONFIG_MapKey(action, legacyKeys[i], KeyboardKeys[action][1]);
        }
    if (classic)
        memcpy(legacyMovementKeys, KeyboardKeys, sizeof(legacyMovementKeys));
}

bool CONFIG_UsesLegacyMovementKeys(GameFunction function)
{
    return ld_input_classic_keys &&
        !memcmp(KeyboardKeys[function], legacyMovementKeys[function], sizeof(legacyMovementKeys[function]));
}

static int setDefaultKeys(osdcmdptr_t parameters)
{
    if (parameters->numparms)
        return OSDCMD_SHOWHELP;
    applyKeyDefaults(!Bstrcmp(parameters->name, "ld_keys_classic"));
    ld_input_clear();
    return OSDCMD_OK;
}

void ld_input_register_key_defaults()
{
    static osdcvardata_t aim = { "ld_mouseaiming", "apply mouse Y to pitch", &aimmode, CVAR_INT, 0, 1 };
    OSD_RegisterCvar(&aim, osdcmd_cvar_set);
    OSD_RegisterFunction("ld_keys_default", "ld_keys_default: reset keyboard to modern defaults", setDefaultKeys);
    OSD_RegisterFunction("ld_keys_classic", "ld_keys_classic: reset keyboard to classic defaults", setDefaultKeys);
}

static void CONFIG_SetGameControllerDefaultsStandard()
{
    JoystickFunctions[CONTROLLER_BUTTON_A][0] = gamefunc_Jump;
    JoystickFunctions[CONTROLLER_BUTTON_B][0] = gamefunc_Crouch;
    JoystickFunctions[CONTROLLER_BUTTON_X][0] = gamefunc_Open;
    JoystickFunctions[CONTROLLER_BUTTON_Y][0] = gamefunc_Inventory;
    JoystickFunctions[CONTROLLER_BUTTON_BACK][0] = gamefunc_Map;
    JoystickFunctions[CONTROLLER_BUTTON_START][0] = gamefunc_Menu;
    JoystickFunctions[CONTROLLER_BUTTON_LEFTSHOULDER][0] = gamefunc_Run;
    JoystickFunctions[CONTROLLER_BUTTON_RIGHTSHOULDER][0] = gamefunc_Fire;
    JoystickFunctions[CONTROLLER_BUTTON_DPAD_UP][0] = gamefunc_Weapon_1;
    JoystickFunctions[CONTROLLER_BUTTON_DPAD_RIGHT][0] = gamefunc_Weapon_2;
    JoystickFunctions[CONTROLLER_BUTTON_DPAD_DOWN][0] = gamefunc_Weapon_3;
    JoystickFunctions[CONTROLLER_BUTTON_DPAD_LEFT][0] = gamefunc_Weapon_4;
    JoystickFunctions[CONTROLLER_BUTTON_RIGHTSTICK][0] = gamefunc_Center_View;

    for (int i=0; i<MAXJOYAXES; i++)
    {
        JoystickAnalogueScale[i] = DEFAULTJOYSTICKANALOGUESCALE;
        JoystickAnalogueDead[i] = DEFAULTJOYSTICKANALOGUEDEAD;
        JoystickAnalogueSaturate[i] = DEFAULTJOYSTICKANALOGUESATURATE;
    }
    JoystickAnalogueAxes[CONTROLLER_AXIS_LEFTX] = analog_strafing;
    JoystickAnalogueAxes[CONTROLLER_AXIS_LEFTY] = analog_moving;
    JoystickAnalogueAxes[CONTROLLER_AXIS_RIGHTX] = analog_turning;
    JoystickAnalogueAxes[CONTROLLER_AXIS_RIGHTY] = analog_lookingupanddown;
    JoystickDigitalFunctions[CONTROLLER_AXIS_TRIGGERRIGHT][1] = gamefunc_Fire;
    JoystickDigitalFunctions[CONTROLLER_AXIS_TRIGGERLEFT][1] = gamefunc_Run;
}

static void CONFIG_SetDefaults()
{
# if defined RENDERTYPESDL && SDL_MAJOR_VERSION > 1
    uint32_t inited = SDL_WasInit(SDL_INIT_VIDEO);
    if (inited == 0)
        SDL_Init(SDL_INIT_VIDEO);
    else if (!(inited & SDL_INIT_VIDEO))
        SDL_InitSubSystem(SDL_INIT_VIDEO);

    SDL_DisplayMode dm;
    if (SDL_GetDesktopDisplayMode(0, &dm) == 0)
    {
        gSetup.xdim = dm.w;
        gSetup.ydim = dm.h;
    }
    else
# endif
    {
        gSetup.xdim = 1024;
        gSetup.ydim = 768;
    }

#ifdef USE_OPENGL
    gSetup.bpp = 32;
#else
    gSetup.bpp = 8;
#endif
    gSetup.fullscreen = 1;
    gSetup.forcesetup = 1;
    gSetup.noautoload = 1;
    gSetup.usejoystick = 1;
    gSetup.usemouse = 1;
    Bstrcpy(gSetup.content, ".");
    gSetup.defFile[0] = 0;

    gSetup.effects = 1;
    gSetup.mixRate = 44100;
    gSetup.effectsVolume = 255;
    gSetup.music = 1;
    gSetup.musicVolume = 255;
    gSetup.channels = 2;
    gSetup.voices = LD_SOUND_VOICE_LIMIT;
    gSetup.musicDevice = ASS_WinMM;
    gSetup.mouseSensitivity = 128;
    gSetup.visibility = 13;
    gSetup.brightness = 1;

    ud.mouseaiming = 0;
    ud.auto_run = 0;
    aimmode = 1;
    ud.mouseflip = 1;
    MouseBias = 0;

    CONFIG_SetDefaultKeys(keydefaults);
    memset(MouseFunctions, -1, sizeof(MouseFunctions));
    memset(JoystickFunctions, -1, sizeof(JoystickFunctions));
    memset(JoystickDigitalFunctions, -1, sizeof(JoystickDigitalFunctions));
    memset(JoystickAnalogueAxes, -1, sizeof(JoystickAnalogueAxes));
    memset(JoystickAnalogueInvert, 0, sizeof(JoystickAnalogueInvert));

    for (int i=0; i<MAXMOUSEBUTTONS; i++)
        MouseFunctions[i][0] = CONFIG_FunctionNameToNum(mousedefaults[i]);

    CONFIG_SetGameControllerDefaultsStandard();
}

bool CONFIG_SetUserDirectory(const char *directory)
{
    std::string requested;
#ifndef _WIN32
    auto const *xdg = getenv("XDG_CONFIG_HOME");
#endif
    if (directory)
        requested = directory;
#ifndef _WIN32
    else if (xdg && xdg[0] == '/')
        requested = std::string(xdg) + "/lameduke32";
#endif
    else if (auto *home = Bgethomedir())
    {
#ifdef _WIN32
        requested = std::string(home) + "/lameduke32";
#else
        requested = std::string(home) + "/.config/lameduke32";
#endif
        Xfree(home);
    }
    if (requested.empty())
        return false;

    char absolute[4096];
    if (!absolutePath(requested.c_str(), absolute, sizeof(absolute)))
        return false;
    userDirectory = absolute;
    setupfilename = userDirectory + "/" kSetupFilename;
    return true;
}

const char *CONFIG_UserDirectory() { return userDirectory.c_str(); }

static void CONFIG_ReadNumber(const char *section, const char *name, int32_t &value, int low, int high)
{
    SCRIPT_GetNumber(scripthandle, section, name, &value);
    value = clamp(value, low, high);
}

int CONFIG_ReadSetup()
{
    if (!osd)
        OSD_Init();
    hash_init(&h_gamefuncs);
    for (int i=0; i<NUMGAMEFUNCTIONS; i++)
        hash_add(&h_gamefuncs, gamefunctions[i], i, 0);

    CONTROL_ClearAssignments();
    CONFIG_SetDefaults();
    setupread = 1;

    struct Bstat status;
    // SCRIPTLIB expects an existing file with a length representable in int32_t.
    if (!Bstat(setupfilename.c_str(), &status) && (status.st_mode & S_IFMT) == S_IFREG &&
        status.st_size > 0 && status.st_size < INT32_MAX)
        scripthandle = SCRIPT_Load(setupfilename.c_str());

    if (scripthandle < 0)
        return -1;

    CONFIG_ReadNumber("Setup", "ForceSetup", gSetup.forcesetup, 0, 1);
    CONFIG_ReadNumber("Setup", "NoAutoLoad", gSetup.noautoload, 0, 1);
    char *content = NULL;
    if (!SCRIPT_GetStringPtr(scripthandle, "Setup", "ContentDirectory", &content) &&
        content && *content && Bstrlen(content) < sizeof(gSetup.content))
        Bstrncpyz(gSetup.content, content, sizeof(gSetup.content));
    char *defFile;
    if (!SCRIPT_GetStringPtr(scripthandle, "Setup", "DefFile", &defFile) &&
        defFile && Bstrlen(defFile) < sizeof(gSetup.defFile))
        Bstrncpyz(gSetup.defFile, defFile, sizeof(gSetup.defFile));
    Xfree(content);

    CONFIG_ReadNumber("Screen Setup", "ScreenBPP", gSetup.bpp, 8, 32);
#ifdef USE_OPENGL
    gSetup.bpp = gSetup.bpp == 32 ? 32 : 8;
#else
    gSetup.bpp = 8;
#endif
    CONFIG_ReadNumber("Screen Setup", "ScreenHeight", gSetup.ydim, 200, MAXYDIM);
    CONFIG_ReadNumber("Screen Setup", "ScreenMode", gSetup.fullscreen, 0, 1);
    CONFIG_ReadNumber("Screen Setup", "ScreenWidth", gSetup.xdim, 320, MAXXDIM);

    vec2_t windowPos;
    if (!SCRIPT_GetNumber(scripthandle, "Screen Setup", "WindowPosX", &windowPos.x)
        && !SCRIPT_GetNumber(scripthandle, "Screen Setup", "WindowPosY", &windowPos.y))
    {
        g_windowPos = windowPos;
        g_windowPosValid = true;
    }

    int32_t classicKeys = 0;
    CONFIG_ReadNumber("Controls", "ClassicKeys", classicKeys, 0, 1);
    for (unsigned i = 0; i < ARRAY_SIZE(legacyKeySlots); ++i)
    {
        int32_t scan = legacyKeys[i];
        CONFIG_ReadNumber("ClassicKeyDefinitions", gamefunctions[legacyKeySlots[i].action], scan, 0, 255);
        legacyKeys[i] = *KB_ScanCodeToString(scan) ? scan : KEYUNDEFINED;
    }
    if (classicKeys)
        applyKeyDefaults(true);

    CONFIG_ReadNumber("Controls", "UseMouse", gSetup.usemouse, 0, 1);
    CONFIG_ReadNumber("Controls", "UseJoystick", gSetup.usejoystick, 0, 1);
    CONFIG_ReadNumber("Controls", "MouseSensitivity", gSetup.mouseSensitivity, 0, 255);
    CONFIG_ReadNumber("Sound Setup", "SoundEnabled", gSetup.effects, 0, 1);
    CONFIG_ReadNumber("Sound Setup", "MusicEnabled", gSetup.music, 0, 1);
    CONFIG_ReadNumber("Sound Setup", "FXVolume", gSetup.effectsVolume, 0, 255);
    CONFIG_ReadNumber("Sound Setup", "MusicVolume", gSetup.musicVolume, 0, 255);
    CONFIG_ReadNumber("Sound Setup", "MixRate", gSetup.mixRate, 8000, 48000);
    CONFIG_ReadNumber("Sound Setup", "NumChannels", gSetup.channels, 1, 2);
    CONFIG_ReadNumber("Sound Setup", "NumVoices", gSetup.voices, 1, 128);
    CONFIG_ReadNumber("Sound Setup", "MusicDevice", gSetup.musicDevice, ASS_AutoDetect, ASS_NumSoundCards - 1);
    CONFIG_ReadNumber("Game Setup", "Brightness", gSetup.brightness, 0, 4);
    CONFIG_ReadNumber("Game Setup", "Visibility", gSetup.visibility, 7, 16);

    for (int i=0; i<NUMGAMEFUNCTIONS; i++)
    {
        auto raw = SCRIPT_GetRaw(scripthandle, "KeyDefinitions", gamefunctions[i]);
        if (raw && *raw)
        {
            // Each decoded string fits in the raw entry's byte extent.
            std::string first(Bstrlen(raw) + 1, '\0'), second(first.size(), '\0');
            SCRIPT_GetDoubleString(scripthandle, "KeyDefinitions", gamefunctions[i], &first[0], &second[0]);
            CONFIG_MapKey(i, KB_StringToScanCode(first.c_str()), KB_StringToScanCode(second.c_str()));
        }
    }

    return 0;
}

void CONFIG_MapKey(int which, kb_scancode key1, kb_scancode key2)
{
    KeyboardKeys[which][0] = key1;
    KeyboardKeys[which][1] = key2;
    if (which == gamefunc_Show_Console)
        OSD_CaptureKey(key1 ? key1 : key2);
    else
        CONTROL_MapKey(which, key1, key2);
}

static bool readLegacy(const char *assets, const char *name, uint8_t *bytes, size_t length)
{
    char path[4096];
    int const pathLength = Bsnprintf(path, sizeof(path), "%s/%s", assets, name);
    if (unsigned(pathLength) >= sizeof(path) || !buildvfs_findcase(path, strlen(assets) + 1))
        return false;
    auto *file = fopen(path, "rb");
    if (!file)
        return false;
    bool const complete = fread(bytes, 1, length, file) == length;
    fclose(file);
    return complete;
}

void CONFIG_ImportLegacy(const char *assets)
{
    uint8_t setup[23];
    if (readLegacy(assets, "SETUP.DAT", setup, sizeof(setup)))
    {
        gSetup.effects = setup[1] != 0;
        gSetup.music = setup[2] != 0;
        gSetup.usemouse = setup[3] != 0;

        for (unsigned i = 0; i < ARRAY_SIZE(legacyKeySlots); ++i)
        {
            auto const key = setup[6 + legacyKeySlots[i].slot];
            legacyKeys[i] = *KB_ScanCodeToString(key) ? key : KEYUNDEFINED;
        }
    }

    uint8_t settings[21];
    if (readLegacy(assets, "USERDEFS.TMP", settings, sizeof(settings)))
    {
        gSetup.visibility = clamp<int>(settings[0], 7, 16);
        gSetup.brightness = min<int>(settings[2], 4);
        gSetup.effects = gSetup.effects && settings[3];
        gSetup.effectsVolume = clamp<int>(int16_t(ld_v5_read_u16(settings + 7)), 0, 255);
        gSetup.music = gSetup.music && settings[4];
        gSetup.musicVolume = clamp<int>(int16_t(ld_v5_read_u16(settings + 9)), 0, 255);
        gSetup.mouseSensitivity = clamp<int>(int16_t(ld_v5_read_u16(settings + 15)), 0, 255);
    }
}

static int CONFIG_GetBinding(char const *entry, int fallback, int32_t (*tonum)(const char *))
{
    char *value = NULL;
    if (!SCRIPT_GetStringPtr(scripthandle, "Controls", entry, &value))
        fallback = tonum(value);
    Xfree(value);
    return fallback;
}

static void CONFIG_SetupMouse(void)
{
    char str[80];

    for (int i=0; i<MAXMOUSEBUTTONS; i++)
    {
        Bsprintf(str,"MouseButton%d",i);
        MouseFunctions[i][0] = CONFIG_GetBinding(str, MouseFunctions[i][0], CONFIG_FunctionNameToNum);

        Bsprintf(str,"MouseButtonClicked%d",i);
        MouseFunctions[i][1] = CONFIG_GetBinding(str, MouseFunctions[i][1], CONFIG_FunctionNameToNum);
    }

    for (int i=0; i<MAXMOUSEBUTTONS; i++)
    {
        CONTROL_MapButton(MouseFunctions[i][0], i, 0, controldevice_mouse);
        CONTROL_MapButton(MouseFunctions[i][1], i, 1,  controldevice_mouse);
    }
}


static void CONFIG_ReadJoystick()
{
    int32_t i;
    char str[80];

    for (i=0; i<MAXJOYBUTTONSANDHATS; i++)
    {
        Bsprintf(str,"ControllerButton%d",i);
        JoystickFunctions[i][0] = CONFIG_GetBinding(str, JoystickFunctions[i][0], CONFIG_FunctionNameToNum);

        Bsprintf(str,"ControllerButtonClicked%d",i);
        JoystickFunctions[i][1] = CONFIG_GetBinding(str, JoystickFunctions[i][1], CONFIG_FunctionNameToNum);
    }

    // map over the axes
    for (i=0; i<MAXJOYAXES; i++)
    {
        Bsprintf(str,"ControllerAnalogAxes%d",i);
        JoystickAnalogueAxes[i] = CONFIG_GetBinding(str, JoystickAnalogueAxes[i], CONFIG_AnalogNameToNum);

        Bsprintf(str,"ControllerDigitalAxes%d_0",i);
        JoystickDigitalFunctions[i][0] = CONFIG_GetBinding(str, JoystickDigitalFunctions[i][0], CONFIG_FunctionNameToNum);

        Bsprintf(str,"ControllerDigitalAxes%d_1",i);
        JoystickDigitalFunctions[i][1] = CONFIG_GetBinding(str, JoystickDigitalFunctions[i][1], CONFIG_FunctionNameToNum);

        Bsprintf(str,"ControllerAnalogScale%d",i);
        CONFIG_ReadNumber("Controls", str, JoystickAnalogueScale[i], 0, 262144);

        Bsprintf(str,"ControllerAnalogInvert%d",i);
        CONFIG_ReadNumber("Controls", str, JoystickAnalogueInvert[i], 0, 1);

        Bsprintf(str,"ControllerAnalogDead%d",i);
        CONFIG_ReadNumber("Controls", str, JoystickAnalogueDead[i], 0, 9999);

        Bsprintf(str,"ControllerAnalogSaturate%d",i);
        CONFIG_ReadNumber("Controls", str, JoystickAnalogueSaturate[i], JoystickAnalogueDead[i] + 1, 10000);
    }

}

static void CONFIG_ApplyJoystickMappings()
{
    for (int i=0; i<MAXJOYBUTTONSANDHATS; i++)
    {
        CONTROL_MapButton(JoystickFunctions[i][0], i, 0, controldevice_joystick);
        CONTROL_MapButton(JoystickFunctions[i][1], i, 1,  controldevice_joystick);
    }
    for (int i=0; i<MAXJOYAXES; i++)
    {
        CONTROL_MapAnalogAxis(i, JoystickAnalogueAxes[i]);
        CONTROL_MapDigitalAxis(i, JoystickDigitalFunctions[i][0], 0);
        CONTROL_MapDigitalAxis(i, JoystickDigitalFunctions[i][1], 1);
        CONTROL_SetAnalogAxisScale(i, JoystickAnalogueScale[i], controldevice_joystick);
        CONTROL_SetAnalogAxisInvert(i, JoystickAnalogueInvert[i]);
    }
    for (int i = 0; i < min(joystick.numAxes, MAXJOYAXES); ++i)
        JOYSTICK_SetDeadZone(i, JoystickAnalogueDead[i], JoystickAnalogueSaturate[i]);
}

void CONFIG_ResetJoystick()
{
    memset(JoystickFunctions, -1, sizeof(JoystickFunctions));
    memset(JoystickDigitalFunctions, -1, sizeof(JoystickDigitalFunctions));
    memset(JoystickAnalogueAxes, -1, sizeof(JoystickAnalogueAxes));
    memset(JoystickAnalogueInvert, 0, sizeof(JoystickAnalogueInvert));
    CONFIG_SetGameControllerDefaultsStandard();
    CONFIG_ApplyJoystickMappings();
}

bool SetupInput()
{
    if (CONTROL_Startup(controltype_keyboardandmouse, NULL, 120))
        return false;
    SetupGameButtons();
    ld_input_register_key_defaults();
    CONFIG_SetupMouse();
    CONFIG_ReadJoystick();
    CONFIG_ApplyJoystickMappings();

    CONTROL_JoystickEnabled = (gSetup.usejoystick && CONTROL_JoyPresent);
    CONTROL_MouseEnabled    = (gSetup.usemouse && CONTROL_MousePresent);
    CONTROL_BindsEnabled = true;

    return true;
}

static void CONFIG_WriteSettings(void) // Save console binds, aliases and variables to the profile.
{
    auto const filename = userDirectory + "/" kSettingsFilename;
    buildvfs_FILE fp = buildvfs_fopen_write(filename.c_str());
    if (fp)
    {
        buildvfs_fputstr(fp, "// this file is automatically generated by ");
        buildvfs_fputstrptr(fp, AppProperName);
        buildvfs_fputstr(fp, "\n");

        for (int i=0; i<MAXBOUNDKEYS+MAXMOUSEBUTTONS; i++)
        {
            if (CONTROL_KeyIsBound(i))
            {
                buildvfs_fputstr(fp, "bind \"");
                buildvfs_fputstrptr(fp, CONTROL_KeyBinds[i].key);
                if (CONTROL_KeyBinds[i].repeat)
                    buildvfs_fputstr(fp, "\" \"");
                else
                    buildvfs_fputstr(fp, "\" norepeat \"");
                buildvfs_fputstrptr(fp, CONTROL_KeyBinds[i].cmdstr);
                buildvfs_fputstr(fp, "\"\n");
            }
        }

        OSD_WriteAliases(fp);
        OSD_WriteCvars(fp);

        buildvfs_fclose(fp);

        OSD_Printf("Wrote %s\n", filename.c_str());

        return;
    }

    OSD_Printf("Error writing %s: %s\n", filename.c_str(), strerror(errno));
}

void CONFIG_WriteSetup()
{
    char buf[256];
    if (!setupread) return;

    if (scripthandle < 0)
        scripthandle = SCRIPT_Init(setupfilename.c_str());
    if (scripthandle < 0)
        return;

    SCRIPT_PutNumber(scripthandle, "Setup", "ForceSetup", gSetup.forcesetup, FALSE, FALSE);
    SCRIPT_PutNumber(scripthandle, "Setup", "NoAutoLoad", gSetup.noautoload, FALSE, FALSE);
    SCRIPT_PutString(scripthandle, "Setup", "ContentDirectory", gSetup.content);
    SCRIPT_PutString(scripthandle, "Setup", "DefFile", gSetup.defFile);
    SCRIPT_PutNumber(scripthandle, "Screen Setup", "ScreenBPP", gSetup.bpp, FALSE, FALSE);
    SCRIPT_PutNumber(scripthandle, "Screen Setup", "ScreenHeight", gSetup.ydim, FALSE, FALSE);
    SCRIPT_PutNumber(scripthandle, "Screen Setup", "ScreenMode", gSetup.fullscreen, FALSE, FALSE);
    SCRIPT_PutNumber(scripthandle, "Screen Setup", "ScreenWidth", gSetup.xdim, FALSE, FALSE);

    if (g_windowPosValid)
    {
        SCRIPT_PutNumber(scripthandle, "Screen Setup", "WindowPosX", g_windowPos.x, FALSE, FALSE);
        SCRIPT_PutNumber(scripthandle, "Screen Setup", "WindowPosY", g_windowPos.y, FALSE, FALSE);
    }

    SCRIPT_PutNumber(scripthandle, "Controls", "ClassicKeys", ld_input_classic_keys, FALSE, FALSE);
    for (unsigned i = 0; i < ARRAY_SIZE(legacyKeySlots); ++i)
        SCRIPT_PutNumber(scripthandle, "ClassicKeyDefinitions", gamefunctions[legacyKeySlots[i].action],
                         legacyKeys[i], FALSE, FALSE);

    SCRIPT_PutNumber(scripthandle, "Controls", "UseMouse", gSetup.usemouse, FALSE, FALSE);
    SCRIPT_PutNumber(scripthandle, "Controls", "UseJoystick", gSetup.usejoystick, FALSE, FALSE);
    SCRIPT_PutNumber(scripthandle, "Controls", "MouseSensitivity", gSetup.mouseSensitivity, FALSE, FALSE);
    SCRIPT_PutNumber(scripthandle, "Sound Setup", "SoundEnabled", gSetup.effects, FALSE, FALSE);
    SCRIPT_PutNumber(scripthandle, "Sound Setup", "MusicEnabled", gSetup.music, FALSE, FALSE);
    SCRIPT_PutNumber(scripthandle, "Sound Setup", "FXVolume", gSetup.effectsVolume, FALSE, FALSE);
    SCRIPT_PutNumber(scripthandle, "Sound Setup", "MusicVolume", gSetup.musicVolume, FALSE, FALSE);
    SCRIPT_PutNumber(scripthandle, "Sound Setup", "MixRate", gSetup.mixRate, FALSE, FALSE);
    SCRIPT_PutNumber(scripthandle, "Sound Setup", "NumChannels", gSetup.channels, FALSE, FALSE);
    SCRIPT_PutNumber(scripthandle, "Sound Setup", "NumVoices", gSetup.voices, FALSE, FALSE);
    SCRIPT_PutNumber(scripthandle, "Sound Setup", "MusicDevice", gSetup.musicDevice, FALSE, FALSE);
    SCRIPT_PutNumber(scripthandle, "Game Setup", "Brightness", gSetup.brightness, FALSE, FALSE);
    SCRIPT_PutNumber(scripthandle, "Game Setup", "Visibility", gSetup.visibility, FALSE, FALSE);

    for (int i=0; i<NUMGAMEFUNCTIONS; i++)
        SCRIPT_PutDoubleString(scripthandle, "KeyDefinitions", gamefunctions[i],
                               KB_ScanCodeToString(KeyboardKeys[i][0]), KB_ScanCodeToString(KeyboardKeys[i][1]));

    for (int i=0; i<MAXMOUSEBUTTONS; i++)
    {
        Bsprintf(buf, "MouseButton%d", i);
        SCRIPT_PutString(scripthandle, "Controls", buf, CONFIG_FunctionNumToName(MouseFunctions[i][0]));

        Bsprintf(buf, "MouseButtonClicked%d", i);
        SCRIPT_PutString(scripthandle, "Controls", buf, CONFIG_FunctionNumToName(MouseFunctions[i][1]));
    }

    for (int dummy=0; dummy<MAXJOYBUTTONSANDHATS; dummy++)
    {
        Bsprintf(buf, "ControllerButton%d", dummy);
        SCRIPT_PutString(scripthandle, "Controls", buf, CONFIG_FunctionNumToName(JoystickFunctions[dummy][0]));

        Bsprintf(buf, "ControllerButtonClicked%d", dummy);
        SCRIPT_PutString(scripthandle, "Controls", buf, CONFIG_FunctionNumToName(JoystickFunctions[dummy][1]));
    }
    for (int dummy=0; dummy<MAXJOYAXES; dummy++)
    {
        Bsprintf(buf, "ControllerAnalogAxes%d", dummy);
        SCRIPT_PutString(scripthandle, "Controls", buf, CONFIG_AnalogNumToName(JoystickAnalogueAxes[dummy]));

        Bsprintf(buf, "ControllerDigitalAxes%d_0", dummy);
        SCRIPT_PutString(scripthandle, "Controls", buf, CONFIG_FunctionNumToName(JoystickDigitalFunctions[dummy][0]));

        Bsprintf(buf, "ControllerDigitalAxes%d_1", dummy);
        SCRIPT_PutString(scripthandle, "Controls", buf, CONFIG_FunctionNumToName(JoystickDigitalFunctions[dummy][1]));

        Bsprintf(buf, "ControllerAnalogScale%d", dummy);
        SCRIPT_PutNumber(scripthandle, "Controls", buf, JoystickAnalogueScale[dummy], FALSE, FALSE);

        Bsprintf(buf, "ControllerAnalogInvert%d", dummy);
        SCRIPT_PutNumber(scripthandle, "Controls", buf, JoystickAnalogueInvert[dummy], FALSE, FALSE);

        Bsprintf(buf, "ControllerAnalogDead%d", dummy);
        SCRIPT_PutNumber(scripthandle, "Controls", buf, JoystickAnalogueDead[dummy], FALSE, FALSE);

        Bsprintf(buf, "ControllerAnalogSaturate%d", dummy);
        SCRIPT_PutNumber(scripthandle, "Controls", buf, JoystickAnalogueSaturate[dummy], FALSE, FALSE);
    }

    SCRIPT_Save(scripthandle, setupfilename.c_str());
    SCRIPT_Free(scripthandle);
    scripthandle = -1;

    OSD_Printf("Wrote %s\n", setupfilename.c_str());
    CONFIG_WriteSettings();
    Bfflush(NULL);
}

void CONFIG_ApplyGameSettings()
{
    visibility = ud.visibility = gSetup.visibility;
    ud.brightness = gSetup.brightness;
    ud.mouse_sensitivity = gSetup.mouseSensitivity;
    ud.sound_volume = gSetup.effectsVolume;
    ud.music_volume = gSetup.musicVolume;
    ud.SoundToggle = ud.MusicToggle = 1;
    ud.debug = 0;
    option[3] = gSetup.usemouse;
}

void CONFIG_CaptureGameSettings()
{
    gSetup.effectsVolume = clamp<int>(ud.sound_volume, 0, 255);
    gSetup.musicVolume = clamp<int>(ud.music_volume, 0, 255);
    gSetup.mouseSensitivity = clamp<int>(ud.mouse_sensitivity, 0, 255);
    gSetup.visibility = clamp<int>(ud.visibility, 7, 16);
    gSetup.brightness = clamp<int>(ud.brightness, 0, 4);
}
}
