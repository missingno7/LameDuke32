#ifndef LAMEDUKE_LD_SAVEGAME_H
#define LAMEDUKE_LD_SAVEGAME_H

enum { LD_SAVEGAME_VERSION = 3, LD_SAVEGAME_SLOTS = 8,
       LD_SAVE_THUMB_WIDTH = 320, LD_SAVE_THUMB_HEIGHT = 200,
       LD_SAVE_THUMB_BYTES = LD_SAVE_THUMB_WIDTH * LD_SAVE_THUMB_HEIGHT };

/* Slots are numbered 0 through 7. Empty error text means success. */
int ld_savegame_write(unsigned slot);
int ld_savegame_write_preview(unsigned slot, const uint8_t *thumbnail);
int ld_savegame_read(unsigned slot);
const char *ld_savegame_error(void);

enum ld_savegame_slot_status { LD_SLOT_EMPTY, LD_SLOT_VALID, LD_SLOT_INVALID };
struct ld_savegame_metadata
{
    unsigned episode, level;
    char time[24];
    bool hasThumbnail;
};
ld_savegame_slot_status ld_savegame_slot_metadata(unsigned slot, ld_savegame_metadata *metadata,
                                                  uint8_t *thumbnail = nullptr);

#endif
