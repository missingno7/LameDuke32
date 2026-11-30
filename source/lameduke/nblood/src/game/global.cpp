#include "game_engine.h"

namespace lameduke
{
/* GLOBAL: the code-less object that defines the game's shared data.

   Evidence (build/workers/dataown/OWNERSHIP.md): one _BSS contribution spans 2:0ac70-a57c3 in a single
   Watcom 9.5b size-bucket sequence (8-multiples, 4-multiples, 130, 2, odd, 1) that interleaves storage used by
   GAME, SECTOR, PLAYER, ACTORS, SOUNDS, MENUES and GAMEDEF; its initialised _DATA (2:023dc-02838) follows
   PLAYER's and precedes SOUNDS'. No code-bearing unit can own both. Duke Nukem 3D 1.5 keeps the same kind of
   storage in its code-less GLOBAL.C. The file name is a HYPOTHESIS.

   The record layouts come from src/game/records.h; struct tags take no symbol slots. The declaration order
   below is COMPILER_STEERED: it places each hash-ascending run of the oracle order on its own 22-slot symbol
   page, and real game prototypes fill the pages (build/workers/dataown/gen_global.py). Names marked unref_
   have no reference in the executable. */

#include "records.h"
#include "ld_con_ref.h"
#include "ld_animation.h"

/* symbol page 1 */
int32_t msx[1024];
int32_t msy[1024];
char tempbuf[1024];
struct animwalltype animwall[256];

/* symbol page 2 */
int16_t animatesect[LD_ANIMATION_CAPACITY];
int32_t animategoal[LD_ANIMATION_CAPACITY];
struct user_defs ud;

/* symbol page 3 */
char bootleg_cache[300000];
struct player_struct ps[17];
/* Keep the historical page order: an ownerless HEAVYHBOMB reads
 * hittype[-1][0], which aliases the tail of ps[16] as in the original. */
int32_t hittype[4096][5];
unsigned char typemessage[80];
char unref_9d430[16384];
short numanimwalls;
struct menu menu_main;

/* symbol page 4 */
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
struct menu menu_episode;

/* symbol page 5 */
signed char recsyncvel[16384];
int32_t neartaghitdist;
short unref_a539e;
struct menu menu_skill;
struct menu menu_instructions;
struct menu menu_options;
struct menu unref_a5778;

/* symbol page 6 */
int32_t recsyncbits[16384];
unsigned char recsynctics[16384];
ld_con_ref ld_con_emission;
int32_t reccnt;
int32_t animatecnt;
uint32_t syncbits[17];
uint32_t osyncbits[17];
int32_t recstat;
struct fx_device fx_device;
int32_t current_menu;
short menu_drag;
short menu_x;
short menu_y;
struct menu menu_pause;

extern void update_ripple_tile(int32_t tile_address);

/* symbol page 7 */
signed char recsyncsvel[16384];
signed char recsyncangvel[16384];
int32_t animatevel[LD_ANIMATION_CAPACITY];
int32_t script[LD_CON_SCRIPT_WORDS];
char playerreadyflag[16];
ld_quote_source user_quote_source;
short menu_mouse;
short menu_previous_buttons;
struct menu menu_load;
unsigned char typemessageleng;

/* symbol page 8 */
ld_con_ref ld_con_actor_roots[LD_CON_ACTOR_TILES];
char output_path[80];
ld_con_ref ld_con_compiling_actor;
short screenpeek;
short user_quote_time;
short hudpulse;
short menu_zoom;
struct menu menu_ordering;
struct menu menu_save;
unsigned char level_tick_state;
unsigned char synctics;

/* symbol page 9 */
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
struct menu menu_scores;
struct sound_voice sound_voices[39];
unsigned char warning;
unsigned char error;
char killit_flag;

#ifndef LAMEDUKE_NATIVE
extern int32_t FX_SetVolume(int32_t volume);
#endif

/* Initialised shared data, 2:023dc-02838, in definition order. The score block equals the two trailing
   parts of the supplied USERDEFS.TMP. */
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
