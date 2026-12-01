#pragma once

namespace lameduke
{

void ld_finish_enterlevel(unsigned char mode);
bool ld_bonus_active();
bool ld_bonus_frame(bool confirm);
bool ld_live_menu_fullscreen();
void ld_draw_live_menus(uint32_t now);
void ld_game_start_from_menu(unsigned char skill);

#define LD_GAME_FUNCTIONS(X) \
    X(Move_Forward) X(Move_Backward) X(Turn_Left) X(Turn_Right) \
    X(Strafe) X(Strafe_Left) X(Strafe_Right) X(Run) \
    X(Jump) X(Crouch) X(Fire) X(Open) \
    X(Weapon_1) X(Weapon_2) X(Weapon_3) X(Weapon_4) X(Weapon_5) X(Weapon_6) \
    X(Look_Up) X(Look_Down) X(Look_Left) X(Look_Right) X(Center_View) \
    X(Inventory) X(Map) X(Enlarge_Screen) X(Shrink_Screen) X(Pause) X(Holster_Weapon) \
    X(Knuckles) X(Steroids) X(Shield) X(Scuba) X(Holo_Duke) X(Jetpack) \
    X(Debug_Doors) X(Debug_Toggle) X(Debug_Warp) X(Quick_Save) \
    X(Brightness) X(Visibility) X(Toggle_Sound) X(Toggle_Music) \
    X(Send_Message) X(View_Player) X(Screenshot) X(Menu) X(Show_Console) X(Mouse_Aiming) X(AutoRun) \
    X(Next_Weapon) X(Previous_Weapon) X(Quick_Load)

enum GameFunction
{
#define LD_ENUM(name) gamefunc_ ## name,
    LD_GAME_FUNCTIONS(LD_ENUM)
#undef LD_ENUM
    NUMGAMEFUNCTIONS
};

constexpr const char *gamefunctions[] = {
#define LD_NAME(name) #name,
    LD_GAME_FUNCTIONS(LD_NAME)
#undef LD_NAME
};
#undef LD_GAME_FUNCTIONS

static_assert(NUMGAMEFUNCTIONS <= 64, "MACT game functions must fit in the button state");
} // namespace lameduke
