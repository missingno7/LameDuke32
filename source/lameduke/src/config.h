#pragma once

#include "compat.h"
#include "control.h"
#include "joystick.h"

namespace lameduke
{

struct FrontendConfig
{
    char content[BMAX_PATH] = ".";
    int32_t width = 1280, height = 720, depth = 8, fullscreen = 0;
    int32_t showLauncher = 0;
    int32_t effects = 1, music = 1, effectsVolume = 255, musicVolume = 255;
    int32_t mixRate = 44100, channels = 2;
    int32_t mouse = 1, controller = 1, mouseSensitivity = 128;
    int32_t visibility = 13, brightness = 1;
};

extern FrontendConfig gSetup;

bool CONFIG_SetUserDirectory(const char *directory);
const char *CONFIG_UserDirectory();
bool CONFIG_ReadSetup();
void CONFIG_ImportLegacy(const char *assets);
void CONFIG_WriteSetup();
void CONFIG_ApplyControls();
void CONFIG_RegisterCvars();
void CONFIG_ApplyGameSettings();
void CONFIG_CaptureGameSettings();
int CONFIG_FunctionNameToNum(const char *name);
const char *CONFIG_FunctionNumToName(int function);
void CONFIG_MapKey(int function, kb_scancode primary, kb_scancode secondary);

int runFrontend(int argc, const char *const *argv);
bool frontendSetVideoMode(int width, int height, int depth, int fullscreen);
void frontendSyncVideoMode();
bool frontendReady();

void S_Startup();
void S_Shutdown();
void S_Restart();
void S_Poll();
void S_ApplyVolume();

}
