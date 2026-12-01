#pragma once

#include "gamestructures.h"
#include "sector.h"

namespace lameduke
{
extern int32_t msx[1024];
extern int32_t msy[1024];
extern char tempbuf[1024];
extern struct animwalltype animwall[256];
extern int16_t animatesect[LD_ANIMATION_CAPACITY];
extern int32_t animategoal[LD_ANIMATION_CAPACITY];
extern struct user_defs ud;
extern char bootleg_cache[300000];
extern struct player_struct ps[17];
extern unsigned char typemessage[80];
extern short numanimwalls;
extern struct sound_file sound_file_table[39];
extern unsigned char music_buffer[40000];
extern int32_t vel;
extern int32_t svel;
extern int32_t angvel;
extern int32_t lockclock;
extern short randomstash;
extern short neartagsprite;
extern short neartagsector;
extern short neartagwall;
extern signed char recsyncvel[16384];
extern int32_t neartaghitdist;
extern int32_t recsyncbits[16384];
extern unsigned char recsynctics[16384];
extern int32_t reccnt;
extern int32_t animatecnt;
extern uint32_t syncbits[17];
extern uint32_t osyncbits[17];
extern int32_t recstat;
extern int32_t current_menu;
extern short menu_drag;
extern short menu_x;
extern short menu_y;
extern signed char recsyncsvel[16384];
extern signed char recsyncangvel[16384];
extern int32_t animatevel[LD_ANIMATION_CAPACITY];
extern char playerreadyflag[16];
extern ld_quote_source user_quote_source;
extern short menu_mouse;
extern short menu_previous_buttons;
extern unsigned char typemessageleng;
extern short screenpeek;
extern short user_quote_time;
extern short hudpulse;
extern short menu_zoom;
extern unsigned char level_tick_state;
extern unsigned char synctics;
extern char *textptr;
extern int32_t labelcnt;
extern char *label;
extern short camsprite;
extern signed char syncvel[17];
extern signed char osyncvel[17];
extern signed char syncsvel[17];
extern signed char osyncsvel[17];
extern signed char syncangvel[17];
extern signed char osyncangvel[17];
extern struct sound_voice sound_voices[39];
extern unsigned char warning;
extern unsigned char error;
extern char killit_flag;
extern char score_names[12][33];
extern int32_t high_scores[12];
extern char fta_quotes[13][32];
extern unsigned char scantoasc[128], scantoascwithshift[128];
} // namespace lameduke
