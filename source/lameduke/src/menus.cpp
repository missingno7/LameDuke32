//-------------------------------------------------------------------------
/*
Copyright (C) 2016 EDuke32 developers and contributors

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

#include "game_engine.h"
#include "menus.h"

#include "config.h"
#include "demo.h"
#include "input.h"
#include "mouse.h"
#include "osd.h"
#include "osdcmds.h"
#ifdef USE_OPENGL
# include "polymost.h"
#endif
#include "sndcards.h"
#include "view.h"

namespace lameduke
{
#include "ld_savegame.h"

extern player_struct ps[];
extern user_defs ud;
extern short myconnectindex, screenpeek;
extern int32_t totalclock, current_menu;
extern uint32_t syncbits[];
extern short menu_x, menu_y, menu_drag, menu_mouse, menu_zoom;
extern uint32_t syncbits[];
extern const char *userMapFile;
extern char score_names[12][33];
extern int32_t high_scores[12];

static constexpr int MENU_MARGIN_CENTER = 160;
static constexpr int SELECTDIR = 614;
static const char *const NoTitle = nullptr;
static const char *const MenuCustom = "Custom";
static char tempbuf[BMAX_PATH];

static vec2_t m_mousepos, m_prevmousepos, m_mousedownpos;
static int32_t m_mousecaught;
int32_t m_mouselastactivity = -M_MOUSETIMEOUT;
int32_t m_mousewake_watchpoint, m_menuchange_watchpoint;
static uint32_t menuStart, menuClock;
static int32_t menuShade;
static int32_t menuWheel;
static bool menuKeyboardUsed;
static int scoreSelection;
static bool menuMouse, mousePressed, mouseReturn, clickPending, pagePending;

static MenuFont_t MF_Redfont = { { 5<<16, 16<<16 }, {}, 65536, 8<<16, 0, 0, 65536, 65536, 0, 0, 4, 12, 0, 0, 0, 0, 0, 0, 0 };
// The tallest original small glyph extends eleven pixels below the row top.
static MenuFont_t MF_Minifont = { { 2<<16, 11<<16 }, {}, 65536, 8<<16, 0, 32768, 32768, 65536, 0, 0, 4, 12, 0, 0, 0, 0, 0, 0, 0 };

static MenuEntryFormat_t MEF_Main = { 0, 0, -(212<<16) };
static MenuEntryFormat_t MEF_Link = { 4<<16, 0, -(270<<16) };
static MenuEntryFormat_t MEF_Option = { 6<<16, 0, 146<<16 };
static MenuEntryFormat_t MEF_Keys = { 3<<16, 0, 124<<16 };
static MenuEntryFormat_t MEF_List = { 3<<16, 0, -(250<<16) };
static MenuMenuFormat_t MMF_Main = { { 100<<16, 46<<16 }, 192<<16 };
static MenuMenuFormat_t MMF_Legacy = { { 100<<16, 40<<16 }, 190<<16 };
static MenuMenuFormat_t MMF_Options = { { 80<<16, 40<<16 }, 190<<16 };
static MenuMenuFormat_t MMF_Setup = { { 27<<16, 54<<16 }, 188<<16 };
static MenuMenuFormat_t MMF_Keys = { { 27<<16, 69<<16 }, 187<<16 };
static MenuMenuFormat_t MMF_Slots = { { 151<<16, 40<<16 }, 172<<16 };
static MenuEntryFormat_t MEF_Slot = { 4<<16, 0, -(150<<16) };
static MenuMenuFormat_t MMF_FileSelectLeft = { { 40<<16, 69<<16 }, 188<<16 };
static MenuMenuFormat_t MMF_FileSelectRight = { { 164<<16, 69<<16 }, 188<<16 };
static MenuMenuFormat_t MMF_List = { { 38<<16, 52<<16 }, 184<<16 };

#define MAKE_MENUENTRY(...) { __VA_ARGS__, 0, 0, 0, }
#define MAKE_MENULINK(Name, Title, Font, Format, Target) \
    static MenuLink_t MEO_##Name = { Target, MA_None }; \
    static MenuEntry_t ME_##Name = MAKE_MENUENTRY(Title, &Font, &Format, &MEO_##Name, Link)
#define MAKE_MENUOPTION(Name, Title, Set, Data) \
    static MenuOption_t MEO_##Name = { &MF_Minifont, &Set, Data, 0 }; \
    static MenuEntry_t ME_##Name = MAKE_MENUENTRY(Title, &MF_Minifont, &MEF_Option, &MEO_##Name, Option)
#define MAKE_MENURANGE(Name, Title, Data, Min, Max, Steps, Type, Flags) \
    static Menu##Type##_t MEO_##Name = { Data, &MF_Minifont, Min, Max, 0, Steps, Flags }; \
    static MenuEntry_t ME_##Name = MAKE_MENUENTRY(Title, &MF_Minifont, &MEF_Option, &MEO_##Name, Type)
#define MAKE_MENUOPTIONSET(Names, Values, Count, Flags) \
    { Names, Values, &MMF_List, &MEF_List, &MF_Minifont, Count, -1, 0, Flags }

MAKE_MENULINK(MAIN_NEWGAME, "Begin a New Game", MF_Redfont, MEF_Main, MENU_EPISODE);
MAKE_MENULINK(MAIN_LOAD, "Restore a Game", MF_Redfont, MEF_Main, MENU_LOAD);
MAKE_MENULINK(MAIN_HELP, "Instructions", MF_Redfont, MEF_Main, MENU_F1HELP);
MAKE_MENULINK(MAIN_OPTIONS, "Options", MF_Redfont, MEF_Main, MENU_OPTIONS);
MAKE_MENULINK(MAIN_SCORES, "High Scores", MF_Redfont, MEF_Main, MENU_SCORES);
MAKE_MENULINK(MAIN_QUIT, "Quit", MF_Redfont, MEF_Main, MENU_NULL);

MAKE_MENULINK(PAUSE_RETURN, "Return to Game", MF_Redfont, MEF_Main, MENU_CLOSE);
MAKE_MENULINK(PAUSE_HELP, "How to Play Me", MF_Redfont, MEF_Main, MENU_F1HELP);
MAKE_MENULINK(PAUSE_SAVE, "Save a Game", MF_Redfont, MEF_Main, MENU_SAVE);
MAKE_MENULINK(PAUSE_QUIT, "Quit to Main Menu", MF_Redfont, MEF_Main, MENU_NULL);

MAKE_MENULINK(EPISODE1, "Mr. Caliber", MF_Redfont, MEF_Main, MENU_SKILL);
MAKE_MENULINK(EPISODE2, "Mission Cockroach", MF_Redfont, MEF_Main, MENU_SKILL);
MAKE_MENULINK(EPISODE3, "Suck Hole", MF_Redfont, MEF_Main, MENU_SKILL);
MAKE_MENULINK(EPISODE4, "Hard Landing", MF_Redfont, MEF_Main, MENU_SKILL);
MAKE_MENULINK(EPISODE_USERMAP, "User Map", MF_Redfont, MEF_Main, MENU_USERMAP);
MAKE_MENULINK(EPISODE_BACK, "Back", MF_Redfont, MEF_Main, MENU_MAIN);

MAKE_MENULINK(SKILL1, "Easy", MF_Redfont, MEF_Main, MENU_NULL);
MAKE_MENULINK(SKILL2, "Medium", MF_Redfont, MEF_Main, MENU_NULL);
MAKE_MENULINK(SKILL3, "Hard", MF_Redfont, MEF_Main, MENU_NULL);
MAKE_MENULINK(SKILL4, "Harder", MF_Redfont, MEF_Main, MENU_NULL);
MAKE_MENULINK(SKILL_BACK, "Back", MF_Redfont, MEF_Main, MENU_EPISODE);
MAKE_MENULINK(HELP_BACK, "Back", MF_Redfont, MEF_Main, MENU_MAIN);
MAKE_MENULINK(HELP_ORDERING, "Ordering Info", MF_Redfont, MEF_Main, MENU_ORDERING);

MAKE_MENULINK(OPTIONS_VIDEO, "Video", MF_Redfont, MEF_Main, MENU_VIDEOSETUP);
MAKE_MENULINK(OPTIONS_SOUND, "Sound", MF_Redfont, MEF_Main, MENU_SOUND);
MAKE_MENULINK(OPTIONS_MOUSE, "Mouse", MF_Redfont, MEF_Main, MENU_MOUSESETUP);
MAKE_MENULINK(OPTIONS_CONTROLLER, "Controller", MF_Redfont, MEF_Main, MENU_JOYSTICKSETUP);
MAKE_MENULINK(OPTIONS_KEYS, "Keyboard Setup", MF_Redfont, MEF_Main, MENU_KEYBOARDSETUP);
MAKE_MENULINK(OPTIONS_GAME, "Game Options", MF_Redfont, MEF_Main, MENU_GAMESETUP);
MAKE_MENULINK(OPTIONS_BACK, "Back", MF_Redfont, MEF_Main, MENU_MAIN);
MAKE_MENULINK(GAME_DEMOS, "Demos", MF_Minifont, MEF_Link, MENU_DEMOS);
MAKE_MENULINK(DEMO_RECORD, "Record a New Game", MF_Minifont, MEF_Link, MENU_EPISODE);
MAKE_MENULINK(DEMO_CANCEL, "Cancel Recording", MF_Minifont, MEF_Link, MENU_NULL);
static MenuLink_t MEO_DEMO_PLAY = { MENU_NULL, MA_None };
static MenuEntry_t ME_DEMO_PLAY[8];
static char demoNames[8][12];
static MenuEntry_t *MEL_DEMOS[10];

static const char *MEOSN_OffOn[] = { "Off", "On" };
static MenuOptionSet_t MEOS_OffOn = MAKE_MENUOPTIONSET(MEOSN_OffOn, nullptr, 2, 2);
MAKE_MENUOPTION(GAME_AUTORUN, "Always Run", MEOS_OffOn, &user_defs::auto_run);
MAKE_MENUOPTION(GAME_AUTOSAVE, "Autosave", MEOS_OffOn, &cl_autosave);
MAKE_MENUOPTION(GAME_LEVELSTATS, "Level Stats", MEOS_OffOn, &hud_stats);
MAKE_MENUOPTION(GAME_MAPNAME, "Show Map Name", MEOS_OffOn, &hud_showmapname);

static char resolutionNames[MAXVALIDMODES + 1][24];
static const char *MEOSN_RESOLUTION[MAXVALIDMODES + 1];
static vec2_t resolutionValues[MAXVALIDMODES + 1];
static MenuOptionSet_t MEOS_RESOLUTION = MAKE_MENUOPTIONSET(MEOSN_RESOLUTION, nullptr, 0, 0);
static const char *MEOSN_RENDERER[] = { "Classic",
#ifdef USE_OPENGL
    "Polymost",
#endif
};
static int32_t MEOSV_RENDERER[] = { 8,
#ifdef USE_OPENGL
    32,
#endif
};
static MenuOptionSet_t MEOS_RENDERER = MAKE_MENUOPTIONSET(MEOSN_RENDERER, MEOSV_RENDERER, ARRAY_SIZE(MEOSN_RENDERER), 2);
static const char *MEOSN_VSYNC[] = { "Adaptive", "Off", "On" };
static int32_t MEOSV_VSYNC[] = { -1, 0, 1 };
static MenuOptionSet_t MEOS_VSYNC = MAKE_MENUOPTIONSET(MEOSN_VSYNC, MEOSV_VSYNC, ARRAY_SIZE(MEOSN_VSYNC), 2);
static const char *MEOSN_FRAMELIMIT[] = { "Display", "Automatic", "None", "30", "60", "90", "120", "144", "165", "240", "360" };
static int32_t MEOSV_FRAMELIMIT[] = { -2, -1, 0, 30, 60, 90, 120, 144, 165, 240, 360 };
static MenuOptionSet_t MEOS_FRAMELIMIT = MAKE_MENUOPTIONSET(MEOSN_FRAMELIMIT, MEOSV_FRAMELIMIT, ARRAY_SIZE(MEOSN_FRAMELIMIT), 0);
static const char *MEOSN_BORDERLESS[] = { "Off", "On", "At Desktop Size" };
static MenuOptionSet_t MEOS_BORDERLESS = MAKE_MENUOPTIONSET(MEOSN_BORDERLESS, nullptr, 3, 2);
static int32_t newResolution, newDepth, newFullscreen, newBorderless;
MAKE_MENUOPTION(VIDEOSETUP_RESOLUTION, "Resolution", MEOS_RESOLUTION, &newResolution);
MAKE_MENUOPTION(VIDEOSETUP_RENDERER, "Renderer", MEOS_RENDERER, &newDepth);
MAKE_MENUOPTION(VIDEOSETUP_FULLSCREEN, "Fullscreen", MEOS_OffOn, &newFullscreen);
MAKE_MENUOPTION(VIDEOSETUP_VSYNC, "VSync", MEOS_VSYNC, &vsync);
MAKE_MENUOPTION(VIDEOSETUP_FRAMELIMIT, "Frame Rate Limit", MEOS_FRAMELIMIT, &r_maxfps);
MAKE_MENUOPTION(VIDEOSETUP_BORDERLESS, "Borderless", MEOS_BORDERLESS, &newBorderless);
MAKE_MENULINK(VIDEOSETUP_APPLY, "Apply Changes", MF_Minifont, MEF_Link, MENU_NULL);
MAKE_MENULINK(VIDEOSETUP_DISPLAY, "Display Setup", MF_Minifont, MEF_Link, MENU_DISPLAY);
MAKE_MENULINK(DISPLAY_COLOR, "Color Correction", MF_Minifont, MEF_Link, MENU_COLOR);
MAKE_MENURANGE(COLOR_GAMMA, "Brightness", &g_videoGamma, MIN_GAMMA, MAX_GAMMA, 51, RangeFloat, DisplayTypePercent);
MAKE_MENURANGE(COLOR_CONTRAST, "Contrast", &g_videoContrast, MIN_CONTRAST, MAX_CONTRAST, 51, RangeFloat, DisplayTypePercent);
MAKE_MENURANGE(COLOR_SATURATION, "Saturation", &g_videoSaturation, MIN_SATURATION, MAX_SATURATION, 51, RangeFloat, DisplayTypePercent);

#ifdef USE_OPENGL
static const char *MEOSN_TEXFILTER[] = { "Nearest", "Linear", "Nearest Mipmap", "Bilinear", "Nearest Trilinear", "Trilinear" };
static const char *MEOSN_ANISOTROPY[] = { "Off", "2x", "4x", "8x", "16x" };
static int32_t MEOSV_ANISOTROPY[] = { 1, 2, 4, 8, 16 };
static MenuOptionSet_t MEOS_TEXFILTER = MAKE_MENUOPTIONSET(MEOSN_TEXFILTER, nullptr, ARRAY_SIZE(MEOSN_TEXFILTER), 0);
static MenuOptionSet_t MEOS_ANISOTROPY = MAKE_MENUOPTIONSET(MEOSN_ANISOTROPY, MEOSV_ANISOTROPY, ARRAY_SIZE(MEOSN_ANISOTROPY), 2);
static int32_t menuTexFilter, menuAnisotropy;
MAKE_MENUOPTION(DISPLAY_TEXFILTER, "Texture Filter", MEOS_TEXFILTER, &menuTexFilter);
MAKE_MENUOPTION(DISPLAY_ANISOTROPY, "Anisotropy", MEOS_ANISOTROPY, &menuAnisotropy);
#endif

static const char *MEOSN_SHOWFPS[] = { "Off", "FPS", "Range", "Timing" };
static MenuOptionSet_t MEOS_SHOWFPS = MAKE_MENUOPTIONSET(MEOSN_SHOWFPS, nullptr, 4, 2);
MAKE_MENURANGE(DISPLAY_FOV, "Field of View", &fov, 70, 120, 11, RangeInt32, DisplayTypeInteger);
MAKE_MENUOPTION(DISPLAY_FPS, "Show FPS", MEOS_SHOWFPS, &r_showfps);
MAKE_MENULINK(DISPLAY_HUD, "HUD Setup", MF_Minifont, MEF_Link, MENU_HUDSETUP);
static const char *MEOSN_STATUSBAR[] = { "Classic", "Overlay" };
static MenuOptionSet_t MEOS_STATUSBAR = MAKE_MENUOPTIONSET(MEOSN_STATUSBAR, nullptr, 2, 2);
MAKE_MENUOPTION(HUD_MODE, "Status Bar", MEOS_STATUSBAR, &hud_statusbarmode);
MAKE_MENURANGE(HUD_SCALE, "Scale", &hud_scale, 36, 100, 17, RangeInt32, DisplayTypePercent);

static const char *MEOSN_MIDI[] = { "Automatic", "OPL3", "Windows MIDI", "SoundFont" };
static int32_t MEOSV_MIDI[] = { ASS_AutoDetect, ASS_OPL3, ASS_WinMM, ASS_SF2 };
static MenuOptionSet_t MEOS_MIDI = MAKE_MENUOPTIONSET(MEOSN_MIDI, MEOSV_MIDI, ARRAY_SIZE(MEOSN_MIDI), 0);
MAKE_MENURANGE(SOUND_FXVOLUME, "Sound Volume", &gSetup.effectsVolume, 0, 255, 33, RangeInt32, DisplayTypeInteger);
MAKE_MENURANGE(SOUND_MUSICVOLUME, "Music Volume", &gSetup.musicVolume, 0, 255, 33, RangeInt32, DisplayTypeInteger);
MAKE_MENUOPTION(SOUND_MIDIDEVICE, "MIDI Device", MEOS_MIDI, &gSetup.musicDevice);
MAKE_MENUOPTION(SOUND_MUSIC, "Music", MEOS_OffOn, &gSetup.music);

static const char *MEOSN_AIM[] = { "Toggle", "Hold" };
static MenuOptionSet_t MEOS_AIM = MAKE_MENUOPTIONSET(MEOSN_AIM, nullptr, 2, 2);
MAKE_MENURANGE(MOUSESETUP_SENS, "Sensitivity", &CONTROL_MouseSensitivity, 0.f, 100.f, 41, RangeFloat, DisplayTypeNormalizedDecimal);
MAKE_MENUOPTION(MOUSESETUP_AIMING, "Mouse Aiming", MEOS_OffOn, &aimmode);
MAKE_MENUOPTION(MOUSESETUP_INVERT, "Invert Y", MEOS_OffOn, &user_defs::mouseflip);
MAKE_MENUOPTION(MOUSESETUP_AIMTYPE, "Aim Mode", MEOS_AIM, &user_defs::mouseaiming);

MAKE_MENULINK(KEYBOARDSETUP_KEYS, "Configure Keys", MF_Minifont, MEF_Link, MENU_KEYBOARDKEYS);
MAKE_MENULINK(KEYBOARDSETUP_DEFAULT, "Reset to modern defaults", MF_Minifont, MEF_Link, MENU_NULL);
MAKE_MENULINK(KEYBOARDSETUP_CLASSIC, "Reset to classic", MF_Minifont, MEF_Link, MENU_NULL);
static const char *MenuKeyNames[256];
static char MenuFunctionNames[NUMGAMEFUNCTIONS][kMaxGameFuncLen];
static MenuCustom2Col_t MEO_KEYBOARDKEYS[NUMGAMEFUNCTIONS];
static MenuEntry_t ME_KEYBOARDKEYS[NUMGAMEFUNCTIONS];
static MenuEntry_t *MEL_KEYBOARDKEYS[NUMGAMEFUNCTIONS];

MAKE_MENUOPTION(JOYSTICK_ENABLE, "Use Controller", MEOS_OffOn, &gSetup.usejoystick);
MAKE_MENULINK(JOYSTICK_EDITBUTTONS, "Button Assignment", MF_Minifont, MEF_Link, MENU_JOYSTICKBTNS);
MAKE_MENULINK(JOYSTICK_ADVANCED, "Advanced Setup", MF_Minifont, MEF_Link, MENU_JOYSTICKADV);
MAKE_MENULINK(JOYSTICK_EDITAXES, "Axis Assignment", MF_Minifont, MEF_Link, MENU_JOYSTICKAXES);
MAKE_MENULINK(JOYSTICK_DEFAULTS, "Reset to Defaults", MF_Minifont, MEF_Link, MENU_NULL);

static const char *MEOSN_FUNCTION[NUMGAMEFUNCTIONS + 1] = { "None" };
static int32_t MEOSV_FUNCTION[NUMGAMEFUNCTIONS + 1] = { -1 };
static MenuOptionSet_t MEOS_FUNCTION = MAKE_MENUOPTIONSET(MEOSN_FUNCTION, MEOSV_FUNCTION, ARRAY_SIZE(MEOSN_FUNCTION), 0);
MAKE_MENUOPTION(MOUSE_WHEELUP, "Wheel Up", MEOS_FUNCTION, &MouseFunctions[4][0]);
MAKE_MENUOPTION(MOUSE_WHEELDOWN, "Wheel Down", MEOS_FUNCTION, &MouseFunctions[5][0]);
static const char *MEOSN_ANALOG[] = { "None", "Turn", "Strafe", "Look", "Move" };
static int32_t MEOSV_ANALOG[] = { -1, analog_turning, analog_strafing, analog_lookingupanddown, analog_moving };
static MenuOptionSet_t MEOS_ANALOG = MAKE_MENUOPTIONSET(MEOSN_ANALOG, MEOSV_ANALOG, ARRAY_SIZE(MEOSN_ANALOG), 0);
static constexpr int maxJoyMenuButtons = MAXJOYBUTTONSANDHATS + 2;
static MenuOption_t MEO_JOYSTICKBTNS[maxJoyMenuButtons];
static MenuEntry_t ME_JOYSTICKBTNS[maxJoyMenuButtons];
static MenuEntry_t *MEL_JOYSTICKBTNS[maxJoyMenuButtons];
static char MenuJoystickNames[maxJoyMenuButtons][40];
static MenuLink_t MEO_JOYSTICKAXES = { MENU_JOYSTICKAXIS, MA_None };
static MenuEntry_t ME_JOYSTICKAXES[MAXJOYAXES];
static MenuEntry_t *MEL_JOYSTICKAXES[MAXJOYAXES];
static char MenuJoystickAxes[MAXJOYAXES][40];
static int joyButtons, joyAxis;
MAKE_MENUOPTION(JOYSTICKAXIS_ANALOG, "Analog Function", MEOS_ANALOG, nullptr);
MAKE_MENUOPTION(JOYSTICKAXIS_NEGATIVE, "Digital Negative", MEOS_FUNCTION, nullptr);
MAKE_MENUOPTION(JOYSTICKAXIS_POSITIVE, "Digital Positive", MEOS_FUNCTION, nullptr);
MAKE_MENUOPTION(JOYSTICKAXIS_INVERT, "Invert Axis", MEOS_OffOn, nullptr);
MAKE_MENURANGE(JOYSTICKAXIS_SCALE, "Sensitivity", nullptr, 0, 262144, 33, RangeInt32, 0);
MAKE_MENURANGE(JOYSTICKAXIS_DEAD, "Dead Zone", nullptr, 0, 9999, 21, RangeInt32, DisplayTypePercent);
MAKE_MENURANGE(JOYSTICKAXIS_SATURATE, "Saturation", nullptr, 1, 10000, 21, RangeInt32, DisplayTypePercent);

static MenuLink_t MEO_LOAD = { MENU_NULL, MA_None };
static MenuLink_t MEO_SAVE = { MENU_NULL, MA_None };
static MenuEntry_t ME_LOAD[LD_SAVEGAME_SLOTS], ME_SAVE[LD_SAVEGAME_MANUAL_SLOTS];
static MenuEntry_t *MEL_LOAD[LD_SAVEGAME_SLOTS + 1], *MEL_SAVE[LD_SAVEGAME_MANUAL_SLOTS + 1];
MAKE_MENULINK(SLOTS_BACK, "Back", MF_Minifont, MEF_Slot, MENU_MAIN);
static char slotNames[LD_SAVEGAME_SLOTS][56], slotError[120];
static uint8_t slotThumbnails[LD_SAVEGAME_SLOTS][LD_SAVE_THUMB_BYTES];
static bool slotHasThumbnail[LD_SAVEGAME_SLOTS];
static uint8_t saveThumbnail[LD_SAVE_THUMB_BYTES];
static bool hasSaveThumbnail;
static const uint8_t *displayedThumbnail;
static int pendingSave;

static MenuEntry_t *MEL_MAIN[] = { &ME_MAIN_NEWGAME, &ME_MAIN_LOAD, &ME_MAIN_HELP, &ME_MAIN_OPTIONS, &ME_MAIN_SCORES, &ME_MAIN_QUIT };
static MenuEntry_t *MEL_MAIN_INGAME[] = { &ME_PAUSE_RETURN, &ME_PAUSE_HELP, &ME_PAUSE_SAVE, &ME_MAIN_LOAD, &ME_MAIN_OPTIONS, &ME_PAUSE_QUIT };
static MenuEntry_t *MEL_EPISODE[] = { &ME_EPISODE1, &ME_EPISODE2, &ME_EPISODE3, &ME_EPISODE4, &ME_EPISODE_BACK, &ME_EPISODE_USERMAP };
static MenuEntry_t *MEL_SKILL[] = { &ME_SKILL1, &ME_SKILL2, &ME_SKILL3, &ME_SKILL4, &ME_SKILL_BACK };
static MenuEntry_t *MEL_HELP[] = { &ME_HELP_BACK, &ME_HELP_ORDERING };
static MenuEntry_t *MEL_OPTIONS[] = { &ME_OPTIONS_VIDEO, &ME_OPTIONS_SOUND, &ME_OPTIONS_MOUSE, &ME_OPTIONS_CONTROLLER,
                                    &ME_OPTIONS_KEYS, &ME_OPTIONS_GAME, &ME_OPTIONS_BACK };
static MenuEntry_t *MEL_GAMESETUP[] = { &ME_GAME_AUTORUN, &ME_GAME_AUTOSAVE, &ME_GAME_LEVELSTATS,
                                      &ME_GAME_MAPNAME, &ME_GAME_DEMOS };
static MenuEntry_t *MEL_VIDEOSETUP[] = { &ME_VIDEOSETUP_RESOLUTION, &ME_VIDEOSETUP_RENDERER, &ME_VIDEOSETUP_FULLSCREEN,
                                       &ME_VIDEOSETUP_VSYNC, &ME_VIDEOSETUP_FRAMELIMIT, &ME_VIDEOSETUP_BORDERLESS,
                                       &ME_VIDEOSETUP_APPLY, &ME_VIDEOSETUP_DISPLAY };
static MenuEntry_t *MEL_DISPLAY[] = { &ME_DISPLAY_COLOR,
#ifdef USE_OPENGL
                                     &ME_DISPLAY_TEXFILTER, &ME_DISPLAY_ANISOTROPY,
#endif
                                     &ME_DISPLAY_FOV, &ME_DISPLAY_FPS, &ME_DISPLAY_HUD };
static MenuEntry_t *MEL_COLOR[] = { &ME_COLOR_GAMMA, &ME_COLOR_CONTRAST, &ME_COLOR_SATURATION };
static MenuEntry_t *MEL_HUD[] = { &ME_HUD_MODE, &ME_HUD_SCALE };
static MenuEntry_t *MEL_SOUND[] = { &ME_SOUND_FXVOLUME, &ME_SOUND_MUSICVOLUME, &ME_SOUND_MIDIDEVICE, &ME_SOUND_MUSIC };
static MenuEntry_t *MEL_MOUSESETUP[] = { &ME_MOUSESETUP_SENS, &ME_MOUSESETUP_AIMING, &ME_MOUSESETUP_INVERT,
                                       &ME_MOUSESETUP_AIMTYPE, &ME_MOUSE_WHEELUP, &ME_MOUSE_WHEELDOWN };
static MenuEntry_t *MEL_KEYBOARDSETUP[] = { &ME_KEYBOARDSETUP_KEYS, &ME_KEYBOARDSETUP_DEFAULT, &ME_KEYBOARDSETUP_CLASSIC };
static MenuEntry_t *MEL_JOYSTICKSETUP[] = { &ME_JOYSTICK_ENABLE, &ME_JOYSTICK_EDITBUTTONS, &ME_JOYSTICK_ADVANCED };
static MenuEntry_t *MEL_JOYSTICKADV[] = { &ME_JOYSTICK_EDITAXES, &ME_JOYSTICK_DEFAULTS };
static MenuEntry_t *MEL_JOYSTICKAXIS[] = { &ME_JOYSTICKAXIS_ANALOG, &ME_JOYSTICKAXIS_NEGATIVE, &ME_JOYSTICKAXIS_POSITIVE, &ME_JOYSTICKAXIS_INVERT, &ME_JOYSTICKAXIS_SCALE, &ME_JOYSTICKAXIS_DEAD, &ME_JOYSTICKAXIS_SATURATE };

#define MAKE_MENUMENU(Title, Format, Entries, Selection) \
    { Title, &Format, Entries, ARRAY_SIZE(Entries), Selection, 0, 0 }
static MenuMenu_t M_MAIN = MAKE_MENUMENU(NoTitle, MMF_Main, MEL_MAIN, 3);
static MenuMenu_t M_MAIN_INGAME = MAKE_MENUMENU(NoTitle, MMF_Legacy, MEL_MAIN_INGAME, 3);
static MenuMenu_t M_EPISODE = MAKE_MENUMENU(NoTitle, MMF_Legacy, MEL_EPISODE, 3);
static MenuMenu_t M_SKILL = MAKE_MENUMENU(NoTitle, MMF_Legacy, MEL_SKILL, 3);
static MenuMenu_t M_DEMOS = MAKE_MENUMENU("Demos", MMF_Setup, MEL_DEMOS, 0);
static MenuMenu_t M_F1HELP = MAKE_MENUMENU(NoTitle, MMF_Legacy, MEL_HELP, 0);
static MenuMenu_t M_OPTIONS = MAKE_MENUMENU(NoTitle, MMF_Options, MEL_OPTIONS, 3);
static MenuMenu_t M_GAMESETUP = MAKE_MENUMENU("Game Options", MMF_Setup, MEL_GAMESETUP, 0);
static MenuMenu_t M_VIDEOSETUP = MAKE_MENUMENU("Video Setup", MMF_Setup, MEL_VIDEOSETUP, 0);
static MenuMenu_t M_DISPLAY = MAKE_MENUMENU("Display Setup", MMF_Setup, MEL_DISPLAY, 0);
static MenuMenu_t M_COLOR = MAKE_MENUMENU("Color Correction", MMF_Setup, MEL_COLOR, 0);
static MenuMenu_t M_HUD = MAKE_MENUMENU("HUD Setup", MMF_Setup, MEL_HUD, 0);
static MenuMenu_t M_SOUND = MAKE_MENUMENU("Sound Setup", MMF_Setup, MEL_SOUND, 0);
static MenuMenu_t M_MOUSESETUP = MAKE_MENUMENU("Mouse Setup", MMF_Setup, MEL_MOUSESETUP, 0);
static MenuMenu_t M_KEYBOARDSETUP = MAKE_MENUMENU("Keyboard Setup", MMF_Setup, MEL_KEYBOARDSETUP, 0);
static MenuMenu_t M_KEYBOARDKEYS = MAKE_MENUMENU("Configure Keys", MMF_Keys, MEL_KEYBOARDKEYS, 0);
static MenuMenu_t M_JOYSTICKSETUP = MAKE_MENUMENU("Controller Setup", MMF_Setup, MEL_JOYSTICKSETUP, 0);
static MenuMenu_t M_JOYSTICKADV = MAKE_MENUMENU("Advanced Controller Setup", MMF_Setup, MEL_JOYSTICKADV, 0);
static MenuMenu_t M_JOYSTICKBTNS = MAKE_MENUMENU("Button Assignment", MMF_Setup, MEL_JOYSTICKBTNS, 0);
static MenuMenu_t M_JOYSTICKAXES = MAKE_MENUMENU("Axis Assignment", MMF_Setup, MEL_JOYSTICKAXES, 0);
static MenuMenu_t M_JOYSTICKAXIS = MAKE_MENUMENU("Axis Setup", MMF_Setup, MEL_JOYSTICKAXIS, 0);
static MenuMenu_t M_LOAD = MAKE_MENUMENU(NoTitle, MMF_Slots, MEL_LOAD, 3);
static MenuMenu_t M_SAVE = MAKE_MENUMENU(NoTitle, MMF_Slots, MEL_SAVE, 3);
static MenuPanel_t M_ORDERING = { NoTitle, MENU_F1HELP, MA_Return, MENU_F1HELP, MA_Return };
static MenuPanel_t M_SCORES = { NoTitle, MENU_NULL, MA_None, MENU_NULL, MA_None };
static MenuVerify_t M_SAVEVERIFY = { { 160<<16, 124<<16 }, MENU_NULL, MA_None };

#define MAKE_MENUFILESELECT(a, dir, b, c) { a, { &MMF_FileSelectLeft, &MMF_FileSelectRight }, { &MF_Minifont, &MF_Minifont }, dir, b, c, { NULL, NULL }, { 0, 0 }, { 3<<16, 3<<16 }, FNLIST_INITIALIZER, 0 }
static char boardfilename[BMAX_PATH], activeMap[BMAX_PATH];
static MenuFileSelect_t M_USERMAP = MAKE_MENUFILESELECT("Select a User Map", "./", "*.map", boardfilename);
static bool userMapSelected;

static Menu_t Menus[] = {
    { &M_MAIN, MENU_MAIN, MENU_CLOSE, MA_None, Menu },
    { &M_MAIN_INGAME, MENU_MAIN_INGAME, MENU_CLOSE, MA_None, Menu },
    { &M_EPISODE, MENU_EPISODE, MENU_MAIN, MA_Return, Menu },
    { &M_USERMAP, MENU_USERMAP, MENU_EPISODE, MA_Return, FileSelect },
    { &M_SKILL, MENU_SKILL, MENU_EPISODE, MA_Return, Menu },
    { &M_DEMOS, MENU_DEMOS, MENU_GAMESETUP, MA_Return, Menu },
    { &M_OPTIONS, MENU_OPTIONS, MENU_MAIN, MA_Return, Menu },
    { &M_VIDEOSETUP, MENU_VIDEOSETUP, MENU_OPTIONS, MA_Return, Menu },
    { &M_KEYBOARDSETUP, MENU_KEYBOARDSETUP, MENU_OPTIONS, MA_Return, Menu },
    { &M_MOUSESETUP, MENU_MOUSESETUP, MENU_OPTIONS, MA_Return, Menu },
    { &M_JOYSTICKSETUP, MENU_JOYSTICKSETUP, MENU_OPTIONS, MA_Return, Menu },
    { &M_JOYSTICKBTNS, MENU_JOYSTICKBTNS, MENU_JOYSTICKSETUP, MA_Return, Menu },
    { &M_JOYSTICKAXES, MENU_JOYSTICKAXES, MENU_JOYSTICKADV, MA_Return, Menu },
    { &M_KEYBOARDKEYS, MENU_KEYBOARDKEYS, MENU_KEYBOARDSETUP, MA_Return, Menu },
    { &M_JOYSTICKADV, MENU_JOYSTICKADV, MENU_JOYSTICKSETUP, MA_Return, Menu },
    { &M_JOYSTICKAXIS, MENU_JOYSTICKAXIS, MENU_JOYSTICKAXES, MA_Return, Menu },
    { &M_DISPLAY, MENU_DISPLAY, MENU_VIDEOSETUP, MA_Return, Menu },
    { &M_COLOR, MENU_COLOR, MENU_DISPLAY, MA_Return, Menu },
    { &M_GAMESETUP, MENU_GAMESETUP, MENU_OPTIONS, MA_Return, Menu },
    { &M_HUD, MENU_HUDSETUP, MENU_DISPLAY, MA_Return, Menu },
    { &M_LOAD, MENU_LOAD, MENU_MAIN, MA_Return, Menu },
    { &M_SAVE, MENU_SAVE, MENU_MAIN, MA_Return, Menu },
    { &M_F1HELP, MENU_F1HELP, MENU_MAIN, MA_Return, Menu },
    { &M_ORDERING, MENU_ORDERING, MENU_F1HELP, MA_Return, Panel },
    { &M_SCORES, MENU_SCORES, MENU_MAIN, MA_Return, Panel },
    { &M_SOUND, MENU_SOUND, MENU_OPTIONS, MA_Return, Menu },
    { &M_SAVEVERIFY, MENU_SAVEVERIFY, MENU_SAVE, MA_Return, Verify },
};
static CONSTEXPR const uint16_t numMenus = ARRAY_SIZE(Menus);
Menu_t *m_currentMenu = &Menus[0];
static Menu_t *m_previousMenu = &Menus[0];
MenuID_t g_currentMenu;
static MenuID_t g_previousMenu;

static int32_t M_RunMenu_Menu(Menu_t *cm, MenuMenu_t *menu, vec2_t origin, bool actually_draw = true);
static void Menu_FileSelectInit(MenuFileSelect_t *object);
static void Menu_GetFmt(const MenuFont_t *font, uint8_t status, int32_t *s);
static void Menu_DrawTopBarCaption(const char *caption, vec2_t origin);
static void Menu_PreDraw(MenuID_t cm, MenuEntry_t *entry, vec2_t origin);
static bool Menu_RunInput_MouseReturn();
static constexpr int legacyMenu(MenuID_t id)
{
    switch (id)
    {
        case MENU_MAIN: return 0;
        case MENU_MAIN_INGAME: return 100;
        case MENU_EPISODE: return 1;
        case MENU_SKILL: return 2;
        case MENU_LOAD: return 10;
        case MENU_F1HELP: return 20;
        case MENU_OPTIONS: return 30;
        case MENU_ORDERING: return 40;
        case MENU_SAVE: return 50;
        case MENU_SCORES: return 60;
        default: return 127;
    }
}

static MenuEntry_t *Menu_AdjustForCurrentEntryAssignment(MenuMenu_t *menu)
{
    MenuEntry_t *currentry = menu->entrylist[menu->currentEntry];

    if (currentry->ybottom - menu->scrollPos > klabs(menu->format->bottomcutoff))
        menu->scrollPos = currentry->ybottom - klabs(menu->format->bottomcutoff);
    else if (currentry->ytop - menu->scrollPos < menu->format->pos.y)
        menu->scrollPos = currentry->ytop - menu->format->pos.y;

    return currentry;
}

static MenuEntry_t *Menu_AdjustForCurrentEntryAssignmentBlind(MenuMenu_t *menu)
{
    M_RunMenu_Menu(nullptr, menu, { 0, 0 }, false);
    return Menu_AdjustForCurrentEntryAssignment(menu);
}

static void Menu_ReadSaveGameHeaders()
{
    displayedThumbnail = nullptr;
    for (unsigned i = 0; i < LD_SAVEGAME_SLOTS; ++i)
    {
        char slot[12];
        if (i < LD_SAVEGAME_MANUAL_SLOTS)
            Bsnprintf(slot, sizeof(slot), "%u", i);
        else
            Bstrcpy(slot, i == LD_SAVEGAME_QUICK ? "Quick" : "Auto");
        ld_savegame_metadata info{};
        switch (ld_savegame_slot_metadata(i, &info, slotThumbnails[i]))
        {
            case LD_SLOT_VALID:
                Bsnprintf(slotNames[i], sizeof(slotNames[i]), "%s  E%u L%u  %.10s",
                          slot, info.episode + 1, info.level + 1, info.time);
                break;
            case LD_SLOT_INVALID:
                Bsnprintf(slotNames[i], sizeof(slotNames[i]), "%s  Unreadable", slot);
                break;
            case LD_SLOT_EMPTY:
                Bsnprintf(slotNames[i], sizeof(slotNames[i]), "%s  Empty", slot);
                break;
        }
        slotHasThumbnail[i] = info.hasThumbnail;
    }
}

static void Menu_PopulateVideoModes()
{
    videoGetModes();
    int count = 0;
    for (int i = 0; i < validmodecnt; ++i)
    {
        vec2_t const mode = { validmode[i].xdim, validmode[i].ydim };
        int j = 0;
        while (j < count && (resolutionValues[j].x != mode.x || resolutionValues[j].y != mode.y))
            ++j;
        if (j == count)
            resolutionValues[count++] = mode;
    }

    newResolution = 0;
    while (newResolution < count &&
           (resolutionValues[newResolution].x != xres || resolutionValues[newResolution].y != yres))
        ++newResolution;
    if (newResolution == count)
        resolutionValues[count++] = { xres, yres };

    for (int i = 0; i < count; ++i)
    {
        Bsnprintf(resolutionNames[i], sizeof(resolutionNames[i]), "%d x %d", resolutionValues[i].x, resolutionValues[i].y);
        MEOSN_RESOLUTION[i] = resolutionNames[i];
    }
    MEOS_RESOLUTION.numOptions = count;
    newDepth = bpp > 8 ? 32 : 8;
    newFullscreen = fullscreen != 0;
    newBorderless = r_borderless;
}

#ifdef USE_OPENGL
static void Menu_UpdateTextureOptions()
{
    bool const polymost = videoGetRenderMode() == REND_POLYMOST;
    menuTexFilter = gltexfiltermode;
    menuAnisotropy = glanisotropy;
    ME_DISPLAY_TEXFILTER.flags = polymost ? 0 : MEF_Disabled;
    ME_DISPLAY_ANISOTROPY.flags = polymost && !polymost_useindexedtextures() && glinfo.maxanisotropy >= 2.f
        ? 0 : MEF_Disabled;
    MEOS_ANISOTROPY.numOptions = 1;
    while (MEOS_ANISOTROPY.numOptions < ARRAY_SSIZE(MEOSV_ANISOTROPY) &&
           MEOSV_ANISOTROPY[MEOS_ANISOTROPY.numOptions] <= glinfo.maxanisotropy)
        ++MEOS_ANISOTROPY.numOptions;
}
#endif

static void Menu_PopulateJoystick()
{
    int const buttons = min(int(joystick.numButtons), MAXJOYBUTTONS);
    joyButtons = min(buttons + 4 * int(joystick.numHats), MAXJOYBUTTONSANDHATS);
    int const buttonEntries = max(1, joyButtons + 2 * int(joystick.isGameController));
    for (int i = 0; i < buttonEntries; ++i)
    {
        int32_t *binding = nullptr;
        if (i < joyButtons)
        {
            binding = &JoystickFunctions[i][0];
            if (i < buttons)
                Bstrncpyz(MenuJoystickNames[i], joyGetName(1, i), sizeof(MenuJoystickNames[i]));
            else
                Bsnprintf(MenuJoystickNames[i], sizeof(MenuJoystickNames[i]), "Hat Direction %d", i - buttons + 1);
        }
        else if (joystick.isGameController)
        {
            int const axis = i - joyButtons + 4;
            binding = &JoystickDigitalFunctions[axis][1];
            Bstrncpyz(MenuJoystickNames[i], joyGetName(0, axis), sizeof(MenuJoystickNames[i]));
        }
        else
            Bstrcpy(MenuJoystickNames[i], "No controller detected");

        MEO_JOYSTICKBTNS[i] = { &MF_Minifont, &MEOS_FUNCTION, binding, 0 };
        ME_JOYSTICKBTNS[i] = MAKE_MENUENTRY(MenuJoystickNames[i], &MF_Minifont, &MEF_Option, &MEO_JOYSTICKBTNS[i], binding ? Option : Dummy);
        MEL_JOYSTICKBTNS[i] = &ME_JOYSTICKBTNS[i];
    }
    M_JOYSTICKBTNS.numEntries = buttonEntries;
    M_JOYSTICKBTNS.currentEntry = min(M_JOYSTICKBTNS.currentEntry, buttonEntries - 1);

    int const axes = min(int(joystick.numAxes), MAXJOYAXES);
    for (int i = 0; i < max(1, axes); ++i)
    {
        if (axes)
            Bstrncpyz(MenuJoystickAxes[i], joyGetName(0, i), sizeof(MenuJoystickAxes[i]));
        else
            Bstrcpy(MenuJoystickAxes[i], "No controller detected");
        ME_JOYSTICKAXES[i] = MAKE_MENUENTRY(MenuJoystickAxes[i], &MF_Minifont, &MEF_Link, &MEO_JOYSTICKAXES, axes ? Link : Dummy);
        MEL_JOYSTICKAXES[i] = &ME_JOYSTICKAXES[i];
    }
    M_JOYSTICKAXES.numEntries = max(1, axes);
    M_JOYSTICKAXES.currentEntry = min(M_JOYSTICKAXES.currentEntry, M_JOYSTICKAXES.numEntries - 1);
}

static void Menu_PrepareAxis()
{
    joyAxis = M_JOYSTICKAXES.currentEntry;
    M_JOYSTICKAXIS.title = MenuJoystickAxes[joyAxis];
    MEO_JOYSTICKAXIS_ANALOG.data = &JoystickAnalogueAxes[joyAxis];
    MEO_JOYSTICKAXIS_NEGATIVE.data = &JoystickDigitalFunctions[joyAxis][0];
    MEO_JOYSTICKAXIS_POSITIVE.data = &JoystickDigitalFunctions[joyAxis][1];
    MEO_JOYSTICKAXIS_INVERT.data = &JoystickAnalogueInvert[joyAxis];
    MEO_JOYSTICKAXIS_SCALE.variable = &JoystickAnalogueScale[joyAxis];
    MEO_JOYSTICKAXIS_DEAD.variable = &JoystickAnalogueDead[joyAxis];
    MEO_JOYSTICKAXIS_DEAD.onehundredpercent = 10000;
    MEO_JOYSTICKAXIS_SATURATE.variable = &JoystickAnalogueSaturate[joyAxis];
}

void Menu_Init()
{
    for (unsigned i = 0; i < ARRAY_SIZE(MenuKeyNames); ++i)
    {
        auto const *name = KB_ScanCodeToString(i);
        MenuKeyNames[i] = name && *name ? name : "None";
    }
    for (int i = 0; i < NUMGAMEFUNCTIONS; ++i)
    {
        Bstrncpyz(MenuFunctionNames[i], gamefunctions[i], sizeof(MenuFunctionNames[i]));
        for (auto *p = MenuFunctionNames[i]; *p; ++p)
            if (*p == '_')
                *p = ' ';
        MEO_KEYBOARDKEYS[i] = { { &KeyboardKeys[i][0], &KeyboardKeys[i][1] }, MenuKeyNames,
                               &MF_Minifont, ARRAY_SIZE(MenuKeyNames), 66<<16, 0 };
        ME_KEYBOARDKEYS[i] = MAKE_MENUENTRY(MenuFunctionNames[i], &MF_Minifont, &MEF_Keys, &MEO_KEYBOARDKEYS[i], Custom2Col);
        MEL_KEYBOARDKEYS[i] = &ME_KEYBOARDKEYS[i];
        MEOSN_FUNCTION[i + 1] = MenuFunctionNames[i];
        MEOSV_FUNCTION[i + 1] = i;
    }
    for (int i = 0; i < LD_SAVEGAME_SLOTS; ++i)
    {
        ME_LOAD[i] = MAKE_MENUENTRY(slotNames[i], &MF_Minifont, &MEF_Slot, &MEO_LOAD, Link);
        MEL_LOAD[i] = &ME_LOAD[i];
    }
    for (int i = 0; i < LD_SAVEGAME_MANUAL_SLOTS; ++i)
    {
        ME_SAVE[i] = MAKE_MENUENTRY(slotNames[i], &MF_Minifont, &MEF_Slot, &MEO_SAVE, Link);
        MEL_SAVE[i] = &ME_SAVE[i];
    }
    MEL_LOAD[LD_SAVEGAME_SLOTS] = MEL_SAVE[LD_SAVEGAME_MANUAL_SLOTS] = &ME_SLOTS_BACK;
    MEL_DEMOS[0] = &ME_DEMO_RECORD;
    MEL_DEMOS[1] = &ME_DEMO_CANCEL;
    for (int i = 0; i < ARRAY_SSIZE(ME_DEMO_PLAY); ++i)
    {
        Bsnprintf(demoNames[i], sizeof(demoNames[i]), "Demo %d", i);
        ME_DEMO_PLAY[i] = MAKE_MENUENTRY(demoNames[i], &MF_Minifont, &MEF_Link, &MEO_DEMO_PLAY, Link);
        MEL_DEMOS[i + 2] = &ME_DEMO_PLAY[i];
    }
}

static void Menu_AboutToStartDisplaying(Menu_t *m)
{
    current_menu = legacyMenu(m->menuID) | 128;
    menuStart = menuClock;
    switch (m->menuID)
    {
        case MENU_MAIN:
        case MENU_MAIN_INGAME:
            slotError[0] = 0;
            break;
        case MENU_EPISODE:
            userMapSelected = false;
            break;
        case MENU_USERMAP:
            Menu_FileSelectInit(&M_USERMAP);
            break;
        case MENU_VIDEOSETUP:
            Menu_PopulateVideoModes();
            break;
        case MENU_GAMESETUP:
            ME_GAME_DEMOS.flags = (ps[myconnectindex].gm & MODE_GAME) ? MEF_Hidden : 0;
            if (MEL_GAMESETUP[M_GAMESETUP.currentEntry] == &ME_GAME_DEMOS && (ME_GAME_DEMOS.flags & MEF_Hidden))
                M_GAMESETUP.currentEntry = 0;
            break;
#ifdef USE_OPENGL
        case MENU_DISPLAY:
            Menu_UpdateTextureOptions();
            break;
#endif
        case MENU_SCORES:
            scoreSelection = 0;
            break;
        case MENU_JOYSTICKSETUP:
        case MENU_JOYSTICKBTNS:
        case MENU_JOYSTICKAXES:
            Menu_PopulateJoystick();
            break;
        case MENU_JOYSTICKAXIS:
            Menu_PrepareAxis();
            break;
        case MENU_SAVE:
            hasSaveThumbnail = (ps[myconnectindex].gm & MODE_GAME) && ld_view_capture_thumbnail(saveThumbnail);
            fallthrough__;
        case MENU_LOAD:
            Menu_ReadSaveGameHeaders();
            break;
    }
    if (m->type == Menu)
        Menu_AdjustForCurrentEntryAssignmentBlind(static_cast<MenuMenu_t *>(m->object));
}

void Menu_AnimateChange(int32_t cm, MenuAnimationType_t)
{
    // LameDuke animates the page logo instead of sliding menus.
    Menu_Change(cm);
}

static void Menu_FileSelect(int32_t input)
{
    if (!input)
        return;

    userMapSelected = true;
    ps[0].volume = 0;
    Menu_AnimateChange(MENU_SKILL, MA_Advance);
}

static void Menu_SaveSlot(int slot)
{
    if (ld_savegame_write_preview(slot, hasSaveThumbnail ? saveThumbnail : nullptr))
        current_menu = 0;
    else
        Bstrncpyz(slotError, ld_savegame_error(), sizeof(slotError));
}

static void Menu_Verify(int32_t input)
{
    if (input)
    {
        Menu_SaveSlot(pendingSave);
        if (*ld_savegame_error())
            Menu_Change(MENU_SAVE);
    }
}

static void Menu_EntryLinkActivate(MenuEntry_t *entry)
{
    slotError[0] = 0;
    switch (g_currentMenu)
    {
        case MENU_MAIN:
            if (entry == &ME_MAIN_QUIT)
                ps[myconnectindex].gm = MODE_END;
            break;
        case MENU_MAIN_INGAME:
            if (entry == &ME_PAUSE_QUIT)
            {
                Menu_Close(myconnectindex);
                userMapFile = nullptr;
                ps[myconnectindex].gm = MODE_DEMO;
            }
            break;
        case MENU_EPISODE:
            if (static_cast<MenuLink_t *>(entry->entry)->linkID == MENU_SKILL)
            {
                ps[0].volume = M_EPISODE.currentEntry;
                M_SKILL.currentEntry = 3;
            }
            break;
        case MENU_DEMOS:
            if (entry == &ME_DEMO_RECORD)
                OSD_Dispatch("recorddemo");
            else if (entry == &ME_DEMO_CANCEL)
                OSD_Dispatch("stopdemo");
            else
            {
                ld_game_play_demo(int(entry - ME_DEMO_PLAY));
                Menu_Close(myconnectindex);
            }
            break;
        case MENU_SKILL:
            if (M_SKILL.currentEntry < 4)
            {
                if (userMapSelected)
                {
                    // The file selector uses a leading slash for the VFS
                    // root. ld_read_path takes paths relative to that root.
                    const char *const relative = boardfilename + (boardfilename[0] == '/');
                    auto const path = ld_read_path(relative);
                    Bstrncpyz(activeMap, path ? path : relative, sizeof(activeMap));
                    userMapFile = activeMap;
                }
                else
                    userMapFile = nullptr;
                mouseLockToWindow(1);
                ld_game_start_from_menu(M_SKILL.currentEntry);
            }
            break;
        case MENU_LOAD:
            if (M_LOAD.currentEntry < LD_SAVEGAME_SLOTS)
            {
                ld_demo_end_level();
                loadplayer(M_LOAD.currentEntry);
                if (!*ld_savegame_error())
                    Menu_Close(myconnectindex);
                else
                    Bstrncpyz(slotError, ld_savegame_error(), sizeof(slotError));
            }
            break;
        case MENU_SAVE:
            if (M_SAVE.currentEntry < LD_SAVEGAME_MANUAL_SLOTS)
            {
                pendingSave = M_SAVE.currentEntry;
                ld_savegame_metadata info{};
                if (ld_savegame_slot_metadata(pendingSave, &info) == LD_SLOT_EMPTY)
                    Menu_SaveSlot(pendingSave);
                else
                    Menu_Change(MENU_SAVEVERIFY);
            }
            break;
        case MENU_VIDEOSETUP:
            if (entry == &ME_VIDEOSETUP_APPLY)
            {
                auto const mode = resolutionValues[newResolution];
                int const previousBorderless = r_borderless;
                if (r_borderless != newBorderless)
                    videoResetMode();
                r_borderless = newBorderless;
                if (!frontendSetVideoMode(mode.x, mode.y, newDepth, newFullscreen))
                {
                    r_borderless = previousBorderless;
                    videoResetMode();
                    frontendSetVideoMode(xres, yres, bpp, fullscreen);
                    Bstrncpyz(slotError, "Video mode unavailable", sizeof(slotError));
                }
                Menu_PopulateVideoModes();
            }
            break;
        case MENU_KEYBOARDSETUP:
            if (entry == &ME_KEYBOARDSETUP_DEFAULT)
                OSD_Dispatch("ld_keys_default");
            if (entry == &ME_KEYBOARDSETUP_CLASSIC)
                OSD_Dispatch("ld_keys_classic");
            break;
        case MENU_JOYSTICKADV:
            if (entry == &ME_JOYSTICK_DEFAULTS)
                CONFIG_ResetJoystick();
            break;
    }
}

static void Menu_EntryOptionDidModify(MenuEntry_t *entry)
{
    if (entry == &ME_VIDEOSETUP_VSYNC || entry == &ME_VIDEOSETUP_FRAMELIMIT)
    {
        Bsnprintf(tempbuf, sizeof(tempbuf), "%s %d", entry == &ME_VIDEOSETUP_VSYNC ? "r_vsync" : "r_maxfps",
                  entry == &ME_VIDEOSETUP_VSYNC ? vsync : r_maxfps);
        OSD_Dispatch(tempbuf);
    }
    else if (entry == &ME_SOUND_MIDIDEVICE || entry == &ME_SOUND_MUSIC)
        S_Restart();
    else if (entry == &ME_MOUSE_WHEELUP || entry == &ME_MOUSE_WHEELDOWN)
    {
        int const button = entry == &ME_MOUSE_WHEELUP ? 4 : 5;
        CONTROL_MapButton(MouseFunctions[button][0], button, 0, controldevice_mouse);
    }
#ifdef USE_OPENGL
    else if (entry == &ME_DISPLAY_TEXFILTER || entry == &ME_DISPLAY_ANISOTROPY)
    {
        Bsnprintf(tempbuf, sizeof(tempbuf), "%s %d", entry == &ME_DISPLAY_TEXFILTER ? "r_texfilter" : "r_anisotropy",
                  entry == &ME_DISPLAY_TEXFILTER ? menuTexFilter : menuAnisotropy);
        OSD_Dispatch(tempbuf);
        Menu_UpdateTextureOptions();
    }
#endif
    else if (entry == &ME_JOYSTICK_ENABLE)
        CONTROL_JoystickEnabled = gSetup.usejoystick && CONTROL_JoyPresent;
    else if (g_currentMenu == MENU_JOYSTICKBTNS)
    {
        int const button = M_JOYSTICKBTNS.currentEntry;
        if (button < joyButtons)
            CONTROL_MapButton(JoystickFunctions[button][0], button, 0, controldevice_joystick);
        else
        {
            int const axis = button - joyButtons + 4;
            CONTROL_MapDigitalAxis(axis, JoystickDigitalFunctions[axis][1], 1);
        }
    }
    else if (entry == &ME_JOYSTICKAXIS_ANALOG)
        CONTROL_MapAnalogAxis(joyAxis, JoystickAnalogueAxes[joyAxis]);
    else if (entry == &ME_JOYSTICKAXIS_NEGATIVE || entry == &ME_JOYSTICKAXIS_POSITIVE)
    {
        int const direction = entry == &ME_JOYSTICKAXIS_POSITIVE;
        CONTROL_MapDigitalAxis(joyAxis, JoystickDigitalFunctions[joyAxis][direction], direction);
    }
    else if (entry == &ME_JOYSTICKAXIS_INVERT)
        CONTROL_SetAnalogAxisInvert(joyAxis, JoystickAnalogueInvert[joyAxis]);
}

static int32_t Menu_EntryRangeInt32Modify(MenuEntry_t *entry, int32_t newValue)
{
    if (entry == &ME_SOUND_FXVOLUME)
        ld_fx_set_volume(ud.sound_volume = newValue);
    else if (entry == &ME_SOUND_MUSICVOLUME)
        ld_music_set_volume(ud.music_volume = newValue);
    else if (entry == &ME_JOYSTICKAXIS_SCALE)
        CONTROL_SetAnalogAxisScale(joyAxis, newValue, controldevice_joystick);
    else if (entry == &ME_JOYSTICKAXIS_DEAD)
    {
        if (newValue >= JoystickAnalogueSaturate[joyAxis])
            return 1;
        JOYSTICK_SetDeadZone(joyAxis, newValue, JoystickAnalogueSaturate[joyAxis]);
    }
    else if (entry == &ME_JOYSTICKAXIS_SATURATE)
    {
        if (newValue <= JoystickAnalogueDead[joyAxis])
            return 1;
        JOYSTICK_SetDeadZone(joyAxis, JoystickAnalogueDead[joyAxis], newValue);
    }
    return 0;
}

static void Menu_Custom2ColScreen()
{
    KB_ClearLastScanCode();
    KB_FlushKeyboardQueue();
}

static int32_t Menu_PreCustom2ColScreen(MenuEntry_t *)
{
    auto const scan = KB_GetLastScanCode();
    if (scan == sc_None)
        return 0;

    int const action = M_KEYBOARDKEYS.currentEntry;
    auto keys = KeyboardKeys[action];
    auto const key = scan == sc_Delete ? 0 : scan;
    CONFIG_MapKey(action, M_KEYBOARDKEYS.currentColumn == 0 ? key : keys[0],
                  M_KEYBOARDKEYS.currentColumn == 1 ? key : keys[1]);
    ::keySetState(scan, 0);
    KB_ClearLastScanCode();
    KB_FlushKeyboardQueue();
    return -1;
}

void klistbookends(BUILDVFS_FIND_REC *start)
{
    auto end = start;

    if (!start)
        return;

    while (start->prev)
        start = start->prev;

    while (end->next)
        end = end->next;

    int i = 0;

    for (auto n = start; n; n = n->next)
    {
        n->type = i; // overload this...
        n->usera = start;
        n->userb = end;
        i++;
    }
}

static void Menu_FileSelectInit(MenuFileSelect_t *object)
{
    fnlist_clearnames(&object->fnlist);

    if (object->destination[0] == 0)
    {
        BDIR * usermaps = Bopendir(object->startdir);
        if (usermaps)
        {
            Bclosedir(usermaps);
            Bstrcpy(object->destination, object->startdir);
        }
        else
            Bstrcpy(object->destination, "./");
    }
    Bcorrectfilename(object->destination, 1);

    fnlist_getnames(&object->fnlist, object->destination, object->pattern,
                    BUILDVFS_FIND_NOCURDIR, BUILDVFS_FIND_NOCURDIR);
    object->findhigh[0] = object->fnlist.finddirs;
    object->findhigh[1] = object->fnlist.findfiles;

    for (int i = 0; i < 2; ++i)
    {
        object->scrollPos[i] = 0;
        klistbookends(object->findhigh[i]);
    }

    object->currentList = 0;
    if (object->findhigh[1])
        object->currentList = 1;

    KB_FlushKeyboardQueue();
}

static Menu_t* Menu_BinarySearch(MenuID_t query, uint16_t searchstart, uint16_t searchend)
{
    const uint16_t thissearch = (searchstart + searchend) / 2;
    const MenuID_t difference = query - Menus[thissearch].menuID;

    if (difference == 0)
        return &Menus[thissearch];
    else if (searchstart == searchend)
        return NULL;
    else if (difference > 0)
    {
        if (thissearch == searchend)
            return NULL;
        searchstart = thissearch + 1;
    }
    else if (difference < 0)
    {
        if (thissearch == searchstart)
            return NULL;
        searchend = thissearch - 1;
    }

    return Menu_BinarySearch(query, searchstart, searchend);
}

static Menu_t* Menu_Find(MenuID_t query)
{
    if ((unsigned) query > (unsigned) Menus[numMenus-1].menuID)
        return NULL;

    return Menu_BinarySearch(query, 0, numMenus-1);
}

static Menu_t* Menu_FindFiltered(MenuID_t query)
{
    if ((ps[myconnectindex].gm&MODE_GAME) && query == MENU_MAIN)
        query = MENU_MAIN_INGAME;

    return Menu_Find(query);
}

static void Menu_MaybeSetSelectionToChild(Menu_t * m, MenuID_t id)
{
    if (m->type == Menu)
    {
        auto * menu = (MenuMenu_t *)m->object;

        if (menu->currentEntry < menu->numEntries)
        {
            MenuEntry_t const * currentEntry = menu->entrylist[menu->currentEntry];
            if (currentEntry != NULL && currentEntry->type == Link)
            {
                auto const * link = (MenuLink_t const *)currentEntry->entry;
                if (link->linkID == id)
                     return; // already good to go
            }
        }

        for (int i = 0, i_end = menu->numEntries; i < i_end; ++i)
        {
            MenuEntry_t const * entry = menu->entrylist[i];
            if (entry != NULL && entry->type == Link && !(entry->flags & MEF_Hidden))
            {
                auto const * link = (MenuLink_t const *)entry->entry;
                if (link->linkID == id)
                {
                    menu->currentEntry = i;
                    Menu_AdjustForCurrentEntryAssignmentBlind(menu);
                    break;
                }
            }
        }
    }
}

static void Menu_CheckHiddenSelection(Menu_t* m)
{
    auto const menu = (MenuMenu_t *)m->object;
    auto const orig = menu->currentEntry;

    while (!menu->entrylist[menu->currentEntry] ||
        (((MenuEntry_t*) menu->entrylist[menu->currentEntry])->flags & MEF_Hidden) ||
        ((MenuEntry_t*) menu->entrylist[menu->currentEntry])->type == Spacer)
    {
        if (--menu->currentEntry < 0)
            menu->currentEntry = menu->numEntries - 1;
        if (menu->currentEntry == orig)
            return;
    }
}

int Menu_Change(MenuID_t cm)
{
    Menu_t * beginMenu = m_currentMenu;

    if (cm == MENU_PREVIOUS)
    {
        m_currentMenu = m_previousMenu;
        g_currentMenu = g_previousMenu;
    }
    else if (cm == MENU_CLOSE)
    {
        Menu_Close(myconnectindex);
        return 0;
    }
    else if (cm >= 0)
    {
        Menu_t * search = Menu_FindFiltered(cm);

        if (search == NULL)
            return 0; // intentional, so that users don't use any random value as "don't change"

        // security
        if (search->type == Verify &&
            search->parentID != MENU_PREVIOUS &&
            search->parentID != MENU_CLOSE &&
            search->parentID != g_currentMenu)
            return 1;

        m_previousMenu = m_currentMenu;
        g_previousMenu = g_currentMenu;
        m_currentMenu = search;
        g_currentMenu = search->menuID;
    }
    else
        return 1;

    if (Menu_FindFiltered(m_currentMenu->parentID) != beginMenu)
        Menu_MaybeSetSelectionToChild(m_currentMenu, beginMenu->menuID);
    Menu_AboutToStartDisplaying(m_currentMenu);

#if !defined EDUKE32_TOUCH_DEVICES
    m_menuchange_watchpoint = 1;
#endif

    return 0;
}

int32_t Menu_DetermineSpecialState(MenuEntry_t *entry)
{
    if (entry == NULL)
        return 0;

    if (entry->type == Option)
    {
        if (((MenuOption_t*)entry->entry)->options->currentEntry >= 0)
            return 2;
    }
    else if (entry->type == Custom2Col)
    {
        if (((MenuCustom2Col_t*)entry->entry)->screenOpen)
            return 2;
    }

    return 0;
}

static int32_t ydim_from_200_16(int32_t y)
{
    return scale(y, ydim, 200<<16);
}

static void Menu_Sprite(int32_t x, int32_t y, int32_t zoom, int tile, int shade, int pal, int top, int bottom, bool centered = false)
{
    ::rotatesprite_(x, y, zoom, 0, tile, max(0, shade), pal,
                   RS_AUTO | RS_NOCLIP | (centered ? 0 : RS_TOPLEFT), 0, 0, 0, top, xdim - 1, bottom);
}

static vec2_t Menu_Text(int32_t x, int32_t y, const MenuFont_t *font, const char *t, uint8_t status, int32_t ydim_upper, int32_t ydim_lower);

enum MenuTextFlags_t
{
    MT_Selected = 1<<0,
    MT_Disabled = 1<<1,
    MT_XCenter  = 1<<2,
    MT_XRight   = 1<<3,
    MT_YCenter  = 1<<4,
    MT_RightSide = 1<<6,
};

// The original big-font menu draws both cases on the same baseline.
static int Menu_Tile(unsigned ch, bool big)
{
    if (!big)
        return ch + 991;
    if (ch >= '0' && ch <= '9')
        return ch + 101;
    if (ch >= 'A' && ch <= 'Z')
        return ch + 32;
    if (ch >= 'a' && ch <= 'z')
        return ch + 26;
    return ch + 991;
}

static int32_t Menu_CharWidth(MenuFont_t const *font, unsigned ch)
{
    return ch == ' ' ? font->emptychar.x : (tilesiz[Menu_Tile(ch, font == &MF_Redfont)].x + 1) << 16;
}

template <size_t Capacity>
static void Menu_FitText(char (&text)[Capacity], const MenuFont_t *font, int32_t available)
{
    size_t const length = Bstrlen(text);
    int64_t width = 0;
    for (size_t i = 0; i < length; ++i)
        width += Menu_CharWidth(font, uint8_t(text[i]));
    if (width <= available)
        return;

    size_t end = length;
    available -= 3 * Menu_CharWidth(font, '.');
    while (end && (width > available || end + 3 >= Capacity))
        width -= Menu_CharWidth(font, uint8_t(text[--end]));
    Bstrcpy(text + end, available < 0 ? "" : "...");
}

static void Menu_FitMinifontText(int32_t available)
{
    Menu_FitText(tempbuf, &MF_Minifont, available);
}

static vec2_t Menu_Text(int32_t x, int32_t y, const MenuFont_t *font, const char *t, uint8_t status,
                        int32_t ydim_upper, int32_t ydim_lower)
{
    if (!t)
        return {};
    int32_t width = 0, shade;
    bool const big = font == &MF_Redfont;
    for (auto p = textBytes(t); *p; ++p)
        width += Menu_CharWidth(font, *p);
    if (status & MT_XCenter)
        x -= width >> 1;
    else if (status & MT_XRight)
        x -= width;
    if (status & MT_YCenter)
        y -= font->get_yline() >> 1;

    Menu_GetFmt(font, status, &shade);
    int const pal = big && ps[screenpeek].cursectnum >= 0 ? sector[ps[screenpeek].cursectnum].floorpal : 0;
    for (auto p = textBytes(t); *p; ++p)
    {
        if (*p == ' ')
            x += font->emptychar.x;
        else
        {
            auto const tile = Menu_Tile(*p, big);
            int const descender = !big && *p >= 'a' && *p <= 'z' ? 2<<16 : 0;
            Menu_Sprite(x, y + descender, font->zoom, tile, shade, pal, ydim_upper, ydim_lower);
            x += (tilesiz[tile].x + 1) << 16;
        }
    }
    return { width, font->get_yline() };
}

static void mgametext(int32_t x, int32_t y, const char *text)
{
    Menu_Text(x, y, &MF_Minifont, text, 0, 0, ydim - 1);
}

static void Menu_DrawScores(vec2_t origin)
{
    constexpr int visible = 8;
    int const first = clamp(scoreSelection - visible + 1, 0, ARRAY_SSIZE(high_scores) - visible);
    mgametext(origin.x + (28<<16), origin.y + (50<<16), "#");
    mgametext(origin.x + (48<<16), origin.y + (50<<16), "Hero's Quote");
    mgametext(origin.x + (250<<16), origin.y + (50<<16), "Score");
    for (int i = first; i < first + visible; ++i)
    {
        int const y = origin.y + ((66 + (i - first) * 14) << 16);
        unsigned const status = i == scoreSelection ? MT_Selected : 0;
        char rank[8], quote[sizeof(score_names[i])], score[20];
        Bsnprintf(rank, sizeof(rank), "%d", i);
        Bstrncpyz(quote, score_names[i], sizeof(quote));
        Menu_FitText(quote, &MF_Minifont, 194<<16);
        Bsnprintf(score, sizeof(score), "%d", high_scores[i]);
        Menu_Text(origin.x + (28<<16), y, &MF_Minifont, rank, status, 0, ydim-1);
        Menu_Text(origin.x + (48<<16), y, &MF_Minifont, quote, status, 0, ydim-1);
        Menu_Text(origin.x + (300<<16), y, &MF_Minifont, score, status | MT_XRight, 0, ydim-1);
    }
}

static void Menu_DrawTopBarCaption(const char *caption, vec2_t origin)
{
    Menu_Text(origin.x + (160<<16), origin.y + (39<<16), &MF_Minifont, caption, MT_XCenter, 0, ydim - 1);
}

static void Menu_DrawCursorLeft(int32_t x, int32_t y, int32_t zoom)
{
    if (zoom && !menuMouse)
        Menu_Sprite(x, y, zoom, SELECTDIR, menuShade, 0, 0, ydim - 1, true);
}

static void Menu_DrawCursorRight(int32_t x, int32_t y, int32_t zoom)
{
    Menu_DrawCursorLeft(x, y, zoom);
}

static void Menu_PreCustom2ColScreenDraw(MenuEntry_t *entry, const vec2_t origin)
{
    Bsnprintf(tempbuf, sizeof(tempbuf), "Press a %s key for %s", M_KEYBOARDKEYS.currentColumn ? "secondary" : "primary", entry->name);
    Menu_Text(origin.x + (160<<16), origin.y + (90<<16), &MF_Minifont, tempbuf, MT_XCenter, 0, ydim - 1);
    Menu_Text(origin.x + (160<<16), origin.y + (110<<16), &MF_Minifont,
              "Delete clears   Escape cancels", MT_XCenter, 0, ydim - 1);
}

static void Menu_DrawSaveThumbnail(const uint8_t *pixels, vec2_t origin)
{
    if (!pixels)
        return;
    constexpr int tile = MAXTILES - 4;
    if (pixels != displayedThumbnail)
    {
        if (!waloff[tile])
            tileCreate(tile, LD_SAVE_THUMB_HEIGHT, LD_SAVE_THUMB_WIDTH);
        if (!waloff[tile])
            return;
        memcpy(reinterpret_cast<void *>(waloff[tile]), pixels, LD_SAVE_THUMB_BYTES);
        tileInvalidate(tile, -1, -1);
        displayedThumbnail = pixels;
    }
    rotatesprite_fs(origin.x + (76<<16), origin.y + (102<<16), 7<<12, 512, tile,
                    0, 0, RS_YFLIP | RS_AUTO | RS_NOCLIP | RS_NOMASK);
}

static void Menu_PreDraw(MenuID_t cm, MenuEntry_t *, vec2_t origin)
{
    int tile = 1128, y = 40;
    switch (cm)
    {
        case MENU_MAIN: tile = 1129; y = 46; break;
        case MENU_MAIN_INGAME: tile = 1129; break;
        case MENU_EPISODE: tile = 616; break;
        case MENU_SKILL: tile = 617; break;
        case MENU_LOAD: tile = 613; break;
        case MENU_SAVE:
        case MENU_SAVEVERIFY: tile = 1137; break;
        case MENU_F1HELP: tile = 615; break;
        case MENU_ORDERING: tile = 1127; break;
        case MENU_SCORES: tile = 1138; break;
    }
    unsigned const step = (menuClock - menuStart) / LD_LIVE_TICS + 1;
    int32_t const zoom = min(8192u, min(step, 24u) * 348u);
    rotatesprite(origin.x + (160<<16), origin.y + ((y - tilesiz[tile].y / 2 - 8) * 65536),
                 (zoom << 3) - 4096, zoom, tile);

    if (cm == MENU_F1HELP)
    {
        if (syncbits[0] & SB_JUMP) gametext(10, 100, "Jump", 0);
        if (syncbits[0] & SB_CROUCH) gametext(10, 115, "Duck", 0);
        if (syncbits[0] & SB_FIRE) gametext(10, 130, "Shoot", 0);
        if (syncbits[0] & SB_UNUSED3) gametext(10, 145, "Open", 0);
    }
    else if (cm == MENU_SCORES)
        Menu_DrawScores(origin);
    else if (cm == MENU_LOAD || cm == MENU_SAVE)
    {
        int const slot = cm == MENU_LOAD ? M_LOAD.currentEntry : M_SAVE.currentEntry;
        int const limit = cm == MENU_LOAD ? LD_SAVEGAME_SLOTS : LD_SAVEGAME_MANUAL_SLOTS;
        if (slot < limit && slotHasThumbnail[slot])
            Menu_DrawSaveThumbnail(slotThumbnails[slot], origin);
        else if (cm == MENU_SAVE && slot < limit && hasSaveThumbnail)
            Menu_DrawSaveThumbnail(saveThumbnail, origin);
    }
    else if (cm == MENU_SAVEVERIFY)
        Menu_Text(160<<16, 100<<16, &MF_Minifont, "Overwrite this save?   Y or N", MT_XCenter, 0, ydim - 1);
    else if (cm == MENU_KEYBOARDKEYS)
    {
        mgametext(origin.x + (151<<16), origin.y + (53<<16), "Primary");
        mgametext(origin.x + (217<<16), origin.y + (53<<16), "Secondary");
    }

    if (slotError[0])
    {
        Bstrncpyz(tempbuf, slotError, sizeof(tempbuf));
        Menu_FitMinifontText(300<<16);
        mgametext(origin.x + (10<<16), origin.y + (187<<16), tempbuf);
    }
}

static bool Menu_RunInput_MouseReturn()
{
    bool const released = mouseReturn;
    mouseReturn = false;
    return released;
}

static bool Menu_TakeKey(MenuKey key)
{
    bool const used = ld_menu_take_key(key);
    menuKeyboardUsed |= used;
    return used;
}

static bool Menu_ScanPressed(int scan)
{
    bool const used = ::keyGetState(scan);
    menuKeyboardUsed |= used;
    return used;
}

static bool I_AdvanceTrigger() { return Menu_TakeKey(MenuKey::Accept); }
static bool I_ReturnTrigger() { return Menu_TakeKey(MenuKey::Back); }
static bool I_EscapeTrigger() { return Menu_TakeKey(MenuKey::Back); }
static bool Menu_TakeWheel(int32_t button)
{
    bool const pressed = (menuWheel & button) != 0;
    menuWheel &= ~button;
    return pressed;
}

static bool I_MenuUp() { return Menu_TakeKey(MenuKey::Up) || Menu_TakeWheel(M_WHEELUP); }
static bool I_MenuDown() { return Menu_TakeKey(MenuKey::Down) || Menu_TakeWheel(M_WHEELDOWN); }
static bool I_MenuLeft() { return Menu_TakeKey(MenuKey::Left); }
static bool I_MenuRight() { return Menu_TakeKey(MenuKey::Right); }
static bool I_SliderLeft() { return I_MenuLeft(); }
static bool I_SliderRight() { return I_MenuRight(); }
static bool I_PanelUp() { return I_MenuUp(); }
static bool I_PanelDown() { return I_MenuDown() || I_AdvanceTrigger(); }

static void Menu_GetFmt(const MenuFont_t *font, uint8_t const status, int32_t *s)
{
    if (status & MT_Selected)
        *s = menuShade;
    else
        *s = font->shade_deselected;
    // sum shade values
    if (status & MT_Disabled)
        *s += font->shade_disabled;
}

static int32_t Menu_FindOptionBinarySearch(MenuOption_t *object, const int32_t query, uint16_t searchstart, uint16_t searchend)
{
    const uint16_t thissearch    = (searchstart + searchend) / 2;
    const bool     isIdentityMap = object->options->optionValues == NULL;
    const int32_t  destination   = isIdentityMap ? (int32_t)thissearch : object->options->optionValues[thissearch];
    const int32_t  difference    = query - destination;

    Bassert(!isIdentityMap || query >= 0);

    if (difference == 0)
        return thissearch;
    else if (searchstart == searchend)
        return -1;
    else if (difference > 0)
    {
        if (thissearch == searchend)
            return -1;
        searchstart = thissearch + 1;
    }
    else if (difference < 0)
    {
        if (thissearch == searchstart)
            return -1;
        searchend = thissearch - 1;
    }

    return Menu_FindOptionBinarySearch(object, query, searchstart, searchend);
}

static int32_t Menu_MouseOutsideBounds(vec2_t const * const pos, const int32_t x, const int32_t y, const int32_t width, const int32_t height)
{
    return pos->x < x || pos->x >= x + width || pos->y < y || pos->y >= y + height;
}

static void Menu_RunScrollbar(Menu_t *cm, MenuMenuFormat_t const * const format, const int32_t totalextent, int32_t * const scrollPos, const int32_t rightedge, const vec2_t origin)
{
    if (totalextent > klabs(format->bottomcutoff))
    {
        constexpr int32_t scrollTileCursor = 678, cursorZoom = 32768;
        int32_t const scrollwidth = 6 << 16;
        int32_t const scrollx = origin.x + rightedge - scrollwidth, scrolly = origin.y + format->pos.y;
        int32_t const scrollheight = klabs(format->bottomcutoff) - format->pos.y;
        int32_t const scrollregionstart = scrolly;
        int32_t const scrollregionheight = scrollheight - tilesiz[scrollTileCursor].y * cursorZoom;
        int32_t const scrollPosMax = totalextent - klabs(format->bottomcutoff);

        Menu_Sprite(scrollx, scrollregionstart + scale(scrollregionheight, *scrollPos, scrollPosMax),
                    cursorZoom, scrollTileCursor, 0, 0, 0, ydim - 1);

        if (cm == m_currentMenu && !m_mousecaught && MOUSEACTIVECONDITIONAL(g_mouseClickState == MOUSE_PRESSED || g_mouseClickState == MOUSE_HELD))
        {
            const int32_t scrolltilehalfheight = (tilesiz[scrollTileCursor].y*cursorZoom)>>1;
            const int32_t scrollregiony = scrollregionstart + scrolltilehalfheight;

            // region between the y-midline of the arrow at the extremes scrolls proportionally
            if (!Menu_MouseOutsideBounds(&m_mousepos, scrollx, scrollregiony, scrollwidth, scrollregionheight))
            {
                *scrollPos = scale(m_mousepos.y - scrollregiony, scrollPosMax, scrollregionheight);

                m_mousecaught = 1;
            }
            // region outside the y-midlines clamps to the extremes
            else if (!Menu_MouseOutsideBounds(&m_mousepos, scrollx, scrolly, scrollwidth, scrollheight))
            {
                if (m_mousepos.y > scrolly + scrollheight/2)
                    *scrollPos = scrollPosMax;
                else
                    *scrollPos = 0;

                m_mousecaught = 1;
            }
        }
    }
}
typedef enum MenuMovement_t
{
    MM_Up = 1,
    MM_End = 3,
    MM_Down = 4,
    MM_Home = 12,
    MM_Left = 16,
    MM_AllTheWayLeft = 48,
    MM_Right = 64,
    MM_AllTheWayRight = 192,
    MM_Swap = 80,
} MenuMovement_t;

static MenuEntry_t *Menu_RunInput_Menu_MovementVerify(MenuMenu_t *menu);
static MenuEntry_t *Menu_RunInput_Menu_Movement(MenuMenu_t *menu, MenuMovement_t direction);
static void Menu_RunInput_EntryLink_Activate(MenuEntry_t *entry);
static void Menu_RunInput_EntryOptionList_MovementVerify(MenuOption_t *object);
static void Menu_RunInput_EntryOptionList_Movement(MenuOption_t *object, MenuMovement_t direction);
static int32_t Menu_RunInput_EntryOption_Modify(MenuEntry_t *entry, MenuOption_t *object, int32_t newValueIndex);
static int32_t Menu_RunInput_EntryOption_Movement(MenuEntry_t *entry, MenuOption_t *object, MenuMovement_t direction);
static int32_t Menu_RunInput_EntryOption_Activate(MenuEntry_t *entry, MenuOption_t *object);
static int32_t Menu_RunInput_EntryOptionList_Activate(MenuEntry_t *entry, MenuOption_t *object);
static void Menu_RunInput_EntryCustom2Col_Activate(MenuEntry_t *entry);
static void Menu_RunInput_EntryRangeInt32_MovementVerify(MenuEntry_t *entry, MenuRangeInt32_t *object, int32_t newValue);
static void Menu_RunInput_EntryRangeInt32_MovementArbitrary(MenuEntry_t *entry, MenuRangeInt32_t *object, int32_t newValue);
static void Menu_RunInput_EntryRangeInt32_Movement(MenuEntry_t *entry, MenuRangeInt32_t *object, MenuMovement_t direction);
static void Menu_RunInput_EntryRangeFloat_MovementVerify(MenuEntry_t *entry, MenuRangeFloat_t *object, float newValue);
static void Menu_RunInput_EntryRangeFloat_MovementArbitrary(MenuEntry_t *entry, MenuRangeFloat_t *object, float newValue);
static void Menu_RunInput_EntryRangeFloat_Movement(MenuEntry_t *entry, MenuRangeFloat_t *object, MenuMovement_t direction);
static void Menu_RunInput_FileSelect_MovementVerify(MenuFileSelect_t *object);
static void Menu_RunInput_FileSelect_Movement(MenuFileSelect_t *object, MenuMovement_t direction);
static void Menu_RunInput_FileSelect_Select(MenuFileSelect_t *object);

static int32_t M_RunMenu_Menu(Menu_t *cm, MenuMenu_t *menu, const vec2_t origin, bool actually_draw)
{
    int32_t totalHeight = 0;

    // RIP MenuGroup_t b. 2014-03-?? d. 2014-11-29
    {
        int32_t e;
        const int32_t y_upper = menu->format->pos.y;
        const int32_t y_lower = klabs(menu->format->bottomcutoff);
        int32_t y = 0;
        int32_t calculatedentryspacing = 0;

        if (menu->format->bottomcutoff < 0)
        {
            int32_t totalheight = 0, numvalidentries = 0;

            for (e = 0; e < menu->numEntries; ++e)
            {
                MenuEntry_t *entry = menu->entrylist[e];

                if (entry == NULL || (entry->flags & MEF_Hidden))
                    continue;

                ++numvalidentries;

                // assumes height == font->get_yline()!
                totalheight += entry->getHeight();
            }

            calculatedentryspacing = (klabs(menu->format->bottomcutoff) - menu->format->pos.y - totalheight) / (numvalidentries > 1 ? numvalidentries - 1 : 1);
        }

        // totalHeight calculating pass
        for (e = 0; e < menu->numEntries; ++e)
        {
            MenuEntry_t *entry = menu->entrylist[e];

            if (entry == NULL || (entry->flags & MEF_Hidden))
                continue;

            int32_t const height = entry->getHeight();

            y += height;
            totalHeight = y;
            y += (!calculatedentryspacing || calculatedentryspacing > entry->getMarginBottom()) ? entry->getMarginBottom() : calculatedentryspacing;
        }
        y = 0;

        int32_t ydim_upper, ydim_lower;
        if (y_upper + totalHeight > y_lower)
        {
            ydim_upper = ydim_from_200_16(origin.y + y_upper);
            ydim_lower = ydim_from_200_16(origin.y + y_lower);
        }
        else
        {
            ydim_upper = 0;
            ydim_lower = ydim-1;
        }

        for (e = 0; e < menu->numEntries; ++e)
        {
            MenuEntry_t *entry = menu->entrylist[e];

            if (entry == NULL || (entry->flags & MEF_Hidden))
                continue;

            int32_t const indent = entry->getIndent();
            int32_t x = menu->format->pos.x;

            uint8_t status = 0;
            if (e == menu->currentEntry)
                status |= MT_Selected;
            if (entry->flags & (MEF_Disabled|MEF_LookDisabled))
                status |= MT_Disabled;
            if (entry->format->width == 0)
                status |= MT_XCenter;

            int32_t const height = entry->getHeight();
            bool const dodraw = entry->type != Spacer && actually_draw && y >= menu->scrollPos &&
                                y - menu->scrollPos + height <= y_lower - y_upper;
            status |= MT_YCenter;
            int32_t const y_internal = origin.y + y_upper + y + (height>>1) - menu->scrollPos;

            vec2_t textsize{};
            if (dodraw && entry->name)
            {
                char label[128];
                Bstrncpyz(label, entry->name, sizeof(label));
                int32_t width = (308<<16) - x - indent;
                if (entry->type == RangeInt32 || entry->type == RangeFloat)
                    width = min(width, entry->format->width - (40<<16));
                else if (entry->type == Option || entry->type == Custom2Col)
                    width = min(width, entry->format->width - (5<<16));
                Menu_FitText(label, entry->font, width);
                textsize = Menu_Text(origin.x + x + indent, y_internal, entry->font, label, status, ydim_upper, ydim_lower);
            }

            if (entry->format->width < 0)
                status |= MT_XRight;

            if (dodraw && (status & MT_Selected))
            {
                if (status & MT_XCenter)
                {
                    Menu_DrawCursorLeft(origin.x + (MENU_MARGIN_CENTER<<16) + entry->font->cursorCenterPosition, y_internal, entry->font->cursorScale);
                    Menu_DrawCursorRight(origin.x + (MENU_MARGIN_CENTER<<16) - entry->font->cursorCenterPosition, y_internal, entry->font->cursorScale);
                }
                else
                    Menu_DrawCursorLeft(origin.x + x + indent - entry->font->cursorLeftPosition, y_internal, entry->font->cursorScale2);
            }

            if (entry->name != nullptr && entry->name[0] != '\0')
                status |= MT_RightSide;

            // need this up here to avoid race conditions
            entry->ybottom = (entry->ytop = y_upper + y) + height;

            if (dodraw)
            {
                const int32_t mousex = origin.x + indent + (entry->format->width == 0 ? x - textsize.x/2 : x);
                const int32_t mousey = origin.y + y_upper + y - menu->scrollPos;
                int32_t mousewidth = entry->format->width == 0 ? textsize.x : klabs(entry->format->width);

                if (entry->name)
                    x += klabs(entry->format->width);

                switch (entry->type)
                {
                    case Spacer:
                        break;
                    case Dummy:
                        if (MOUSEACTIVECONDITIONAL(cm == m_currentMenu && !Menu_MouseOutsideBounds(&m_mousepos, mousex, mousey, mousewidth, height)))
                        {
                            if (MOUSEWATCHPOINTCONDITIONAL(Menu_MouseOutsideBounds(&m_prevmousepos, mousex, mousey, mousewidth, height)))
                            {
                                menu->currentEntry = e;
                                Menu_RunInput_Menu_MovementVerify(menu);
                            }
                        }
                        break;
                    case Link:
                        if (MOUSEACTIVECONDITIONAL(cm == m_currentMenu && !Menu_MouseOutsideBounds(&m_mousepos, mousex, mousey, mousewidth, height)))
                        {
                            if (MOUSEWATCHPOINTCONDITIONAL(Menu_MouseOutsideBounds(&m_prevmousepos, mousex, mousey, mousewidth, height)))
                            {
                                menu->currentEntry = e;
                                Menu_RunInput_Menu_MovementVerify(menu);
                            }

                            if (!m_mousecaught && g_mouseClickState == MOUSE_RELEASED && !Menu_MouseOutsideBounds(&m_mousedownpos, mousex, mousey, mousewidth, entry->font->get_yline()))
                            {
                                menu->currentEntry = e;
                                Menu_RunInput_Menu_MovementVerify(menu);

                                if (entry->flags & MEF_Disabled)
                                    break;

                                Menu_RunInput_EntryLink_Activate(entry);

                                m_mousecaught = 1;
                            }
                        }
                        break;
                    case Option:
                    {
                        auto *object = (MenuOption_t*)entry->entry;
                        int32_t currentOption = Menu_FindOptionBinarySearch(object, object->data == NULL ? object->currentOption : *object->data, 0, object->options->numOptions - 1);

                        if (currentOption >= 0)
                            object->currentOption = currentOption;

                        int32_t optiontextx = origin.x + x;
                        const int32_t optiontexty = origin.y + y_upper + y - menu->scrollPos;

                        char value[128];
                        Bstrncpyz(value, currentOption >= 0 && currentOption < object->options->numOptions
                                       ? object->options->optionNames[currentOption] : MenuCustom, sizeof(value));
                        Menu_FitText(value, object->font, (308<<16) - x);
                        const vec2_t optiontextsize = Menu_Text(optiontextx, optiontexty + (height>>1), object->font,
                            value, status, ydim_upper, ydim_lower);

                        if (entry->format->width > 0)
                            mousewidth += optiontextsize.x;
                        else
                            optiontextx -= optiontextsize.x;

                        if (MOUSEACTIVECONDITIONAL(cm == m_currentMenu && !Menu_MouseOutsideBounds(&m_mousepos, mousex, mousey, mousewidth, height)))
                        {
                            if (MOUSEWATCHPOINTCONDITIONAL(Menu_MouseOutsideBounds(&m_prevmousepos, mousex, mousey, mousewidth, height)))
                            {
                                menu->currentEntry = e;
                                Menu_RunInput_Menu_MovementVerify(menu);
                            }

                            if (!m_mousecaught && g_mouseClickState == MOUSE_RELEASED && !Menu_MouseOutsideBounds(&m_mousedownpos, mousex, mousey, mousewidth, entry->font->get_yline()))
                            {
                                menu->currentEntry = e;
                                Menu_RunInput_Menu_MovementVerify(menu);

                                if (entry->flags & MEF_Disabled)
                                    break;

                                Menu_RunInput_EntryOption_Activate(entry, object);

                                m_mousecaught = 1;
                            }
                        }

                        break;
                    }
                    case Custom2Col:
                    {
                        auto *object = (MenuCustom2Col_t*)entry->entry;
                        int32_t columnx[2] = { origin.x + x - ((status & MT_XRight) ? object->columnWidth : 0), origin.x + x + ((status & MT_XRight) ? 0 : object->columnWidth) };
                        const int32_t columny = origin.y + y_upper + y - menu->scrollPos;

                        const vec2_t column0textsize = Menu_Text(columnx[0], columny + (height>>1), object->font, object->key[*object->column[0]], menu->currentColumn == 0 ? status : (status & ~MT_Selected), ydim_upper, ydim_lower);
                        const vec2_t column1textsize = Menu_Text(columnx[1], columny + (height>>1), object->font, object->key[*object->column[1]], menu->currentColumn == 1 ? status : (status & ~MT_Selected), ydim_upper, ydim_lower);

                        if (entry->format->width > 0)
                            mousewidth += object->columnWidth + column1textsize.x;
                        else
                        {
                            columnx[0] -= column0textsize.x;
                            columnx[1] -= column0textsize.x;
                        }

                        if (MOUSEACTIVECONDITIONAL(cm == m_currentMenu && !Menu_MouseOutsideBounds(&m_mousepos, mousex, mousey, mousewidth, height)))
                        {
                            if (MOUSEWATCHPOINTCONDITIONAL(Menu_MouseOutsideBounds(&m_prevmousepos, mousex, mousey, mousewidth, height)))
                            {
                                menu->currentEntry = e;
                                Menu_RunInput_Menu_MovementVerify(menu);
                            }

                            if (!Menu_MouseOutsideBounds(&m_mousepos, columnx[1], mousey, column1textsize.x, object->font->get_yline()))
                            {
                                if (MOUSEWATCHPOINTCONDITIONAL(Menu_MouseOutsideBounds(&m_prevmousepos, columnx[1], mousey, column1textsize.x, object->font->get_yline())))
                                {
                                    menu->currentColumn = 1;
                                }

                                if (!m_mousecaught && g_mouseClickState == MOUSE_RELEASED && !Menu_MouseOutsideBounds(&m_mousedownpos, columnx[1], mousey, column1textsize.x, object->font->get_yline()))
                                {
                                    menu->currentEntry = e;
                                    Menu_RunInput_Menu_MovementVerify(menu);
                                    menu->currentColumn = 1;

                                    if (entry->flags & MEF_Disabled)
                                        break;

                                    Menu_RunInput_EntryCustom2Col_Activate(entry);

                                    m_mousecaught = 1;
                                }
                            }
                            else if (!Menu_MouseOutsideBounds(&m_mousepos, columnx[0], mousey, column0textsize.x, object->font->get_yline()))
                            {
                                if (MOUSEWATCHPOINTCONDITIONAL(Menu_MouseOutsideBounds(&m_prevmousepos, columnx[0], mousey, column0textsize.x, object->font->get_yline())))
                                {
                                    menu->currentColumn = 0;
                                }

                                if (!m_mousecaught && g_mouseClickState == MOUSE_RELEASED && !Menu_MouseOutsideBounds(&m_mousedownpos, columnx[0], mousey, column0textsize.x, object->font->get_yline()))
                                {
                                    menu->currentEntry = e;
                                    Menu_RunInput_Menu_MovementVerify(menu);
                                    menu->currentColumn = 0;

                                    if (entry->flags & MEF_Disabled)
                                        break;

                                    Menu_RunInput_EntryCustom2Col_Activate(entry);

                                    m_mousecaught = 1;
                                }
                            }
                        }
                        break;
                    }
                    case RangeInt32:
                    {
                        auto *object = (MenuRangeInt32_t*)entry->entry;

                        int32_t s, p;
                        int32_t z = entry->font->cursorScale3;
                        Menu_GetFmt(object->font, status|MT_RightSide, &s);

                        p = 0;

                        const int32_t slidebarTile = 679;
                        const int32_t slidebarwidth = mulscale16(54 << 16, z);
                        const int32_t slidebarheight = mulscale16(tilesiz[slidebarTile].y * 32768, z);

                        if (status & MT_XRight)
                            x -= slidebarwidth;
                        else
                            mousewidth += slidebarwidth;

                        const int32_t slidebarx = origin.x + x;
                        const int32_t slidebary = origin.y + y_upper + y + ((height - slidebarheight)>>1) - menu->scrollPos;

                        for (int32_t notch = 0; notch < slidebarwidth; notch += (3 << 16))
                            Menu_Sprite(slidebarx + notch, slidebary, mulscale16(32768, z), slidebarTile, s, p, ydim_upper, ydim_lower);

                        const int32_t cursorTile = 678;
                        const int32_t slideregionwidth = mulscale16((54 << 16) - ((2 << 16)<<1) - (tilesiz[cursorTile].x * 32768), z);
                        const int32_t slidepointx = slidebarx + mulscale16((2 << 16), z) + scale(slideregionwidth, *object->variable - object->min, object->max - object->min);
                        const int32_t slidepointy = slidebary + mulscale16(((tilesiz[slidebarTile].y * 32768) - (tilesiz[cursorTile].y * 32768))>>1, z);

                        Menu_Sprite(slidepointx, slidepointy, mulscale16(32768, z), cursorTile, s, p, ydim_upper, ydim_lower);

                        if (object->flags & DisplayTypeMask)
                        {
                            status |= MT_XRight;

                            int32_t onehundredpercent = object->onehundredpercent;
                            if (onehundredpercent == 0)
                                onehundredpercent = object->max;

                            switch (object->flags & DisplayTypeMask)
                            {
                                case DisplayTypeInteger:
                                    Bsprintf(tempbuf, "%d", *object->variable);
                                    break;
                                case DisplayTypePercent:
                                    Bsprintf(tempbuf, "%d%%", roundscale(*object->variable, 100, onehundredpercent));
                                    break;
                                case DisplayTypeNormalizedDecimal:
                                    Bsprintf(tempbuf, "%.2f", (double) *object->variable / (double) onehundredpercent);
                                    break;
                            }

                            Menu_Text(origin.x + x - (4<<16), origin.y + y_upper + y + (height>>1) - menu->scrollPos, object->font, tempbuf, status, ydim_upper, ydim_lower);
                        }

                        if (MOUSEACTIVECONDITIONAL(cm == m_currentMenu && !Menu_MouseOutsideBounds(&m_mousepos, mousex, mousey, mousewidth, height)))
                        {
                            if (MOUSEWATCHPOINTCONDITIONAL(Menu_MouseOutsideBounds(&m_prevmousepos, mousex, mousey, mousewidth, height)))
                            {
                                menu->currentEntry = e;
                                Menu_RunInput_Menu_MovementVerify(menu);
                            }

                            if (!m_mousecaught && (g_mouseClickState == MOUSE_PRESSED || g_mouseClickState == MOUSE_HELD))
                            {
                                const int32_t slidepointhalfwidth = mulscale16((((tilesiz[cursorTile].x)*32768)>>2) + (2 << 16), z);
                                const int32_t slideregionx = slidebarx + slidepointhalfwidth;

                                menu->currentEntry = e;
                                Menu_RunInput_Menu_MovementVerify(menu);

                                if (entry->flags & MEF_Disabled)
                                    break;

                                // region between the x-midline of the slidepoint at the extremes slides proportionally
                                if (!Menu_MouseOutsideBounds(&m_mousepos, slideregionx, mousey, slideregionwidth, height))
                                {
                                    Menu_RunInput_EntryRangeInt32_MovementArbitrary(entry, object, roundscale(object->max - object->min, m_mousepos.x - slideregionx, slideregionwidth) + object->min);

                                    m_mousecaught = 1;
                                }
                                // region outside the x-midlines clamps to the extremes
                                else if (!Menu_MouseOutsideBounds(&m_mousepos, slidebarx, mousey, slidebarwidth, height))
                                {
                                    if (m_mousepos.x > slideregionx + slideregionwidth/2)
                                        Menu_RunInput_EntryRangeInt32_MovementVerify(entry, object, object->max);
                                    else
                                        Menu_RunInput_EntryRangeInt32_MovementVerify(entry, object, object->min);

                                    m_mousecaught = 1;
                                }
                            }
                        }

                        break;
                    }
                    case RangeFloat:
                    {
                        auto *object = (MenuRangeFloat_t*)entry->entry;

                        int32_t s, p;
                        int32_t z = entry->font->cursorScale3;
                        Menu_GetFmt(object->font, status|MT_RightSide, &s);

                        p = 0;

                        const int32_t slidebarTile = 679;
                        const int32_t slidebarwidth = mulscale16(54 << 16, z);
                        const int32_t slidebarheight = mulscale16(tilesiz[slidebarTile].y * 32768, z);

                        if (status & MT_XRight)
                            x -= slidebarwidth;
                        else
                            mousewidth += slidebarwidth;

                        const int32_t slidebarx = origin.x + x;
                        const int32_t slidebary = origin.y + y_upper + y + ((height - slidebarheight)>>1) - menu->scrollPos;

                        for (int32_t notch = 0; notch < slidebarwidth; notch += (3 << 16))
                            Menu_Sprite(slidebarx + notch, slidebary, mulscale16(32768, z), slidebarTile, s, p, ydim_upper, ydim_lower);

                        const int32_t cursorTile = 678;
                        const int32_t slideregionwidth = mulscale16((54 << 16) - ((2 << 16)<<1) - (tilesiz[cursorTile].x * 32768), z);
                        const int32_t slidepointx = slidebarx + mulscale16((2 << 16), z) + Blrintf((float) slideregionwidth * (*object->variable - object->min) / (object->max - object->min));
                        const int32_t slidepointy = slidebary + mulscale16(((tilesiz[slidebarTile].y * 32768) - (tilesiz[cursorTile].y * 32768))>>1, z);

                        Menu_Sprite(slidepointx, slidepointy, mulscale16(32768, z), cursorTile, s, p, ydim_upper, ydim_lower);

                        if (object->flags & DisplayTypeMask)
                        {
                            status |= MT_XRight;

                            float onehundredpercent = object->onehundredpercent;
                            if (onehundredpercent == 0.f)
                                onehundredpercent = 1.f;

                            switch (object->flags & DisplayTypeMask)
                            {
                                case DisplayTypeInteger:
                                    Bsprintf(tempbuf, "%.2f", *object->variable);
                                    break;
                                case DisplayTypePercent:
                                    Bsprintf(tempbuf, "%ld%%", lrintf(*object->variable * 100.f / onehundredpercent));
                                    break;
                                case DisplayTypeNormalizedDecimal:
                                    Bsprintf(tempbuf, "%.2f", *object->variable / onehundredpercent);
                                    break;
                            }

                            Menu_Text(origin.x + x - (4<<16), origin.y + y_upper + y + (height>>1) - menu->scrollPos, object->font, tempbuf, status, ydim_upper, ydim_lower);
                        }

                        if (MOUSEACTIVECONDITIONAL(cm == m_currentMenu && !Menu_MouseOutsideBounds(&m_mousepos, mousex, mousey, mousewidth, height)))
                        {
                            if (MOUSEWATCHPOINTCONDITIONAL(Menu_MouseOutsideBounds(&m_prevmousepos, mousex, mousey, mousewidth, height)))
                            {
                                menu->currentEntry = e;
                                Menu_RunInput_Menu_MovementVerify(menu);
                            }

                            if (!m_mousecaught && (g_mouseClickState == MOUSE_PRESSED || g_mouseClickState == MOUSE_HELD))
                            {
                                const int32_t slidepointhalfwidth = mulscale16((2+tilesiz[cursorTile].x)<<15, z);
                                const int32_t slideregionx = slidebarx + slidepointhalfwidth;

                                menu->currentEntry = e;
                                Menu_RunInput_Menu_MovementVerify(menu);

                                if (entry->flags & MEF_Disabled)
                                    break;

                                // region between the x-midline of the slidepoint at the extremes slides proportionally
                                if (!Menu_MouseOutsideBounds(&m_mousepos, slideregionx, mousey, slideregionwidth, height))
                                {
                                    Menu_RunInput_EntryRangeFloat_MovementArbitrary(entry, object, (object->max - object->min) * (m_mousepos.x - slideregionx) / slideregionwidth + object->min);

                                    m_mousecaught = 1;
                                }
                                // region outside the x-midlines clamps to the extremes
                                else if (!Menu_MouseOutsideBounds(&m_mousepos, slidebarx, mousey, slidebarwidth, height))
                                {
                                    if (m_mousepos.x > slideregionx + slideregionwidth/2)
                                        Menu_RunInput_EntryRangeFloat_MovementVerify(entry, object, object->max);
                                    else
                                        Menu_RunInput_EntryRangeFloat_MovementVerify(entry, object, object->min);

                                    m_mousecaught = 1;
                                }
                            }
                        }

                        break;
                    }
                }
            }

            // prepare for the next line
            y += height;
            y += (!calculatedentryspacing || calculatedentryspacing > entry->getMarginBottom()) ? entry->getMarginBottom() : calculatedentryspacing;
        }

        // draw indicators if applicable
        if (actually_draw)
            Menu_RunScrollbar(cm, menu->format, y_upper + totalHeight, &menu->scrollPos, 308<<16, origin);
    }

    return totalHeight;
}
static void Menu_RunOptionList(Menu_t *cm, MenuEntry_t *entry, MenuOption_t *object, const vec2_t origin)
{
    int32_t e, y = 0;
    const int32_t y_upper = object->options->menuFormat->pos.y;
    const int32_t y_lower = object->options->menuFormat->bottomcutoff;
    int32_t calculatedentryspacing = object->options->getMarginBottom();

    // assumes height == font->get_yline()!
    if (calculatedentryspacing < 0)
        calculatedentryspacing = (-calculatedentryspacing - object->options->font->get_yline()) / (object->options->numOptions - 1) - object->options->font->get_yline();

    int32_t totalHeight = 0;
    for (e = 0; e < object->options->numOptions; ++e)
    {
        int32_t const height = object->options->font->get_yline();

        y += height;
        totalHeight = y;
        y += calculatedentryspacing;
    }
    y = 0;

    int32_t ydim_upper, ydim_lower;
    if (y_upper + totalHeight > y_lower)
    {
        ydim_upper = ydim_from_200_16(origin.y + y_upper);
        ydim_lower = ydim_from_200_16(origin.y + y_lower);
    }
    else
    {
        ydim_upper = 0;
        ydim_lower = ydim-1;
    }

    for (e = 0; e < object->options->numOptions; ++e)
    {
        int32_t const x = object->options->menuFormat->pos.x;

        uint8_t status = 0;
        if (e == object->options->currentEntry)
            status |= MT_Selected;
        if (object->options->entryFormat->width == 0)
            status |= MT_XCenter;

        int32_t const height = object->options->font->get_yline();
        bool const dodraw = y >= object->options->scrollPos &&
                            y - object->options->scrollPos + height <= y_lower - y_upper;
        status |= MT_YCenter;
        int32_t const y_internal = origin.y + y_upper + y + (height>>1) - object->options->scrollPos;

        vec2_t textsize;
        if (dodraw)
            textsize = Menu_Text(origin.x + x, y_internal, object->options->font, object->options->optionNames[e], status, ydim_upper, ydim_lower);

        if (object->options->entryFormat->width < 0)
            status |= MT_XRight;

        if (dodraw && (status & MT_Selected))
        {
            if (status & MT_XCenter)
            {
                Menu_DrawCursorLeft(origin.x + (MENU_MARGIN_CENTER<<16) + object->options->font->cursorCenterPosition, y_internal, object->options->font->cursorScale);
                Menu_DrawCursorRight(origin.x + (MENU_MARGIN_CENTER<<16) - object->options->font->cursorCenterPosition, y_internal, object->options->font->cursorScale);
            }
            else
                Menu_DrawCursorLeft(origin.x + x - object->options->font->cursorLeftPosition, y_internal, object->options->font->cursorScale2);
        }

        if (dodraw)
        {
            const int32_t mousex = origin.x + (object->options->entryFormat->width == 0 ? x - textsize.x/2 : x);
            const int32_t mousey = origin.y + y_upper + y - object->options->scrollPos;
            const int32_t mousewidth = object->options->entryFormat->width == 0 ? textsize.x : klabs(object->options->entryFormat->width);

            if (MOUSEACTIVECONDITIONAL(cm == m_currentMenu && !Menu_MouseOutsideBounds(&m_mousepos, mousex, mousey, mousewidth, object->options->font->get_yline())))
            {
                if (MOUSEWATCHPOINTCONDITIONAL(Menu_MouseOutsideBounds(&m_prevmousepos, mousex, mousey, mousewidth, object->options->font->get_yline())))
                {
                    object->options->currentEntry = e;
                }

                if (!m_mousecaught && g_mouseClickState == MOUSE_RELEASED && !Menu_MouseOutsideBounds(&m_mousedownpos, mousex, mousey, mousewidth, object->options->font->get_yline()))
                {
                    object->options->currentEntry = e;

                    Menu_RunInput_EntryOptionList_Activate(entry, object);

                    m_mousecaught = 1;
                }
            }
        }

        // prepare for the next line
        y += height;
        y += calculatedentryspacing;
    }

    // draw indicators if applicable
    Menu_RunScrollbar(cm, object->options->menuFormat, y_upper + totalHeight, &object->options->scrollPos, 320<<16, origin);
}

static int32_t Menu_RunInput_MouseAdvance(void)
{
    return MOUSEACTIVECONDITIONAL(!m_mousecaught && g_mouseClickState == MOUSE_RELEASED);
}

static int32_t Menu_RunInput_MouseReturn_status;

static void Menu_Run(Menu_t *cm, const vec2_t origin)
{
    switch (cm->type)
    {
        case Verify:
        {
            auto *object = (MenuVerify_t*)cm->object;

            Menu_PreDraw(cm->menuID, NULL, origin);

            Menu_DrawCursorLeft(origin.x + object->cursorpos.x, origin.y + object->cursorpos.y, 65536);

            break;
        }

        case FileSelect:
        {
            auto *object = (MenuFileSelect_t*)cm->object;
            const int32_t MenuFileSelect_scrollbar_rightedge[2] = { 160<<16, 284<<16 };
            int32_t i, selected = 0;

            // path
            Bsnprintf(tempbuf, sizeof(tempbuf), "Path: %s", object->destination);
            Menu_FitMinifontText((304<<16) - object->format[0]->pos.x);
            mgametext(origin.x + object->format[0]->pos.x, origin.y + (53<<16), tempbuf);

            uint8_t column_status[2] = { 0, MT_RightSide };

            for (i = 0; i < 2; ++i)
            {
                if (object->findhigh[i])
                {
                    BUILDVFS_FIND_REC *dir;
                    int32_t y = 0;
                    const int32_t y_upper = object->format[i]->pos.y;
                    const int32_t y_lower = klabs(object->format[i]->bottomcutoff);

                    int32_t totalHeight = 0;
                    for (dir = object->findhigh[i]->usera; dir; dir = dir->next)
                    {
                        y += object->font[i]->get_yline();
                        totalHeight = y;
                        y += object->getMarginBottom(i);
                    }
                    y = 0;

                    int32_t ydim_upper, ydim_lower;
                    if (y_upper + totalHeight > y_lower)
                    {
                        ydim_upper = ydim_from_200_16(origin.y + y_upper);
                        ydim_lower = ydim_from_200_16(origin.y + y_lower);
                    }
                    else
                    {
                        ydim_upper = 0;
                        ydim_lower = ydim-1;
                    }

                    for (dir = object->findhigh[i]->usera; dir; dir = dir->next)
                    {
                        uint8_t status = column_status[i];
                        if (dir == object->findhigh[i] && object->currentList == i)
                            status |= MT_Selected;

                        const int32_t thisx = object->format[i]->pos.x;
                        const int32_t thisy = y - object->scrollPos[i];

                        int32_t const height = object->font[i]->get_yline();

                        if (thisy >= 0 && thisy + height <= y_lower - y_upper)
                        {
                            Bstrncpyz(tempbuf, dir->name, sizeof(tempbuf));
                            Menu_FitMinifontText(MenuFileSelect_scrollbar_rightedge[i] - (8<<16) - thisx);
                            status |= MT_YCenter;

                            const int32_t mousex = origin.x + thisx;
                            const int32_t mousey = origin.y + y_upper + thisy + (height>>1);

                            vec2_t textdim = Menu_Text(mousex, mousey, object->font[i], tempbuf, status, ydim_upper, ydim_lower);

                            if (MOUSEACTIVECONDITIONAL(cm == m_currentMenu && !Menu_MouseOutsideBounds(&m_mousepos, mousex, mousey - (height >> 1), textdim.x, height)))
                            {
                                if (MOUSEWATCHPOINTCONDITIONAL(Menu_MouseOutsideBounds(&m_prevmousepos, mousex, mousey - (height >> 1), textdim.x, height)))
                                {
                                    object->findhigh[i] = dir;
                                    object->currentList = i;

                                    Menu_RunInput_FileSelect_MovementVerify(object);
                                }

                                if (!m_mousecaught && g_mouseClickState == MOUSE_RELEASED && !Menu_MouseOutsideBounds(&m_mousedownpos, mousex, mousey - (height >> 1), textdim.x, height))
                                {
                                    object->findhigh[i] = dir;
                                    object->currentList = i;

                                    Menu_RunInput_FileSelect_MovementVerify(object);

                                    m_mousecaught = 1;
                                    selected = 1;
                                }
                            }
                        }

                        y += object->font[i]->get_yline() + object->getMarginBottom(i);
                    }

                    Menu_RunScrollbar(cm, object->format[i], y_upper + totalHeight, &object->scrollPos[i], MenuFileSelect_scrollbar_rightedge[i], origin);
                }
            }

            Menu_PreDraw(cm->menuID, NULL, origin);

            if (object->title != NoTitle)
                Menu_DrawTopBarCaption(object->title, origin);

            if (selected)
            {
                Menu_RunInput_FileSelect_Select(object);

                m_mousecaught = 1;
            }

            break;
        }

        case Panel:
        {
            auto *object = (MenuPanel_t*)cm->object;

            Menu_PreDraw(cm->menuID, NULL, origin);

            if (object->title != NoTitle)
                Menu_DrawTopBarCaption(object->title, origin);

            break;
        }

        case Menu:
        {
            Menu_CheckHiddenSelection(cm);

            int32_t state;

            auto *menu = (MenuMenu_t*)cm->object;
            MenuEntry_t *currentry = menu->entrylist[menu->currentEntry];

            state = Menu_DetermineSpecialState(currentry);

            if (state != 2)
            {
                Menu_PreDraw(cm->menuID, currentry, origin);

                M_RunMenu_Menu(cm, menu, origin);
            }
            else
            {
                if (currentry->type == Option)
                {
                    if (currentry->name)
                        Menu_DrawTopBarCaption(currentry->name, origin);

                    Menu_RunOptionList(cm, currentry, (MenuOption_t*)currentry->entry, origin);
                }
                else if (currentry->type == Custom2Col)
                {
                    Menu_PreCustom2ColScreenDraw(currentry, origin);
                }
            }

            if ((currentry->type != Option || state != 2) && menu->title != NoTitle)
                Menu_DrawTopBarCaption(menu->title, origin);

            break;
        }
    }

}
static MenuEntry_t *Menu_RunInput_Menu_MovementVerify(MenuMenu_t *menu)
{
    return Menu_AdjustForCurrentEntryAssignment(menu);
}

static MenuEntry_t *Menu_RunInput_Menu_Movement(MenuMenu_t *menu, MenuMovement_t direction)
{
    if (menu->numEntries == 1)
        return menu->entrylist[menu->currentEntry];

    switch (direction)
    {
        case MM_End:
            menu->currentEntry = menu->numEntries;
            fallthrough__;
        case MM_Up:
                do
                {
                    --menu->currentEntry;
                    if (menu->currentEntry < 0)
                        return Menu_RunInput_Menu_Movement(menu, MM_End);
                }
                while (!menu->entrylist[menu->currentEntry] ||
                       (menu->entrylist[menu->currentEntry]->flags & MEF_Hidden) ||
                       menu->entrylist[menu->currentEntry]->type == Spacer);
            break;

        case MM_Home:
            menu->currentEntry = -1;
            fallthrough__;
        case MM_Down:
                do
                {
                    ++menu->currentEntry;
                    if (menu->currentEntry >= menu->numEntries)
                        return Menu_RunInput_Menu_Movement(menu, MM_Home);
                }
                while (!menu->entrylist[menu->currentEntry] ||
                       (menu->entrylist[menu->currentEntry]->flags & MEF_Hidden) ||
                       menu->entrylist[menu->currentEntry]->type == Spacer);
            break;

        case MM_Swap:
            menu->currentColumn = !menu->currentColumn;
            break;

        default:
            break;
    }

    return Menu_RunInput_Menu_MovementVerify(menu);
}

static void Menu_RunInput_EntryLink_Activate(MenuEntry_t *entry)
{
    auto *link = (MenuLink_t*)entry->entry;
    MenuID_t const previous = g_currentMenu;

    Menu_EntryLinkActivate(entry);

    Menu_AnimateChange(link->linkID, link->animation);
    if (g_currentMenu != previous && legacyMenu(g_currentMenu) != 127)
    {
        // The prototype enters the selected page on the next menu update.
        current_menu &= 127;
        pagePending = true;
    }
}

static void Menu_RunInput_EntryOptionList_MovementVerify(MenuOption_t *object)
{
    const int32_t listytop = object->options->menuFormat->pos.y;
    // assumes height == font->get_yline()!
    const int32_t unitheight = object->options->getMarginBottom() < 0 ? (-object->options->getMarginBottom() - object->options->font->get_yline()) / object->options->numOptions : (object->options->font->get_yline() + object->options->getMarginBottom());
    const int32_t ytop = listytop + object->options->currentEntry * unitheight;
    const int32_t ybottom = ytop + object->options->font->get_yline();

    if (ybottom - object->options->scrollPos > object->options->menuFormat->bottomcutoff)
        object->options->scrollPos = ybottom - object->options->menuFormat->bottomcutoff;
    else if (ytop - object->options->scrollPos < listytop)
        object->options->scrollPos = ytop - listytop;
}

static void Menu_RunInput_EntryOptionList_Movement(MenuOption_t *object, MenuMovement_t direction)
{
    switch (direction)
    {
        case MM_Up:
            --object->options->currentEntry;
            if (object->options->currentEntry >= 0)
                break;
            fallthrough__;
        case MM_End:
            object->options->currentEntry = object->options->numOptions-1;
            break;

        case MM_Down:
            ++object->options->currentEntry;
            if (object->options->currentEntry < object->options->numOptions)
                break;
            fallthrough__;
        case MM_Home:
            object->options->currentEntry = 0;
            break;

        default:
            break;
    }

    Menu_RunInput_EntryOptionList_MovementVerify(object);
}

static int32_t Menu_RunInput_EntryOption_Modify(MenuEntry_t *entry, MenuOption_t *object, int32_t newValueIndex)
{
    int32_t newValue = (object->options->optionValues == NULL) ? newValueIndex : object->options->optionValues[newValueIndex];
    object->currentOption = newValueIndex;
    if (object->data)
        *object->data = newValue;
    Menu_EntryOptionDidModify(entry);
    return 0;
}

static int32_t Menu_RunInput_EntryOption_Movement(MenuEntry_t *entry, MenuOption_t *object, MenuMovement_t direction)
{
    int32_t newValueIndex = object->currentOption;

    switch (direction)
    {
        case MM_Left:
            --newValueIndex;
            if (newValueIndex >= 0)
                break;
            fallthrough__;
        case MM_AllTheWayRight:
            newValueIndex = object->options->numOptions-1;
            break;

        case MM_Right:
            ++newValueIndex;
            if (newValueIndex < object->options->numOptions)
                break;
            fallthrough__;
       case MM_AllTheWayLeft:
            newValueIndex = 0;
            break;

        default:
            break;
    }

    return Menu_RunInput_EntryOption_Modify(entry, object, newValueIndex);
}

static int32_t Menu_RunInput_EntryOption_Activate(MenuEntry_t *entry, MenuOption_t *object)
{
    if (object->options->features & 2)
        return Menu_RunInput_EntryOption_Movement(entry, object, MM_Right);
    else
    {
        object->options->currentEntry = object->currentOption >= 0 ? object->currentOption : 0;
        Menu_RunInput_EntryOptionList_MovementVerify(object);

        return 0;
    }
}

static int32_t Menu_RunInput_EntryOptionList_Activate(MenuEntry_t *entry, MenuOption_t *object)
{
    if (!Menu_RunInput_EntryOption_Modify(entry, object, object->options->currentEntry))
    {
        object->options->currentEntry = -1;

        return 0;
    }

    return -1;
}

static void Menu_RunInput_EntryCustom2Col_Activate(MenuEntry_t *entry)
{
    auto *object = (MenuCustom2Col_t*)entry->entry;

    Menu_Custom2ColScreen(/*entry*/);

    object->screenOpen = 1;
}

