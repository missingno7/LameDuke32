#include "game_engine.h"

#include "config.h"
#include "gamefunc.h"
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

struct KeyBinding
{
    GameFunction function;
    kb_scancode first, second;
};

constexpr KeyBinding keyDefaults[] = {
    {gamefunc_Move_Forward, sc_UpArrow, sc_kpad_8},
    {gamefunc_Move_Backward, sc_DownArrow, sc_kpad_2},
    {gamefunc_Turn_Left, sc_LeftArrow, sc_kpad_4},
    {gamefunc_Turn_Right, sc_RightArrow, sc_kpad_6},
    {gamefunc_Strafe, sc_RightControl, sc_LeftAlt},
    {gamefunc_Strafe_Left, sc_Comma, sc_None},
    {gamefunc_Strafe_Right, sc_Period, sc_None},
    {gamefunc_Run, sc_LeftShift, sc_RightShift},
    {gamefunc_Jump, sc_A, sc_None},
    {gamefunc_Crouch, sc_Z, sc_None},
    {gamefunc_Fire, sc_LeftControl, sc_None},
    {gamefunc_Open, sc_Space, sc_None},
    {gamefunc_Weapon_1, sc_1, sc_None}, {gamefunc_Weapon_2, sc_2, sc_None},
    {gamefunc_Weapon_3, sc_3, sc_None}, {gamefunc_Weapon_4, sc_4, sc_None},
    {gamefunc_Weapon_5, sc_5, sc_None}, {gamefunc_Weapon_6, sc_6, sc_None},
    {gamefunc_Look_Up, sc_PgUp, sc_kpad_7},
    {gamefunc_Look_Down, sc_PgDn, sc_kpad_1},
    {gamefunc_Look_Left, sc_kpad_0, sc_Insert},
    {gamefunc_Look_Right, sc_kpad_Period, sc_Delete},
    {gamefunc_Center_View, sc_kpad_5, sc_Home},
    {gamefunc_Inventory, sc_I, sc_None}, {gamefunc_Map, sc_Tab, sc_None},
    {gamefunc_Enlarge_Screen, sc_kpad_Plus, sc_Equals},
    {gamefunc_Shrink_Screen, sc_kpad_Minus, sc_Minus},
    {gamefunc_Pause, sc_P, sc_Pause},
    {gamefunc_Holster_Weapon, sc_Enter, sc_kpad_Enter},
    {gamefunc_Knuckles, sc_C, sc_None}, {gamefunc_Steroids, sc_F1, sc_None},
    {gamefunc_Shield, sc_F2, sc_None}, {gamefunc_Scuba, sc_F3, sc_None},
    {gamefunc_Holo_Duke, sc_F4, sc_None}, {gamefunc_Jetpack, sc_F5, sc_None},
    {gamefunc_Debug_Doors, sc_U, sc_None}, {gamefunc_Debug_Toggle, sc_D, sc_None},
    {gamefunc_Debug_Warp, sc_W, sc_None}, {gamefunc_Reserved_F6, sc_F6, sc_None},
    {gamefunc_Brightness, sc_F10, sc_None}, {gamefunc_Visibility, sc_V, sc_None},
    {gamefunc_Toggle_Sound, sc_S, sc_None}, {gamefunc_Toggle_Music, sc_M, sc_None},
    {gamefunc_Send_Message, sc_T, sc_None}, {gamefunc_View_Player, sc_K, sc_None},
    {gamefunc_Screenshot, sc_F12, sc_None}, {gamefunc_Menu, sc_Escape, sc_None},
    {gamefunc_Show_Console, sc_Tilde, sc_None},
};

static_assert(ARRAY_SIZE(keyDefaults) == NUMGAMEFUNCTIONS);
constexpr bool hasDefaultKeys()
{
    for (int i = 0; i < NUMGAMEFUNCTIONS; ++i)
        if (keyDefaults[i].function != i || keyDefaults[i].first == sc_None)
            return false;
    return true;
}
static_assert(hasDefaultKeys());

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
    for (auto const &key : keyDefaults)
    {
        keyboardKeys[key.function][0] = key.first;
        keyboardKeys[key.function][1] = key.second;
    }

    memset(mouseButtons, -1, sizeof(mouseButtons));
    mouseButtons[0][0] = gamefunc_Fire;
    mouseButtons[1][0] = gamefunc_Open;
    mouseButtons[2][0] = gamefunc_Jump;

    memset(controllerButtons, -1, sizeof(controllerButtons));
    controllerButtons[CONTROLLER_BUTTON_A][0] = gamefunc_Jump;
    controllerButtons[CONTROLLER_BUTTON_B][0] = gamefunc_Crouch;
    controllerButtons[CONTROLLER_BUTTON_X][0] = gamefunc_Open;
    controllerButtons[CONTROLLER_BUTTON_Y][0] = gamefunc_Inventory;
    controllerButtons[CONTROLLER_BUTTON_BACK][0] = gamefunc_Map;
    controllerButtons[CONTROLLER_BUTTON_START][0] = gamefunc_Menu;
    controllerButtons[CONTROLLER_BUTTON_LEFTSHOULDER][0] = gamefunc_Run;
    controllerButtons[CONTROLLER_BUTTON_RIGHTSHOULDER][0] = gamefunc_Fire;

    controllerButtons[CONTROLLER_BUTTON_DPAD_UP][0] = gamefunc_Weapon_1;
    controllerButtons[CONTROLLER_BUTTON_DPAD_RIGHT][0] = gamefunc_Weapon_2;
    controllerButtons[CONTROLLER_BUTTON_DPAD_DOWN][0] = gamefunc_Weapon_3;
    controllerButtons[CONTROLLER_BUTTON_DPAD_LEFT][0] = gamefunc_Weapon_4;
    controllerButtons[CONTROLLER_BUTTON_RIGHTSTICK][0] = gamefunc_Center_View;

    for (auto &axis : controllerAxes)
        axis = {};
    controllerAxes[CONTROLLER_AXIS_LEFTX].analog = analog_strafing;
    controllerAxes[CONTROLLER_AXIS_LEFTY].analog = analog_moving;
    controllerAxes[CONTROLLER_AXIS_RIGHTX].analog = analog_turning;
    controllerAxes[CONTROLLER_AXIS_RIGHTY].analog = analog_lookingupanddown;
    controllerAxes[CONTROLLER_AXIS_TRIGGERRIGHT].digital[1] = gamefunc_Fire;
    controllerAxes[CONTROLLER_AXIS_TRIGGERLEFT].digital[1] = gamefunc_Run;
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

        constexpr GameFunction functions[] = {
            gamefunc_Move_Forward, gamefunc_Move_Backward, gamefunc_Turn_Left, gamefunc_Turn_Right,
            gamefunc_Run, gamefunc_Strafe, gamefunc_Fire, gamefunc_Open, gamefunc_Jump, gamefunc_Crouch,
            gamefunc_Look_Up, gamefunc_Look_Down, gamefunc_Map, gamefunc_View_Player,
            gamefunc_Enlarge_Screen, gamefunc_Shrink_Screen, gamefunc_Send_Message,
        };
        for (int i = 0; i < ARRAY_SSIZE(functions); ++i)
            if (*KB_ScanCodeToString(setup[6 + i]))
                keyboardKeys[functions[i]][0] = setup[6 + i];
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
