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

#ifndef __config_h__
#define __config_h__

#include "compat.h"

#include "control.h"
#include "function.h"
#include "joystick.h"
#include "keyboard.h"

namespace lameduke
{

#define kMaxGameFuncLen     64

// KEEPINSYNC mact/include/_control.h, build/src/sdlayer.cpp
#define MAXJOYBUTTONS 32
#define MAXJOYBUTTONSANDHATS (MAXJOYBUTTONS+4)

// KEEPINSYNC mact/include/_control.h, build/src/sdlayer.cpp
#define MAXJOYAXES 9

// default joystick settings
#define DEFAULTJOYSTICKANALOGUESCALE        65536
#define DEFAULTJOYSTICKANALOGUEDEAD         1000
#define DEFAULTJOYSTICKANALOGUESATURATE     9500

typedef struct {
    int32_t usejoystick;
    int32_t usemouse;
    int32_t fullscreen;
    int32_t xdim;
    int32_t ydim;
    int32_t bpp;
    int32_t forcesetup;
    int32_t noautoload;
    char content[BMAX_PATH];
    char defFile[BMAX_PATH];
    int32_t effects, music, effectsVolume, musicVolume;
    int32_t mixRate, channels, voices, musicDevice;
    int32_t mouseSensitivity, visibility, brightness;
} ud_setup_t;

#define kSetupFilename  "lameduke32.cfg"
#define kSettingsFilename "lameduke32_cvars.cfg"

bool CONFIG_SetUserDirectory(const char *directory);
const char *CONFIG_UserDirectory();
int CONFIG_ReadSetup();
void CONFIG_ImportLegacy(const char *assets);
void CONFIG_WriteSetup();
bool SetupInput();
void CONFIG_ResetJoystick();
void CONFIG_ApplyGameSettings();
void CONFIG_CaptureGameSettings();

extern ud_setup_t gSetup;

// JBF 20031211: Store the input settings because
// (currently) mact can't regurgitate them
extern int32_t MouseFunctions[MAXMOUSEBUTTONS][2];
extern int32_t JoystickFunctions[MAXJOYBUTTONSANDHATS][2];
extern int32_t JoystickDigitalFunctions[MAXJOYAXES][2];
extern int32_t JoystickAnalogueAxes[MAXJOYAXES];
extern int32_t JoystickAnalogueScale[MAXJOYAXES];
extern int32_t JoystickAnalogueInvert[MAXJOYAXES];
extern int32_t JoystickAnalogueDead[MAXJOYAXES];
extern int32_t JoystickAnalogueSaturate[MAXJOYAXES];
extern kb_scancode KeyboardKeys[NUMGAMEFUNCTIONS][2];

void CONFIG_SetDefaultKeys(const char (*keyptr)[kMaxGameFuncLen]);
void CONFIG_MapKey(int which, kb_scancode key1, kb_scancode key2);
bool CONFIG_UsesLegacyMovementKeys(GameFunction function);
int32_t CONFIG_FunctionNameToNum(const char* func);

bool frontendSetVideoMode(int width, int height, int depth, int fullscreen);
void frontendSyncVideoMode();
bool frontendReady();

void S_Startup();
void S_Shutdown();
void S_Restart();
void S_Poll();
void S_ApplyVolume();

}

#endif