static void Menu_RunInput_EntryRangeInt32_MovementVerify(MenuEntry_t *entry, MenuRangeInt32_t *object, int32_t newValue)
{
    if (!Menu_EntryRangeInt32Modify(entry, newValue))
        *object->variable = newValue;
}

static void Menu_RunInput_EntryRangeInt32_MovementArbitrary(MenuEntry_t *entry, MenuRangeInt32_t *object, int32_t newValue)
{
    if (object->flags & EnforceIntervals)
    {
        int32_t const range = object->max - object->min;
        int32_t const maxInterval = object->steps - 1;
        int32_t const newValueIndex = roundscale(newValue - object->min, maxInterval, range);
        newValue = newValueIndex * range / maxInterval + object->min;
    }

    Menu_RunInput_EntryRangeInt32_MovementVerify(entry, object, newValue);
}

static void Menu_RunInput_EntryRangeInt32_Movement(MenuEntry_t *entry, MenuRangeInt32_t *object, MenuMovement_t direction)
{
    int32_t const oldValue = *object->variable;
    int32_t const range = object->max - object->min;
    int32_t const maxInterval = object->steps - 1;
    int32_t const oldValueIndex = roundscale(oldValue - object->min, maxInterval, range);
    int32_t const oldValueQuantized = oldValueIndex * range / maxInterval + object->min;
    int32_t newValueIndex = oldValueIndex;

    switch (direction)
    {
        case MM_Left:
            if (oldValueQuantized >= oldValue)
                --newValueIndex;
            if (newValueIndex >= 0)
                break;
            fallthrough__;
        case MM_AllTheWayLeft:
            newValueIndex = 0;
            break;

        case MM_Right:
            if (oldValueQuantized <= oldValue)
                ++newValueIndex;
            if (newValueIndex <= maxInterval)
                break;
            fallthrough__;
        case MM_AllTheWayRight:
            newValueIndex = maxInterval;
            break;

        default:
            break;
    }

    int32_t const newValue = newValueIndex * range / maxInterval + object->min;
    Menu_RunInput_EntryRangeInt32_MovementVerify(entry, object, newValue);
}

