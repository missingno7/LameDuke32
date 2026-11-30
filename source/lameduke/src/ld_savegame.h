#ifndef LAMEDUKE_LD_SAVEGAME_H
#define LAMEDUKE_LD_SAVEGAME_H

enum { LD_SAVEGAME_VERSION = 2, LD_SAVEGAME_SLOTS = 8 };

/* Slots are numbered 0 through 7. Empty error text means success. */
int ld_savegame_write(unsigned slot);
int ld_savegame_read(unsigned slot);
const char *ld_savegame_error(void);

enum ld_savegame_slot_status { LD_SLOT_EMPTY, LD_SLOT_VALID, LD_SLOT_INVALID };
struct ld_savegame_metadata
{
    unsigned episode, level;
    char time[24];
};
ld_savegame_slot_status ld_savegame_slot_metadata(unsigned slot, ld_savegame_metadata *metadata);

#endif
