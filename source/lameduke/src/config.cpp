#include "game_engine.h"

#include "config.h"
#include "frontend_gamefunc.h"
#include "osd.h"
#include "scriplib.h"

#include <string>

namespace lameduke
{
extern user_defs ud;
FrontendConfig gSetup;

namespace
{
constexpr char kConfig[] = "lameduke32.cfg";
constexpr char kCvars[] = "lameduke32_cvars.cfg";
constexpr char kControls[] = "Controls";
constexpr char kKeys[] = "KeyDefinitions";
std::string userDirectory;

struct KeyDefault { const char *name, *primary, *secondary; };
constexpr KeyDefault keyDefaults[] = {
    {"Move_Forward", "Up", "Kpad8"}, {"Move_Backward", "Down", "Kpad2"},
    {"Turn_Left", "Left", "Kpad4"}, {"Turn_Right", "Right", "Kpad6"},
    {"Strafe", "RCtrl", "LAlt"}, {"Strafe_Left", ",", ""}, {"Strafe_Right", ".", ""},
    {"Run", "LShift", "RShift"}, {"Jump", "A", ""}, {"Crouch", "Z", ""},
    {"Fire", "LCtrl", ""}, {"Open", "Space", ""},
    {"Weapon_1", "1", ""}, {"Weapon_2", "2", ""}, {"Weapon_3", "3", ""},
    {"Weapon_4", "4", ""}, {"Weapon_5", "5", ""}, {"Weapon_6", "6", ""},
    {"Look_Up", "PgUp", "Kpad7"}, {"Look_Down", "PgDn", "Kpad1"},
    {"Look_Left", "Kpad0", "Insert"}, {"Look_Right", "Kpad.", "Delete"},
    {"Center_View", "Kpad5", "Home"}, {"Inventory", "I", ""}, {"Map", "Tab", ""},
    {"Enlarge_Screen", "Kpad+", "="}, {"Shrink_Screen", "Kpad-", "-"},
    {"Pause", "P", "Pause"}, {"Holster_Weapon", "Enter", "KpdEnt"},
    {"Knuckles", "C", ""}, {"Steroids", "F1", ""}, {"Shield", "F2", ""},
    {"Scuba", "F3", ""}, {"Holo_Duke", "F4", ""}, {"Jetpack", "F5", ""},
    {"Debug_Doors", "U", ""}, {"Debug_Toggle", "D", ""}, {"Debug_Warp", "W", ""},
    {"Reserved_F6", "F6", ""}, {"Brightness", "F10", ""}, {"Visibility", "V", ""},
    {"Toggle_Sound", "S", ""}, {"Toggle_Music", "M", ""}, {"Menu", "Escape", ""},
    {"Send_Message", "T", ""}, {"View_Player", "K", ""}, {"Screenshot", "F12", ""},
    {"Show_Console", "`", ""},
};

constexpr const char *analogNames[] = {
    "analog_turning", "analog_strafing", "analog_lookingupanddown",
    "analog_elevation", "analog_rolling", "analog_moving"
};
static_assert(ARRAY_SIZE(analogNames) == analog_maxtype);
static_assert(NUMGAMEFUNCTIONS <= CONTROL_NUM_FLAGS);

kb_scancode keyboardKeys[NUMGAMEFUNCTIONS][2];
int mouseButtons[MAXMOUSEBUTTONS][2];
int controllerButtons[MAXJOYBUTTONSANDHATS][2];
struct ControllerAxis
{
    int analog = -1;
    int digital[2] = {-1, -1};
    int32_t scale = 65536, invert = 0, dead = 1000, saturate = 9500;
};
ControllerAxis controllerAxes[MAXJOYAXES];

struct NumberSetting
{
    const char *section, *name;
    int32_t FrontendConfig::*value;
    int32_t minimum, maximum;
};
constexpr NumberSetting numbers[] = {
    {"Setup", "ForceSetup", &FrontendConfig::showLauncher, 0, 1},
    {"Screen Setup", "ScreenWidth", &FrontendConfig::width, 320, MAXXDIM},
    {"Screen Setup", "ScreenHeight", &FrontendConfig::height, 200, MAXYDIM},
    {"Screen Setup", "ScreenBPP", &FrontendConfig::depth, 8, 32},
    {"Screen Setup", "ScreenMode", &FrontendConfig::fullscreen, 0, 1},
    {"Sound Setup", "SoundEnabled", &FrontendConfig::effects, 0, 1},
    {"Sound Setup", "MusicEnabled", &FrontendConfig::music, 0, 1},
    {"Sound Setup", "FXVolume", &FrontendConfig::effectsVolume, 0, 255},
    {"Sound Setup", "MusicVolume", &FrontendConfig::musicVolume, 0, 255},
    {"Sound Setup", "MixRate", &FrontendConfig::mixRate, 8000, 48000},
    {"Sound Setup", "NumChannels", &FrontendConfig::channels, 1, 2},
    {kControls, "UseMouse", &FrontendConfig::mouse, 0, 1},
    {kControls, "UseJoystick", &FrontendConfig::controller, 0, 1},
    {kControls, "MouseSensitivity", &FrontendConfig::mouseSensitivity, 0, 255},
    {"Game Setup", "Visibility", &FrontendConfig::visibility, 7, 16},
    {"Game Setup", "Brightness", &FrontendConfig::brightness, 0, 4},
};

std::string userPath(const char *name)
{
    return userDirectory + "/" + name;
}

void setControlDefaults()
{
    memset(keyboardKeys, 0, sizeof(keyboardKeys));
    for (auto const &key : keyDefaults)
    {
        int const function = CONFIG_FunctionNameToNum(key.name);
        if (function >= 0)
        {
            keyboardKeys[function][0] = KB_StringToScanCode(key.primary);
            keyboardKeys[function][1] = KB_StringToScanCode(key.secondary);
        }
    }

    memset(mouseButtons, -1, sizeof(mouseButtons));
    mouseButtons[0][0] = CONFIG_FunctionNameToNum("Fire");
    mouseButtons[1][0] = CONFIG_FunctionNameToNum("Open");
    mouseButtons[2][0] = CONFIG_FunctionNameToNum("Jump");

    memset(controllerButtons, -1, sizeof(controllerButtons));
    controllerButtons[CONTROLLER_BUTTON_A][0] = CONFIG_FunctionNameToNum("Jump");
    controllerButtons[CONTROLLER_BUTTON_B][0] = CONFIG_FunctionNameToNum("Crouch");
    controllerButtons[CONTROLLER_BUTTON_X][0] = CONFIG_FunctionNameToNum("Open");
    controllerButtons[CONTROLLER_BUTTON_Y][0] = CONFIG_FunctionNameToNum("Inventory");
    controllerButtons[CONTROLLER_BUTTON_BACK][0] = CONFIG_FunctionNameToNum("Map");
    controllerButtons[CONTROLLER_BUTTON_START][0] = CONFIG_FunctionNameToNum("Menu");
    controllerButtons[CONTROLLER_BUTTON_LEFTSHOULDER][0] = CONFIG_FunctionNameToNum("Run");
    controllerButtons[CONTROLLER_BUTTON_RIGHTSHOULDER][0] = CONFIG_FunctionNameToNum("Fire");

    for (auto &axis : controllerAxes)
        axis = {};
    controllerAxes[CONTROLLER_AXIS_LEFTX].analog = analog_strafing;
    controllerAxes[CONTROLLER_AXIS_LEFTY].analog = analog_moving;
    controllerAxes[CONTROLLER_AXIS_RIGHTX].analog = analog_turning;
    controllerAxes[CONTROLLER_AXIS_RIGHTY].analog = analog_lookingupanddown;
    controllerAxes[CONTROLLER_AXIS_TRIGGERRIGHT].digital[1] = CONFIG_FunctionNameToNum("Fire");
    controllerAxes[CONTROLLER_AXIS_TRIGGERLEFT].digital[1] = CONFIG_FunctionNameToNum("Run");
}

int readNumber(int script, const char *section, const char *name, int32_t fallback, int low, int high)
{
    int32_t value = fallback;
    SCRIPT_GetNumber(script, section, name, &value);
    return clamp(value, low, high);
}

template <typename Parse>
void configBinding(int script, bool write, const char *key, int &value, const char *name, Parse parse)
{
    if (write)
        SCRIPT_PutString(script, kControls, key, name ? name : "");
    else
    {
        char *text = nullptr;
        if (SCRIPT_GetStringPtr(script, kControls, key, &text) == 0)
            value = parse(text);
        Xfree(text);
    }
}

void configControls(int script, bool write)
{
    for (int function = 0; function < NUMGAMEFUNCTIONS; ++function)
    {
        auto &keys = keyboardKeys[function];
        const char *name = CONFIG_FunctionNumToName(function);
        if (write)
        {
            const char *primary = KB_ScanCodeToString(keys[0]);
            const char *secondary = KB_ScanCodeToString(keys[1]);
            SCRIPT_PutDoubleString(script, kKeys, name, primary ? primary : "", secondary ? secondary : "");
        }
        else if (auto const raw = SCRIPT_GetRaw(script, kKeys, name))
        {
            // Each decoded string fits in the raw entry's byte extent.
            std::string first(strlen(raw) + 1, '\0'), second(first.size(), '\0');
            if (*raw)
                SCRIPT_GetDoubleString(script, kKeys, name, &first[0], &second[0]);
            keys[0] = KB_StringToScanCode(first.c_str());
            keys[1] = KB_StringToScanCode(second.c_str());
        }
    }

    char key[64];
    auto buttons = [&](auto &table, const char *prefix)
    {
        for (int i = 0; i < ARRAY_SSIZE(table); ++i)
            for (int clicked = 0; clicked < 2; ++clicked)
            {
                Bsnprintf(key, sizeof(key), "%s%s%d", prefix, clicked ? "Clicked" : "", i);
                int &value = table[i][clicked];
                configBinding(script, write, key, value, CONFIG_FunctionNumToName(value), CONFIG_FunctionNameToNum);
            }
    };
    buttons(mouseButtons, "MouseButton");
    buttons(controllerButtons, "ControllerButton");

    for (int i = 0; i < MAXJOYAXES; ++i)
    {
        auto &axis = controllerAxes[i];
        Bsnprintf(key, sizeof(key), "ControllerAnalogAxes%d", i);
        configBinding(script, write, key, axis.analog, axis.analog >= 0 ? analogNames[axis.analog] : "",
                      [](const char *name) {
                          for (int j = 0; j < ARRAY_SSIZE(analogNames); ++j)
                              if (!Bstrcasecmp(name, analogNames[j]))
                                  return j;
                          return -1;
                      });
        for (int direction = 0; direction < 2; ++direction)
        {
            Bsnprintf(key, sizeof(key), "ControllerDigitalAxes%d_%d", i, direction);
            int &value = axis.digital[direction];
            configBinding(script, write, key, value, CONFIG_FunctionNumToName(value), CONFIG_FunctionNameToNum);
        }
        auto number = [&](const char *name, int32_t &value, int low, int high)
        {
            Bsnprintf(key, sizeof(key), "ControllerAnalog%s%d", name, i);
            if (write)
                SCRIPT_PutNumber(script, kControls, key, value, false, false);
            else
                value = readNumber(script, kControls, key, value, low, high);
        };
        number("Scale", axis.scale, 0, 262144);
        number("Invert", axis.invert, 0, 1);
        number("Dead", axis.dead, 0, 9999);
        number("Saturate", axis.saturate, axis.dead + 1, 10000);
    }
}

bool readLegacy(const char *assets, const char *name, uint8_t *bytes, size_t length)
{
    auto const path = std::string(assets) + "/" + name;
    auto *file = fopen(path.c_str(), "rb");
    if (!file)
        return false;
    bool const complete = fread(bytes, 1, length, file) == length;
    fclose(file);
    return complete;
}

int setInputCvar(osdcmdptr_t command)
{
    int const status = osdcmd_cvar_set(command);
    if (status == OSDCMD_OK && command->numparms)
    {
        CONTROL_MouseEnabled = CONTROL_MousePresent && gSetup.mouse;
        CONTROL_JoystickEnabled = CONTROL_JoyPresent && gSetup.controller;
    }
    return status;
}

int setVolumeCvar(osdcmdptr_t command)
{
    int const status = osdcmd_cvar_set(command);
    if (status == OSDCMD_OK && command->numparms)
    {
        ud.sound_volume = gSetup.effectsVolume;
        ud.music_volume = gSetup.musicVolume;
        S_ApplyVolume();
    }
    return status;
}
}

bool CONFIG_SetUserDirectory(const char *directory)
{
    std::string requested;
    if (directory)
        requested = directory;
    else if (auto *home = Bgethomedir())
    {
        requested = std::string(home) + "/lameduke32";
        Xfree(home);
    }
    if (requested.empty())
        return false;

    char absolute[4096];
    auto const length = GetFullPathNameA(requested.c_str(), sizeof(absolute), absolute, nullptr);
    if (!length || length >= sizeof(absolute))
        return false;
    userDirectory = absolute;
    return true;
}

const char *CONFIG_UserDirectory() { return userDirectory.c_str(); }

const char *CONFIG_FunctionNumToName(int function)
{
    return (unsigned)function < NUMGAMEFUNCTIONS ? gamefunctions[function] : nullptr;
}

int CONFIG_FunctionNameToNum(const char *name)
{
    if (name && *name)
        for (int i = 0; i < NUMGAMEFUNCTIONS; ++i)
            if (!Bstrcasecmp(name, gamefunctions[i]))
                return i;
    return -1;
}

void CONFIG_MapKey(int function, kb_scancode primary, kb_scancode secondary)
{
    if ((unsigned)function >= NUMGAMEFUNCTIONS)
        return;
    keyboardKeys[function][0] = primary;
    keyboardKeys[function][1] = secondary;
    if (function == gamefunc_Show_Console)
        OSD_CaptureKey(primary);
    else
        CONTROL_MapKey(function, primary, secondary);
}

bool CONFIG_ReadSetup()
{
    gSetup = {};
    setControlDefaults();
    auto const path = userPath(kConfig);
    struct stat status;
    // SCRIPTLIB expects an existing file with a length representable in int32_t.
    if (stat(path.c_str(), &status) || !(status.st_mode & S_IFREG) ||
        status.st_size == 0 || status.st_size >= INT32_MAX)
        return false;
    int const script = SCRIPT_Load(path.c_str());
    if (script < 0)
        return false;

    for (auto const &setting : numbers)
    {
        auto &value = gSetup.*setting.value;
        value = readNumber(script, setting.section, setting.name, value, setting.minimum, setting.maximum);
    }
    gSetup.depth = gSetup.depth == 32 ? 32 : 8;

    char *content = nullptr;
    if (SCRIPT_GetStringPtr(script, "Setup", "ContentDirectory", &content) == 0 &&
        content && *content && strlen(content) < sizeof(gSetup.content))
        Bstrncpyz(gSetup.content, content, sizeof(gSetup.content));
    Xfree(content);
    configControls(script, false);
    SCRIPT_Free(script);
    return true;
}

void CONFIG_ImportLegacy(const char *assets)
{
    uint8_t setup[23];
    if (readLegacy(assets, "SETUP.DAT", setup, sizeof(setup)))
    {
        gSetup.effects = setup[1] != 0;
        gSetup.music = setup[2] != 0;
        gSetup.mouse = setup[3] != 0;

        constexpr const char *functions[] = {
            "Move_Forward", "Move_Backward", "Turn_Left", "Turn_Right", "Run", "Strafe", "Fire", "Open",
            "Jump", "Crouch", "Look_Up", "Look_Down", "Map", "View_Player",
            "Enlarge_Screen", "Shrink_Screen", "Send_Message",
        };
        for (int i = 0; i < ARRAY_SSIZE(functions); ++i)
        {
            int const function = CONFIG_FunctionNameToNum(functions[i]);
            if (function >= 0 && *KB_ScanCodeToString(setup[6 + i]))
                keyboardKeys[function][0] = setup[6 + i];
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

void CONFIG_WriteSetup()
{
    auto const path = userPath(kConfig);
    int const script = SCRIPT_Init(path.c_str());
    if (script < 0)
        return;
    SCRIPT_PutString(script, "Setup", "ContentDirectory", gSetup.content);
    for (auto const &setting : numbers)
        SCRIPT_PutNumber(script, setting.section, setting.name, gSetup.*setting.value, false, false);
    configControls(script, true);
    SCRIPT_Save(script, path.c_str());
    SCRIPT_Free(script);

    auto const cvarPath = userPath(kCvars);
    if (auto const file = buildvfs_fopen_write(cvarPath.c_str()))
    {
        OSD_WriteAliases(file);
        OSD_WriteCvars(file);
        buildvfs_fclose(file);
    }
}

void CONFIG_ApplyControls()
{
    for (int function = 0; function < NUMGAMEFUNCTIONS; ++function)
    {
        CONTROL_DefineFlag(function, false);
        CONFIG_MapKey(function, keyboardKeys[function][0], keyboardKeys[function][1]);
    }
    for (int i = 0; i < MAXMOUSEBUTTONS; ++i)
        for (int clicked = 0; clicked < 2; ++clicked)
            CONTROL_MapButton(mouseButtons[i][clicked], i, clicked, controldevice_mouse);
    for (int i = 0; i < MAXJOYBUTTONSANDHATS; ++i)
        for (int clicked = 0; clicked < 2; ++clicked)
            CONTROL_MapButton(controllerButtons[i][clicked], i, clicked, controldevice_joystick);
    for (int i = 0; i < MAXJOYAXES; ++i)
    {
        auto const &axis = controllerAxes[i];
        CONTROL_MapAnalogAxis(i, axis.analog);
        for (int direction = 0; direction < 2; ++direction)
            CONTROL_MapDigitalAxis(i, axis.digital[direction], direction);
        CONTROL_SetAnalogAxisScale(i, axis.scale, controldevice_joystick);
        CONTROL_SetAnalogAxisInvert(i, axis.invert);
        JOYSTICK_SetDeadZone(i, axis.dead, axis.saturate);
    }
    CONTROL_MouseEnabled = CONTROL_MousePresent && gSetup.mouse;
    CONTROL_JoystickEnabled = CONTROL_JoyPresent && gSetup.controller;
    CONTROL_BindsEnabled = true;
}

void CONFIG_RegisterCvars()
{
    static osdcvardata_t cvars[] = {
        { "in_mouse", "enable mouse input", &gSetup.mouse, CVAR_BOOL | CVAR_FUNCPTR | CVAR_NOSAVE, 0, 1 },
        { "in_joystick", "enable controller input", &gSetup.controller, CVAR_BOOL | CVAR_FUNCPTR | CVAR_NOSAVE, 0, 1 },
        { "snd_enabled", "enable sound effects output", &gSetup.effects, CVAR_BOOL | CVAR_NOSAVE, 0, 1 },
        { "snd_fxvolume", "sound effects volume", &gSetup.effectsVolume, CVAR_INT | CVAR_FUNCPTR | CVAR_NOSAVE, 0, 255 },
        { "snd_mixrate", "mixing rate for the next sound restart", &gSetup.mixRate, CVAR_INT | CVAR_NOSAVE, 8000, 48000 },
        { "snd_numchannels", "channel count for the next sound restart", &gSetup.channels, CVAR_INT | CVAR_NOSAVE, 1, 2 },
        { "mus_enabled", "enable music output", &gSetup.music, CVAR_BOOL | CVAR_NOSAVE, 0, 1 },
        { "mus_volume", "music volume", &gSetup.musicVolume, CVAR_INT | CVAR_FUNCPTR | CVAR_NOSAVE, 0, 255 },
    };
    for (auto &cvar : cvars)
    {
        auto handler = osdcmd_cvar_set;
        if (cvar.flags & CVAR_FUNCPTR)
            handler = !Bstrncmp(cvar.name, "in_", 3) ? setInputCvar : setVolumeCvar;
        OSD_RegisterCvar(&cvar, handler);
    }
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
    option[3] = gSetup.mouse;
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