static void Menu_RunInput_EntryRangeFloat_MovementVerify(MenuEntry_t *entry, MenuRangeFloat_t *object, float newValue)
{
    if (entry == &ME_COLOR_GAMMA || entry == &ME_COLOR_CONTRAST || entry == &ME_COLOR_SATURATION)
    {
        auto const *name = entry == &ME_COLOR_GAMMA ? "vid_gamma" :
                           entry == &ME_COLOR_CONTRAST ? "vid_contrast" : "vid_saturation";
        Bsnprintf(tempbuf, sizeof(tempbuf), "%s %.6f", name, double(newValue));
        OSD_Dispatch(tempbuf);
    }
    else
        *object->variable = newValue;
}

static void Menu_RunInput_EntryRangeFloat_MovementArbitrary(MenuEntry_t *entry, MenuRangeFloat_t *object, float newValue)
{
    if (object->flags & EnforceIntervals)
    {
        float const range = object->max - object->min;
        float const maxInterval = (float)(object->steps - 1);
        float const newValueIndex = rintf((newValue - object->min) * maxInterval / range);
        newValue = newValueIndex * range / maxInterval + object->min;
    }

    Menu_RunInput_EntryRangeFloat_MovementVerify(entry, object, newValue);
}

static void Menu_RunInput_EntryRangeFloat_Movement(MenuEntry_t *entry, MenuRangeFloat_t *object, MenuMovement_t direction)
{
    float const oldValue = *object->variable;
    float const range = object->max - object->min;
    float const maxInterval = (float)(object->steps - 1);
    float const oldValueIndexUnrounded = (oldValue - object->min) * maxInterval / range;
    float const oldValueIndex = rintf(oldValueIndexUnrounded);
    float const oldValueQuantized = oldValueIndex * range / maxInterval + object->min;
    float newValueIndex = oldValueIndex;

    switch (direction)
    {
        case MM_Left:
            if (oldValueQuantized >= oldValue)
                newValueIndex -= 1.f;
            if (newValueIndex >= 0.f)
                break;
            fallthrough__;
        case MM_AllTheWayLeft:
            newValueIndex = 0.f;
            break;

        case MM_Right:
            if (oldValueQuantized <= oldValue)
                newValueIndex += 1.f;
            if (newValueIndex <= maxInterval)
                break;
            fallthrough__;
        case MM_AllTheWayRight:
            newValueIndex = maxInterval;
            break;

        default:
            break;
    }

    float const newValue = newValueIndex * range / maxInterval + object->min;
    Menu_RunInput_EntryRangeFloat_MovementVerify(entry, object, newValue);
}

