#pragma once

#include "fix16.h"
#include "gamefunc.h"

namespace lameduke
{
// Live mouse input has its own precision. The DOS command lanes are byte sized.
struct MouseViewInput
{
    fix16_t q16avel, q16horz;
};

extern int32_t MouseBias, aimmode;

void ld_input_clear();
void ld_input_poll();
void ld_input_sample(short player);
MouseViewInput ld_input_take_mouse_view(short player);
void ld_reset_mouse_view();
void ld_input_local_keys(bool inGame);
bool ld_input_take_action(GameFunction function);

enum class MenuKey { Up, Down, Left, Right, PageUp, PageDown, Accept, Back, Quit };
bool ld_menu_take_key(MenuKey key);
void ld_menu_update_cursor(short tile);
} // namespace lameduke
