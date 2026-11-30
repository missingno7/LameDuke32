#ifndef MENUES_H
#define MENUES_H

#include "records.h"

extern struct player_struct ps[17];

extern short screenpeek, myconnectindex;
extern short  pskyoff[], pskybits;
extern volatile unsigned char keystatus[256];

/* Build's original inline helper from the June 1994 PRAGMAS.H. */

/* Ken's 1994 copybuf (BUIL0422 ENGINE.C/BUILD.C, also buil1995 PRAGMAS.H) has no modify clause; movelava's
   register allocation depends on it (kengame worker). */

#endif
