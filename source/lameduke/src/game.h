#pragma once

#include <cstdint>

namespace lameduke
{
// The historical timer pulse rate also drives logical voice durations.
constexpr unsigned LD_CLOCK_HZ = 120;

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
void ld_finish_enterlevel(unsigned char mode);
bool ld_bonus_active();
bool ld_bonus_frame(bool confirm);
void ld_game_start_from_menu(unsigned char skill);

extern volatile int ld_live_script_enabled;
extern uint32_t ld_live_script_time;
void ld_live_script_input();
extern short bonus_xy[3][16];

short EGS(short sect, int32_t x, int32_t y, int32_t z, unsigned char cstat, short picnum,
          signed char shade, unsigned char xrepeat, unsigned char yrepeat,
          short ang, short xvel, short zvel, short owner, signed char stat);
void FTA(short q);
short LocateTheLocator(short n, short sn);
void cacheit(void);
void cameratext(void);
void displaystatus(short snum);
void dobonus(void);
void domovethings(void);
void draw_pause_sign(void);
void gameexit(char *t);
void gamenumber(int32_t x, int32_t sy, int32_t n, unsigned char s);
void genspriteremaps(void);
void inittimer(void);
void keytimerstuff(void);
void loadplayer(char spot);
void lotsofglass(short i, short n);
void moveeffectors(void);
void movetransports(void);
void myos(short x, short y, short tilenum, unsigned char shade,
                      unsigned char orientation);
int32_t next_text_shade(void);
int32_t ld_text_shade(unsigned phase);
void ld_draw_high_scores(short shade);
void nonsharedkeys(void);
void numtext(int32_t x, int32_t sy, int32_t n, unsigned char s);
void numtext_fixed(int32_t x, int32_t y, int32_t n, unsigned char s);
void operatefta(short snum);
void read_userdefs(void);
void record(short snum);
void saveplayer(char spot);
unsigned char strget(short x, short y, unsigned char input_shade, unsigned char max_length);
void timerhandler(void);
void uninittimer(void);
void write_userdefs(void);
} // namespace lameduke
