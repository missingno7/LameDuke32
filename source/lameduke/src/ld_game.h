#pragma once

int ld_game_init();
int lameduke_run_game();
void ld_enable_smoke_test();
void ld_game_start(uint8_t episode, uint8_t level, uint8_t skill);
void ld_game_reset_restored_view();
void ld_game_play_demo(int slot);
bool ld_game_live_singleplayer();
bool ld_cheat_noclip();
void ld_cheat_refresh_god();
void ld_game_board_load_failed(const char *filename, const char *reason);
void ld_game_start_demo(uint8_t episode, uint8_t level, uint8_t skill, uint32_t input_count);
void ld_game_demo_iteration();
void ld_game_set_demo_smoothratio(int ratio);
void ld_game_simulate_step(const uint8_t input[8]);
void ld_game_render_frame();
