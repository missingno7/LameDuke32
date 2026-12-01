#pragma once

#include "view.h"

namespace lameduke
{
extern unsigned char logicalArt, lavaEvolved;
int G_ArtResident(short tile);
void G_MarkLogicalArt(short tile);
void G_ReadLogicalArt(short tile, void *pixels);
enum { LD_LAVA_SIZE = 128, LD_LAVA_FIELD_BYTES = 130 * 130 };
typedef struct {
    int32_t phase;
    unsigned char evolved, field[LD_LAVA_FIELD_BYTES];
} LavaView;
void G_UpdateLava(void);
void G_SnapshotLava(LavaView *view);
void G_DrawLava(const LavaView *view);

void G_UpdateViewVisibility(const ViewVisibility *seen);
void G_MarkTileUsed(int32_t tile);
void G_ClearTileFeed(void);
void G_UpdateVisibleSprites(short angle, const VisibleSprites *view);
void G_UpdateSpritePalettes(const char *palettes, int32_t count);

int32_t G_ViewEffectClock(void);
short G_UpdateCameraHorizon(short camera);
short G_UpdateCameraScreen(short screen, short player);
void G_UpdateWallEffect(short index);
void G_StepLava(unsigned char *tile);
void G_UpdateUserQuote(void);
void G_UpdatePlayerQuote(short player);
short G_UpdateHudPulse(void);
short G_UpdatePauseSign(void);
void G_UpdateWeaponVisibility(int flash);
void G_RequestEffectSound(short number, short source);
void G_StartEffectSound(short number, short source, int32_t voice,
                                    int32_t x, int32_t y, int32_t z);
void G_FinishEffectSound(int32_t number);
void initlava();
extern int32_t lavanumdrops, lavanumframes;
extern int32_t lavadropx[16], lavadropy[16], lavadropsiz[16];
extern unsigned char lavabakpic[LD_LAVA_FIELD_BYTES];
} // namespace lameduke
