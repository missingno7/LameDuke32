#pragma once

#include <cstdint>

namespace lameduke
{
// The historical timer pulse rate also drives logical voice durations.
constexpr unsigned LD_CLOCK_HZ = 120;

int G_Init();
int G_RunGame();
void G_EnableSmokeTest();
void G_StartGame(uint8_t episode, uint8_t level, uint8_t skill);
void G_ResetRestoredView();
void G_PlayDemo(int slot);
bool G_IsLiveSinglePlayer();
bool G_ToggleNoClip();
void G_RefreshGodMode();
void G_ShowBoardLoadError(const char *filename, const char *reason);
void G_StartReplayLevel(uint8_t episode, uint8_t level, uint8_t skill, uint32_t input_count);
void G_ReplayIteration();
void G_SetDemoSmoothRatio(int ratio);
void G_SimulateReplayStep(const uint8_t input[8]);
void G_RenderReplayFrame();
void G_FinishEnterLevel(unsigned char mode);
bool G_BonusActive();
bool G_DrawBonusFrame(bool confirm);
void G_StartNewGame(unsigned char skill);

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
int32_t G_TextShade(unsigned phase);
void G_DrawHighScores(short shade);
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
