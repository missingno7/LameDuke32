#ifndef LAMEDUKE_LD_SAVEGAME_H
#define LAMEDUKE_LD_SAVEGAME_H

enum { LD_SAVEGAME_VERSION = 2, LD_SAVEGAME_SLOTS = 8 };

/* Slots are numbered 0 through 7. Empty error text means success. */
int ld_savegame_write(unsigned slot);
int ld_savegame_read(unsigned slot);
const char *ld_savegame_error(void);

#endif