static void Menu_RunInput_FileSelect_MovementVerify(MenuFileSelect_t *object)
{
    const int32_t listytop = object->format[object->currentList]->pos.y;
    const int32_t listybottom = klabs(object->format[object->currentList]->bottomcutoff);
    const int32_t ytop = listytop + object->findhigh[object->currentList]->type * (object->font[object->currentList]->get_yline() + object->getMarginBottom(object->currentList));
    const int32_t ybottom = ytop + object->font[object->currentList]->get_yline();

    if (ybottom - object->scrollPos[object->currentList] > listybottom)
        object->scrollPos[object->currentList] = ybottom - listybottom;
    else if (ytop - object->scrollPos[object->currentList] < listytop)
        object->scrollPos[object->currentList] = ytop - listytop;
}

static void Menu_RunInput_FileSelect_Movement(MenuFileSelect_t *object, MenuMovement_t direction)
{
    switch (direction)
    {
        case MM_Up:
            if (!object->findhigh[object->currentList])
                break;
            if (object->findhigh[object->currentList]->prev)
            {
                object->findhigh[object->currentList] = object->findhigh[object->currentList]->prev;
                break;
            }
            fallthrough__;
        case MM_End:
            object->findhigh[object->currentList] = object->findhigh[object->currentList]->userb;
            break;

        case MM_Down:
            if (!object->findhigh[object->currentList])
                break;
            if (object->findhigh[object->currentList]->next)
            {
                object->findhigh[object->currentList] = object->findhigh[object->currentList]->next;
                break;
            }
            fallthrough__;
        case MM_Home:
            object->findhigh[object->currentList] = object->findhigh[object->currentList]->usera;
            break;

        case MM_Swap:
            object->currentList = !object->currentList;
            break;

        default:
            break;
    }

    Menu_RunInput_FileSelect_MovementVerify(object);
}

