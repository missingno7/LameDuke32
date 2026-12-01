#pragma once

#include <cstdint>

namespace lameduke
{
enum { LD_SAVEGAME_VERSION = 3, LD_SAVEGAME_MANUAL_SLOTS = 8,
       LD_SAVEGAME_QUICK = LD_SAVEGAME_MANUAL_SLOTS, LD_SAVEGAME_AUTO, LD_SAVEGAME_SLOTS,
       LD_SAVE_THUMB_WIDTH = 320, LD_SAVE_THUMB_HEIGHT = 200,
       LD_SAVE_THUMB_BYTES = LD_SAVE_THUMB_WIDTH * LD_SAVE_THUMB_HEIGHT };

/* Slots are numbered 0 through 7. Empty error text means success. */
int G_SaveGame(unsigned slot);
int G_SaveGamePreview(unsigned slot, const uint8_t *thumbnail);
int G_LoadGame(unsigned slot);
extern int32_t cl_autosave;
const char *saveGameError(void);

enum SaveSlotStatus { LD_SLOT_EMPTY, LD_SLOT_VALID, LD_SLOT_INVALID };
struct SaveGameMetadata
{
    unsigned episode, level;
    char time[24];
    bool hasThumbnail;
};
SaveSlotStatus G_GetSaveSlotMetadata(unsigned slot, SaveGameMetadata *metadata,
                                                  uint8_t *thumbnail = nullptr);
} // namespace lameduke
