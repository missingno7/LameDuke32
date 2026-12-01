#pragma once

#include "fix16.h"
#include "gamefunc.h"
#include "ld_clock.h"

namespace lameduke
{
constexpr unsigned LD_LIVE_TICS = LD_CLOCK_HZ / 30;

// Live mouse input has its own precision. The DOS command lanes are byte sized.
struct MouseViewInput
{
    fix16_t q16avel, q16horz;
};

extern int32_t MouseBias, aimmode;
extern bool ld_input_classic_keys;

void ld_input_clear();
void ld_input_start();
void ld_input_stop();
void ld_input_script_ticks(unsigned ticks);
void ld_input_set_movement(bool active);
void ld_input_register_key_defaults();
void ld_input_poll();
void ld_input_latch_wheel();
void ld_input_sample(short player);
bool ld_input_keyboard_confirm();
void ld_input_score_name(unsigned char *name, unsigned char &length, unsigned limit);
MouseViewInput ld_input_take_mouse_view(short player);
MouseViewInput ld_input_preview_mouse();
bool ld_input_mouse_aiming();
fix16_t ld_player_mouse_yaw_remainder(short player);
fix16_t ld_player_preview_pitch(short player, fix16_t pitchDelta);
void ld_reset_mouse_view();
void ld_input_local_keys(bool inGame);
bool ld_input_take_action(GameFunction function);
void ld_input_show_quote(const char *text);
void ld_input_draw_quote();

enum class MenuKey { Up, Down, Left, Right, PageUp, PageDown, Accept, Back, Quit };
bool ld_menu_take_key(MenuKey key);
bool ld_menu_right_released();
void ld_menu_update_cursor(short tile, short shade = -1);
} // namespace lameduke