static void Menu_RunInput_FileSelect_Select(MenuFileSelect_t *object)
{
    if (!object->findhigh[object->currentList])
        return;

    size_t const remaining = BMAX_PATH - Bstrlen(object->destination) - 1;
    if (Bstrlen(object->findhigh[object->currentList]->name) + (object->currentList == 0) > remaining)
        return;

    Bstrcat(object->destination, object->findhigh[object->currentList]->name);

    if (object->currentList == 0)
    {
        Bstrcat(object->destination, "/");
        Bcorrectfilename(object->destination, 1);

        Menu_FileSelectInit(object);
    }
    else
    {
        Menu_FileSelect(1);
    }
}
static void Menu_RunInput(Menu_t *cm)
{
    switch (cm->type)
    {
        case Panel:
        {
            auto *panel = (MenuPanel_t*)cm->object;

            if (I_ReturnTrigger() || Menu_RunInput_MouseReturn())
            {
                m_mousecaught = 1;

                Menu_AnimateChange(cm->parentID, cm->parentAnimation);
            }
            else if (cm->menuID == MENU_SCORES)
            {
                if (I_MenuUp())
                    scoreSelection = max(0, scoreSelection - 1);
                else if (I_MenuDown())
                    scoreSelection = min(int(ARRAY_SIZE(high_scores)) - 1, scoreSelection + 1);
            }
            else if (I_PanelUp())
            {
                Menu_AnimateChange(panel->previousID, panel->previousAnimation);
            }
            else if (I_PanelDown() || Menu_RunInput_MouseAdvance())
            {
                m_mousecaught = 1;

                Menu_AnimateChange(panel->nextID, panel->nextAnimation);
            }
            break;
        }

        case FileSelect:
        {
            auto *object = (MenuFileSelect_t*)cm->object;

            if (I_ReturnTrigger() || Menu_RunInput_MouseReturn())
            {
                m_mousecaught = 1;

                object->destination[0] = 0;

                Menu_FileSelect(0);

                Menu_AnimateChange(cm->parentID, MA_Return);
            }
            else if (I_AdvanceTrigger())
            {
                Menu_RunInput_FileSelect_Select(object);
            }
            else if (Menu_ScanPressed(sc_Home))
            {
                ::keySetState(sc_Home, 0);

                Menu_RunInput_FileSelect_Movement(object, MM_Home);
            }
            else if (Menu_ScanPressed(sc_End))
            {
                ::keySetState(sc_End, 0);

                Menu_RunInput_FileSelect_Movement(object, MM_End);
            }
            else if (Menu_ScanPressed(sc_PgUp))
            {
                int32_t i;

                BUILDVFS_FIND_REC *seeker = object->findhigh[object->currentList];

                ::keySetState(sc_PgUp, 0);

                for (i = 0; i < 6; ++i)
                {
                    if (seeker && seeker->prev)
                        seeker = seeker->prev;
                }

                if (seeker)
                {
                    object->findhigh[object->currentList] = seeker;

                    Menu_RunInput_FileSelect_MovementVerify(object);
                }
            }
            else if (Menu_ScanPressed(sc_PgDn))
            {
                int32_t i;

                BUILDVFS_FIND_REC *seeker = object->findhigh[object->currentList];

                ::keySetState(sc_PgDn, 0);

                for (i = 0; i < 6; ++i)
                {
                    if (seeker && seeker->next)
                        seeker = seeker->next;
                }

                if (seeker)
                {
                    object->findhigh[object->currentList] = seeker;

                    Menu_RunInput_FileSelect_MovementVerify(object);
                }
            }
            else if (I_MenuLeft() || I_MenuRight())
            {
                if ((object->currentList ? object->fnlist.numdirs : object->fnlist.numfiles) > 0)
                {
                    Menu_RunInput_FileSelect_Movement(object, MM_Swap);
                }
            }
            else if (I_MenuUp())
            {
                Menu_RunInput_FileSelect_Movement(object, MM_Up);
            }
            else if (I_MenuDown())
            {
                Menu_RunInput_FileSelect_Movement(object, MM_Down);
            }
            else
            {
                // JBF 20040208: seek to first name matching pressed character
                char ch2, ch;
                ch = KB_GetCh();
                if (object->findhigh[object->currentList] && ch > 0 && ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9')))
                {
                    BUILDVFS_FIND_REC *seeker = object->findhigh[object->currentList]->usera;
                    if (ch >= 'a')
                        ch -= ('a'-'A');
                    while (seeker)
                    {
                        ch2 = seeker->name[0];
                        if (ch2 >= 'a' && ch2 <= 'z')
                            ch2 -= ('a'-'A');
                        if (ch2 == ch)
                            break;
                        seeker = seeker->next;
                    }
                    if (seeker)
                    {
                        object->findhigh[object->currentList] = seeker;

                        Menu_RunInput_FileSelect_MovementVerify(object);
                    }
                }
            }

            break;
        }

        case Verify:
            if (I_ReturnTrigger() || Menu_ScanPressed(sc_N) || Menu_RunInput_MouseReturn())
            {
                ::keySetState(sc_N, 0);
                m_mousecaught = 1;

                Menu_Verify(0);

                Menu_AnimateChange(cm->parentID, cm->parentAnimation);
            }

            if (I_AdvanceTrigger() || Menu_ScanPressed(sc_Y) || Menu_RunInput_MouseAdvance())
            {
                auto *verify = (MenuVerify_t*)cm->object;

                KB_FlushKeyboardQueue();
                ::keySetState(sc_Y, 0);
                m_mousecaught = 1;

                Menu_Verify(1);

                Menu_AnimateChange(verify->linkID, verify->animation);
            }

            break;

        case Menu:
        {
            int32_t state;

            auto *menu = (MenuMenu_t*)cm->object;
            MenuEntry_t *currentry = menu->entrylist[menu->currentEntry];

            state = Menu_DetermineSpecialState(currentry);

            if (state == 0)
            {
                if (currentry != NULL)
                switch (currentry->type)
                {
                    case Dummy:
                    case Spacer:
                        break;
                    case Link:
                        if (currentry->flags & MEF_Disabled)
                            break;
                        if (I_AdvanceTrigger())
                        {
                            Menu_RunInput_EntryLink_Activate(currentry);
                        }
                        break;
                    case Option:
                    {
                        auto *object = (MenuOption_t*)currentry->entry;

                        if (currentry->flags & MEF_Disabled)
                            break;

                        if (I_AdvanceTrigger())
                        {
                            Menu_RunInput_EntryOption_Activate(currentry, object);
                        }
                        else if (I_MenuRight())
                        {
                            Menu_RunInput_EntryOption_Movement(currentry, object, MM_Right);
                        }
                        else if (I_MenuLeft())
                        {
                            Menu_RunInput_EntryOption_Movement(currentry, object, MM_Left);
                        }
                    }
                        break;
                    case Custom2Col:
                        if (I_MenuLeft() || I_MenuRight())
                        {
                            Menu_RunInput_Menu_Movement(menu, MM_Swap);
                        }

                        if (currentry->flags & MEF_Disabled)
                            break;

                        if (I_AdvanceTrigger())
                        {
                            Menu_RunInput_EntryCustom2Col_Activate(currentry);
                        }
                        break;
                    case RangeInt32:
                    {
                        auto *object = (MenuRangeInt32_t*)currentry->entry;

                        if (currentry->flags & MEF_Disabled)
                            break;

                        if (I_SliderLeft())
                        {
                            Menu_RunInput_EntryRangeInt32_Movement(currentry, object, MM_Left);
                        }
                        else if (I_SliderRight())
                        {
                            Menu_RunInput_EntryRangeInt32_Movement(currentry, object, MM_Right);
                        }
                        break;
                    }
                    case RangeFloat:
                    {
                        auto *object = (MenuRangeFloat_t*)currentry->entry;

                        if (currentry->flags & MEF_Disabled)
                            break;

                        if (I_SliderLeft())
                        {
                            Menu_RunInput_EntryRangeFloat_Movement(currentry, object, MM_Left);
                        }
                        else if (I_SliderRight())
                        {
                            Menu_RunInput_EntryRangeFloat_Movement(currentry, object, MM_Right);
                        }
                        break;
                    }
                }

                if (I_ReturnTrigger() || Menu_RunInput_MouseReturn())
                {
                    m_mousecaught = 1;

                    Menu_AnimateChange(cm->parentID, cm->parentAnimation);
                }
                else if (Menu_ScanPressed(sc_Home))
                {
                    ::keySetState(sc_Home, 0);

                    currentry = Menu_RunInput_Menu_Movement(menu, MM_Home);
                }
                else if (Menu_ScanPressed(sc_End))
                {
                    ::keySetState(sc_End, 0);

                    currentry = Menu_RunInput_Menu_Movement(menu, MM_End);
                }
                else if (I_MenuUp())
                {
                    currentry = Menu_RunInput_Menu_Movement(menu, MM_Up);
                }
                else if (I_MenuDown())
                {
                    currentry = Menu_RunInput_Menu_Movement(menu, MM_Down);
                }
            }
            else if (state == 2)
            {
                if (currentry->type == Option)
                {
                    auto *object = (MenuOption_t*)currentry->entry;

                    if (I_ReturnTrigger() || Menu_RunInput_MouseReturn())
                    {
                        m_mousecaught = 1;

                        object->options->currentEntry = -1;
                    }
                    else if (I_AdvanceTrigger())
                    {
                        Menu_RunInput_EntryOptionList_Activate(currentry, object);
                    }
                    else if (Menu_ScanPressed(sc_Home))
                    {
                        ::keySetState(sc_Home, 0);

                        Menu_RunInput_EntryOptionList_Movement(object, MM_Home);
                    }
                    else if (Menu_ScanPressed(sc_End))
                    {
                        ::keySetState(sc_End, 0);

                        Menu_RunInput_EntryOptionList_Movement(object, MM_End);
                    }
                    else if (I_MenuUp())
                    {
                        Menu_RunInput_EntryOptionList_Movement(object, MM_Up);
                    }
                    else if (I_MenuDown())
                    {
                        Menu_RunInput_EntryOptionList_Movement(object, MM_Down);
                    }
                }
                else if (currentry->type == Custom2Col)
                {
                    if (I_EscapeTrigger() || Menu_RunInput_MouseReturn())
                    {
                        m_mousecaught = 1;

                        ((MenuCustom2Col_t*)currentry->entry)->screenOpen = 0;
                    }
                    else if (Menu_PreCustom2ColScreen(currentry))
                        ((MenuCustom2Col_t*)currentry->entry)->screenOpen = 0;
                }
            }

            break;
        }
    }
}

void Menu_PollWheel(bool active)
{
    if (!active)
    {
        menuWheel = 0;
        return;
    }

    // SDL can clear these pulses on a subsequent event pump before the next menu frame.
    constexpr int32_t wheel = M_WHEELUP | M_WHEELDOWN;
    menuWheel |= MOUSE_GetButtons() & wheel;
    MOUSE_ClearButton(wheel);
}

// The prototype title pages use big-font text with the pointer line pulsing.
static void menutext(int32_t x, int32_t y, const unsigned char *t, unsigned char s,
    short cursor)
{
    int glyph_advance;
    /* The byte shade is widened after the dimension-mode check. */
    unsigned char shade;
    short base_shade;
    short ac;
    short start_x;

    if (ps[0].dimensionmode == 2) return;
    start_x = x;
    shade = s;
    base_shade = shade;
    while (*t) {
        if (*t == '\n') {
            x = start_x;
            y += 16;
            ++t;
            continue;
        }
        if (klabs(y - cursor + 8) < 8) {
            shade = next_text_shade();
            if (menu_drag) shade -= 4;
        }
        else shade = base_shade;
        if (*t == ' ') {
            x += 5;
            ++t;
            continue;
        }
        if (*t >= '0' && *t <= '9') ac = *t + 101;
        if (*t >= 'a' && *t <= 'z') {
            int32_t glyph = *t;
            ac = glyph + 26;
        }
        if (*t >= 'A' && *t <= 'Z') ac = *t + 32;
        overwritesprite(x, y, ac, (unsigned char)shade, 0,
            sector[ps[screenpeek].cursectnum].floorpal);
        /* COMPILER_STEERED: the advance is staged in its own local (search, 2026-11-28). */
        glyph_advance = tilesiz[ac].x + 1;
        x += glyph_advance;
        ++t;
    }
}

// A headless recording can open these prototype pages through the recorded
// F1?F3 command bits. Preserve their original draws and shade/zoom updates.
void menus()
{
    auto const page = current_menu & 127;
    if (page != 10 && page != 20 && page != 50)
        return;

    if (!(current_menu & 128))
    {
        current_menu |= 128;
        menu_mouse = 0;
        menu_x = 160;
        menu_y = 100;
        menu_zoom = 0;
    }

    short tile = 615;
    const unsigned char *text = textBytes("Back");
    if (page == 20)
    {
        if (syncbits[0] & SB_JUMP) gametext(10, 100, "Jump", 0);
        if (syncbits[0] & SB_CROUCH) gametext(10, 115, "Duck", 0);
        if (syncbits[0] & SB_FIRE) gametext(10, 130, "Shoot", 0);
        if (syncbits[0] & SB_UNUSED3) gametext(10, 145, "Open", 0);
    }
    else
    {
        tile = page == 10 ? 613 : 1137;
        text = textBytes("empty\nempty\nempty\nempty\nempty\nempty\nempty\nempty\nBack");
    }

    menu_zoom = min(8192, menu_zoom + 348);
    rotatesprite(160 << 16, (40 - tilesiz[tile].y / 2 - 8) << 16,
                 (int32_t(menu_zoom) << 3) - 4096, menu_zoom, tile);
    menutext(100, 40, text, 4, menu_y);
    ld_menu_update_cursor(614);
}

bool ld_live_menu_fullscreen()
{
    return Menu_Fullscreen();
}

void ld_draw_live_menus(uint32_t now)
{
    M_DisplayMenus(now);
}

// This function MUST NOT RECURSE. That is why Menu_Run is separate.
void M_DisplayMenus(uint32_t now)
{
    if (!(ps[myconnectindex].gm & MODE_MENU))
        return;

    menuClock = now;
    if (pagePending && current_menu == legacyMenu(g_currentMenu))
    {
        current_menu |= 128;
        menuStart = now;
    }
    else if (!(current_menu & 128))
    {
        if (current_menu == 0)
            Menu_Open(myconnectindex);
        else
        {
            if (current_menu == 50)
                M_SAVE.currentEntry = 3;
            if (current_menu == 10)
                M_LOAD.currentEntry = 3;
            for (auto const &menu : Menus)
                if (legacyMenu(menu.menuID) == current_menu)
                {
                    Menu_Change(menu.menuID);
                    break;
                }
        }
    }
    pagePending = false;
    menuShade = ld_text_shade(((menuClock - menuStart) / LD_LIVE_TICS + 1) * 128);

    bool const mousestatus = mouseReadAbs(&m_mousepos, &g_mouseAbs);
    if (mousestatus && g_mouseClickState == MOUSE_PRESSED)
    {
        m_mousedownpos = m_mousepos;
        mousePressed = true;
    }
    bool const released = clickPending;
    clickPending = mousestatus && g_mouseClickState == MOUSE_RELEASED && mousePressed;
    if (g_mouseClickState == MOUSE_RELEASED)
        g_mouseClickState = MOUSE_IDLE;
    if (released && mousestatus)
        g_mouseClickState = MOUSE_RELEASED;
    menuMouse = mousestatus && (m_mousepos.x != m_prevmousepos.x || m_mousepos.y != m_prevmousepos.y ||
                               g_mouseClickState != MOUSE_IDLE || MOUSEACTIVECONDITION);
    if (menuMouse && !MOUSEACTIVECONDITION)
    {
        m_mousewake_watchpoint = 1;
        m_mouselastactivity = totalclock;
    }

    mouseReturn = ld_menu_right_released();
    m_mousecaught = mouseReturn;
    menuKeyboardUsed = false;
    if (appactive && !(osd && (osd->flags & OSD_CAPTURE)))
    {
        auto const *menu = m_currentMenu->type == Menu ? static_cast<MenuMenu_t *>(m_currentMenu->object) : nullptr;
        bool const textInput = m_currentMenu->type == FileSelect || m_currentMenu->type == Verify ||
            (menu && Menu_DetermineSpecialState(menu->entrylist[menu->currentEntry]));
        if (!textInput && Menu_TakeKey(MenuKey::Quit))
            ps[myconnectindex].gm = MODE_END;
        else
            Menu_RunInput(m_currentMenu);
    }
    if (menuKeyboardUsed)
    {
        menuMouse = false;
        m_mouselastactivity = totalclock - M_MOUSETIMEOUT;
    }

    if (ps[myconnectindex].gm & MODE_MENU)
    {
        if (Menu_Fullscreen())
            videoClearScreen(0);
        Menu_Run(m_currentMenu, { 0, 0 });
    }

    if (mousestatus)
    {
        if (mouseAdvanceClickState() || m_mousepos.x != m_prevmousepos.x || m_mousepos.y != m_prevmousepos.y)
        {
            m_prevmousepos = m_mousepos;
            if (!menuKeyboardUsed)
                m_mouselastactivity = totalclock;
        }
        if (MOUSEACTIVECONDITION && (ps[myconnectindex].gm & MODE_MENU))
        {
            int const sectnum = ps[screenpeek].cursectnum;
            int const pal = sectnum >= 0 && sector[sectnum].floorpal != 0 ? sector[sectnum].floorpal : ps[screenpeek].palookup;
            Menu_Sprite(m_mousepos.x, m_mousepos.y, 65536, SELECTDIR, menuShade, pal, 0, ydim - 1, true);
        }
    }
    else
    {
        m_mouselastactivity = totalclock - M_MOUSETIMEOUT;
        g_mouseClickState = MOUSE_IDLE;
    }
    if (g_mouseClickState == MOUSE_IDLE)
        mousePressed = false;
    m_mousewake_watchpoint = 0;
    m_menuchange_watchpoint = 0;
    menuWheel = 0;
}

void Menu_Open(uint8_t playerID)
{
    mouseLockToWindow(0);
    g_mouseClickState = MOUSE_IDLE;
    m_prevmousepos = {};
    mouseReadAbs(&m_prevmousepos, &g_mouseAbs);
    m_mousedownpos = m_prevmousepos;
    mousePressed = false;
    clickPending = pagePending = false;
    m_mouselastactivity = totalclock - M_MOUSETIMEOUT;
    ps[playerID].gm |= MODE_MENU;
    M_MAIN.currentEntry = M_MAIN_INGAME.currentEntry = 3;
    M_EPISODE.currentEntry = M_SKILL.currentEntry = 3;
    Menu_Change(MENU_MAIN);
}

void Menu_ShowMapError(const char *filename, const char *reason)
{
    Bsnprintf(slotError, sizeof(slotError), "Unable to load %.40s: %s.", filename, reason);
}

void Menu_Close(uint8_t playerID)
{
    if (ps[playerID].gm & MODE_GAME)
    {
        ps[playerID].gm &= ~MODE_MENU;
        mouseLockToWindow(1);
    }
    else if (g_currentMenu == MENU_MAIN)
        ps[playerID].gm = MODE_END;
    else
    {
        ps[playerID].gm &= ~MODE_MENU;
        mouseLockToWindow(1);
    }
    current_menu = 0;
}

bool Menu_Fullscreen()
{
    if (!(current_menu & 128))
        return current_menu == 20 || current_menu == 40 || current_menu == 60;
    switch (g_currentMenu)
    {
        case MENU_MAIN:
        case MENU_MAIN_INGAME:
        case MENU_EPISODE:
        case MENU_SKILL:
        case MENU_OPTIONS:
        case MENU_LOAD:
        case MENU_SAVE:
            return false;
        default:
            return true;
    }
}
} // namespace lameduke
