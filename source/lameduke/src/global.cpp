#include "engine_1994.h"

#include "actor_state.h"
#include "gameexec.h"
#include "gamestructures.h"
#include "global.h"
#include "sector.h"
#include "text.h"

namespace lameduke
{

int32_t msx[1024];
int32_t msy[1024];
char tempbuf[1024];
struct animwalltype animwall[256];

int16_t animatesect[LD_ANIMATION_CAPACITY];
int32_t animategoal[LD_ANIMATION_CAPACITY];
struct user_defs ud;

char bootleg_cache[300000];
struct player_struct ps[17];
int32_t hittype[4096][5];
unsigned char typemessage[80];
short numanimwalls;

struct sound_file sound_file_table[39];
unsigned char music_buffer[40000];
int32_t vel;
int32_t svel;
int32_t angvel;
int32_t lockclock;
short randomstash;
short neartagsprite;
short neartagsector;
short neartagwall;

signed char recsyncvel[16384];
int32_t neartaghitdist;

int32_t recsyncbits[16384];
unsigned char recsynctics[16384];
ld_con_ref ld_con_emission;
int32_t reccnt;
int32_t animatecnt;
uint32_t syncbits[17];
uint32_t osyncbits[17];
int32_t recstat;
int32_t current_menu;
short menu_drag;
short menu_x;
short menu_y;

signed char recsyncsvel[16384];
signed char recsyncangvel[16384];
int32_t animatevel[LD_ANIMATION_CAPACITY];
int32_t script[LD_CON_SCRIPT_WORDS];
char playerreadyflag[16];
ld_quote_source user_quote_source;
short menu_mouse;
short menu_previous_buttons;
unsigned char typemessageleng;

ld_con_ref ld_con_actor_roots[LD_CON_ACTOR_TILES];
ld_con_ref ld_con_compiling_actor;
short screenpeek;
short user_quote_time;
short hudpulse;
short menu_zoom;
unsigned char level_tick_state;
unsigned char synctics;

char music_fn[LD_MUSIC_EPISODES][LD_MUSIC_LEVELS][LD_MUSIC_NAME_BYTES];
ld_con_ref ld_con_instruction;
char *textptr;
int32_t labelcnt;
char *label;
char env_music_fn[LD_MUSIC_ENVIRONMENT][LD_MUSIC_NAME_BYTES];
short camsprite;
signed char syncvel[17];
signed char osyncvel[17];
signed char syncsvel[17];
signed char osyncsvel[17];
signed char syncangvel[17];
signed char osyncangvel[17];
struct sound_voice sound_voices[39];
unsigned char warning;
unsigned char error;
char killit_flag;

/* Default score records match the trailing fields of USERDEFS.TMP. */
char score_names[12][33] = {
    "It only looks painful!",
    "It's fun to kill things.",
    "I like blood and guts.",
    "",
    "Call Toll Free.",
    "1-800-GAME123; that's a",
    "one-eight-hundred GAME 123.",
    "",
    " \"To be the best,",
    "  order the rest.\"",
    "",
    ""
};

int32_t high_scores[12] = { 8675309, 131072, 40961, 666, 69, 4 };

char fta_quotes[13][32] = {
    "She's tougher than she looks!",
    "Go get the gun.",
    "The reactor must be destroyed!",
    "Enemy ALERT!!!",
    "The door is unlocked...",
    "The door is locked...",
    "Cola increases health.",
    "It's CRASHINGING!!!!!",
    "Shutting airlock bay doors.",
    "You found a secret room..!",
    "Pintched by the doors!",
    "ALL DOORS UNLOCKED!!!",
    "Falling to your bloody death."
};

/* US PC set-1 printable keys, with zero entries for non-text keys. */
unsigned char scantoasc[128] =
    "\0\0" "1234567890-=" "\0\0"                 /* 00-0f */
    "qwertyuiop[]" "\0\0" "as"                    /* 10-1f */
    "dfghjkl;'\x60" "\0" "\\zxcv"                  /* 20-2f */
    "bnm,./\0*\0 " "\0\0\0\0\0\0"                  /* 30-3f */
    "\0\0\0\0\0\0\0" "789-456+1"                   /* 40-4f */
    "230.";                                       /* 50-53 */

unsigned char scantoascwithshift[128] =
    "\0\0" "!@#$%^&*()_+" "\0\0"                 /* 00-0f */
    "QWERTYUIOP{}" "\0\0" "AS"                    /* 10-1f */
    "DFGHJKL:\"~" "\0" "|ZXCV"                     /* 20-2f */
    "BNM<>?\0*\0 " "\0\0\0\0\0\0"                  /* 30-3f */
    "\0\0\0\0\0\0\0" "789-456+1"                   /* 40-4f */
    "230.";                                       /* 50-53 */

} // namespace lameduke
