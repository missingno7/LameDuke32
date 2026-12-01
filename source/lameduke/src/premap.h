#pragma once

#include <cstdint>

namespace lameduke
{

extern const char *userMapFile;
extern int32_t tempwallptr;

void enterlevel(unsigned char g);
unsigned char getscorename(short row, short shade);
void newgame(unsigned char vn, unsigned char ln, unsigned char sk);
short newscore(void);
void prelevel(void);
void render_camera_tile(int32_t x, int32_t y, int32_t z, short ang, short sect, short tilenume);
void render_mirror(short w);
void resetplayer(short snum);
void resetprestat(short snum);
void spawn(int32_t j, short pn);
} // namespace lameduke
