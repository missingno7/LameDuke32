#ifndef LAMEDUKE_NATIVE_GAME_H
#define LAMEDUKE_NATIVE_GAME_H

#include <stdint.h>

/* Native integration entry points around the original simulation and renderer. */
int ld_game_init(void);
void ld_game_start(uint8_t episode, uint8_t level, uint8_t skill);
void ld_game_start_demo(uint8_t episode, uint8_t level, uint8_t skill,
                        uint32_t input_count);
void ld_game_render_frame(void);
void ld_game_demo_iteration(void);
void ld_game_simulate_step(const uint8_t input[8]);
void ld_game_timer_tick(void);
void ld_game_reset_mouse(void);
int ld_game_live_frame(void);
void ld_game_begin_attract(void);
int ld_game_attract_active(void);
int ld_game_attract_frame(void);
extern volatile int ld_live_script_enabled;
void ld_live_script_advance(unsigned ticks);

#endif
