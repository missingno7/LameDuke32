#pragma once

// TODO(cp2-merge): Replace this list with the loop lane's gamefunc.h.
#if __has_include("gamefunc.h")
#include "gamefunc.h"
#else
namespace lameduke
{
#define LD_GAMEFUNCS(F) \
    F(Move_Forward) F(Move_Backward) F(Turn_Left) F(Turn_Right) F(Strafe) \
    F(Fire) F(Open) F(Run) F(Jump) F(Crouch) F(Look_Up) F(Look_Down) \
    F(Strafe_Left) F(Strafe_Right) F(Look_Left) F(Look_Right) F(Center_View) \
    F(Weapon_1) F(Weapon_2) F(Weapon_3) F(Weapon_4) F(Weapon_5) F(Weapon_6) \
    F(Inventory) F(Steroids) F(Shield) F(Scuba) F(Holo_Duke) F(Jetpack) \
    F(Map) F(Shrink_Screen) F(Enlarge_Screen) F(Send_Message) F(View_Player) F(Holster_Weapon) \
    F(Pause) F(Knuckles) F(Debug_Doors) F(Debug_Toggle) F(Debug_Warp) F(Reserved_F6) \
    F(Brightness) F(Visibility) F(Toggle_Sound) F(Toggle_Music) F(Screenshot) F(Menu) F(Show_Console)
#define LD_ENUM(name) gamefunc_##name,
enum { LD_GAMEFUNCS(LD_ENUM) NUMGAMEFUNCTIONS };
#undef LD_ENUM
#define LD_NAME(name) #name,
constexpr const char *gamefunctions[] = { LD_GAMEFUNCS(LD_NAME) };
#undef LD_NAME
#undef LD_GAMEFUNCS
}
#endif
