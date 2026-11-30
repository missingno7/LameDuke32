#pragma once

#include "gamefunc.h"

namespace lameduke
{
void ld_input_defaults();
void ld_input_clear();
void ld_input_poll();
void ld_input_sample(short player);
void ld_input_local_keys(bool inGame);
bool ld_input_take_action(GameFunction function);

enum class MenuKey { Up, Down, Left, Right, PageUp, PageDown, Accept, Back, Quit };
bool ld_menu_take_key(MenuKey key);
void ld_menu_update_cursor(short tile);
} // namespace lameduke
