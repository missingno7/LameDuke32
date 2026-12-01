#pragma once

#include "fix16.h"
#include "function.h"
#include "game.h"

namespace lameduke
{
constexpr unsigned LD_LIVE_TICS = LD_CLOCK_HZ / 30;

// Live mouse input has its own precision. The DOS command lanes are byte sized.
struct MouseViewInput
{
    fix16_t q16avel, q16horz;
};

extern int32_t MouseBias, aimmode;
extern bool classicKeysEnabled;

void I_ClearInput();
void I_StartInput();
void I_StopInput();
void I_ScriptTicks(unsigned ticks);
void I_SetMovementEnabled(bool active);
void I_RegisterKeyDefaults();
void I_PollInput();
void I_LatchWheel();
void I_SampleInput(short player);
bool I_KeyboardConfirm();
void I_ReadScoreName(unsigned char *name, unsigned char &length, unsigned limit);
MouseViewInput I_TakeMouseView(short player);
MouseViewInput I_PreviewMouse();
bool I_MouseAiming();
fix16_t mouseYawRemainder(short player);
fix16_t P_PreviewPitch(short player, fix16_t pitchDelta);
void P_ResetMouseView();
void I_HandleLocalKeys(bool inGame);
bool I_TakeAction(GameFunction function);
void I_ShowInputQuote(const char *text);
void I_DrawInputQuote();

enum class MenuKey { Up, Down, Left, Right, PageUp, PageDown, Accept, Back, Quit };
bool M_TakeKey(MenuKey key);
bool M_RightButtonReleased();
void M_UpdateCursor(short tile, short shade = -1);
} // namespace lameduke
