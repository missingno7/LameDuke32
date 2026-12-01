#pragma once

#include "gamestructures.h"
#include "actor_state.h"
#include "gameexec.h"

namespace lameduke
{
#define LABELSIZE 64
#define MAXLABELS LD_CON_LABELS

enum con_opcode {
    CON_END, CON_ACTOR, CON_ADDBATTERYAMMO, CON_IFRND, CON_ENDA,
    CON_IFCANSEE, CON_IFHITWEAPON, CON_ACTION, CON_IFPDISTL, CON_IFPDISTG,
    CON_ELSE, CON_STRENGTH, CON_BREAK, CON_SHOOT, CON_ADDSCORE,
    CON_SOUND, CON_FALL, CON_STATE, CON_ENDS, CON_DEFINE,
    CON_LINECOMMENT, CON_NUKE, CON_KILLIT, CON_ADDWEAPON, CON_WEAPON,
    CON_ADDHEALTH, CON_IFDEAD, CON_IFSQUISHED, CON_CACTOR, CON_LBRACE,
    CON_RBRACE, CON_SPAWN, CON_MOVE, CON_IFWASWEAPON, CON_IFACTION,
    CON_IFACTIONCOUNT, CON_RESETACTIONCOUNT, CON_DEBRIS, CON_IFSKILL,
    CON_BLOCKCOMMENT, CON_CSTAT, CON_IFMOVE, CON_RESETPLAYER, CON_IFONWATER,
    CON_IFINWATER, CON_IFPLAYERSWEAPON, CON_IFMOVECOUNT, CON_RESETMOVECOUNT,
    CON_ADDINVENTORY, CON_ADDAMMO, CON_HITRADIUS, CON_IFP, CON_ADDRAMMO,
    CON_SINK, CON_MUSIC, CON_INCLUDE, CON_IFSTRENGTH, CON_BLOOD, CON_GUTS,
    CON_IFSPAWNEDBY, NUMKEYWORDS
};

/* CON's roles for the five scratch cells. Action and move references carry projected bits. */
enum actor_cell {
    ACTOR_MOVE_COUNT, ACTOR_MOVE_PTR, ACTOR_ACTION_COUNT,
    ACTOR_ACTION_FRAME, ACTOR_ACTION_PTR
};

extern char *last_used_text;
extern short line_number, total_lines, hit_sprite;
extern char parsing_state;
extern signed char brace_depth;
extern char *sound_names[39];
extern short cached_cansee;
extern unsigned char checking_ifelse;

void execute(short i, short p, int32_t x);
short furthestangle(short i, short angs);
short getincangle(short a, short na, short shift);
void getlabel(void);
char isaltok(char c);
char ispecial(char c);
int32_t keyword(void);
void loadefs(void);
void move_actor(short i, short p, int32_t x);
char parse(short i, short p, int32_t x);
char parsecommand(void);
void passone(void);
void transnum(void);
int32_t transword(void);
} // namespace lameduke
