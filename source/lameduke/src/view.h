#pragma once

#include "fix16.h"

namespace lameduke
{
extern int32_t r_interpolate;
extern int32_t fov, r_showfps, hud_stats, hud_scale, hud_statusbarmode, hud_showmapname;

void G_RegisterViewCvars();
int G_StatusBarTop();
void G_DrawHudText(short player, bool statusBar, double prepTime, double drawTime);
void G_UpdateInterpolations(short player);
void G_FinishInterpolations();
void G_ResetInterpolations();
void G_ResetSpriteInterpolation(short sprite);
void G_ResetActorInterpolation(short sprite);
void G_ResetPlayerInterpolation(short player);
void G_PrepareCameras();
void G_DrawInterpolatedView(short player, int ratio, fix16_t mouseYaw = 0, fix16_t mousePitch = -1,
                                  bool immediateYaw = false);
void G_RequestScreenshot();
bool G_CaptureThumbnail(uint8_t *pixels);

/* Classic traversal produces one record for rooms and one for masks. The
 * candidate list is visited in scan order, before the mask pass sorts it. */
enum { LD_VIEW_TILE_BYTES = 4096 / 8, LD_VIEW_WALL_BYTES = 8192 / 8,
       LD_VIEW_SPRITE_BYTES = 4096 / 8 };
typedef struct {
    unsigned char tiles[LD_VIEW_TILE_BYTES];
    unsigned char walls[LD_VIEW_WALL_BYTES];
    unsigned char sprites[LD_VIEW_SPRITE_BYTES];
} ViewVisibility;

typedef struct {
    const short *indices;
    int32_t count;
    short *picnums;
    char *palettes;
    unsigned char *flags;
} VisibleSprites;

/* A view keeps the inputs that render effects can change during this frame.
 * Geometry and actor data are read from the current simulation step. */
struct SpriteAppearance {
    short picnum;
    unsigned char flags;
    uint32_t generation;
};

typedef struct {
    int32_t x, y, z, horizon, clock;
    short angle, sector, target;
    SpriteAppearance appearance[4096];
    int32_t sprite_x[4096];
    ViewVisibility rooms, masks;
} ViewPass;

typedef enum {
    LD_UI_CENTER, LD_UI_BOTTOM, LD_UI_LEFT, LD_UI_RIGHT,
    LD_UI_BOTTOM_LEFT, LD_UI_BOTTOM_RIGHT
} UiAnchor;
void G_SetUiAnchor(UiAnchor anchor);

typedef enum { LD_OVERWRITE, LD_ROTATE } OverlayKind;
typedef struct {
    int32_t x, y, zoom;
    short tile, angle;
    signed char shade;
    unsigned char flags, palette;
    OverlayKind kind;
    UiAnchor anchor;
    bool weapon = false;
    bool status = false;
} OverlayDraw;

void G_SetWeaponOverlay(bool enabled);
void G_SetStatusOverlay(bool enabled);
void G_CaptureOverlay(OverlayDraw *commands, unsigned capacity);
unsigned G_EndOverlay(void);
void G_DrawOverlay(const OverlayDraw *commands, unsigned count);
void G_DrawViewOverlay(const OverlayDraw *commands, unsigned count,
                                const OverlayDraw *previous, unsigned previous_count, int ratio);
void G_RenderView(ViewPass *pass, int logical, int smoothratio = 65536, short player = -1,
                    int32_t mouseYaw = 0, int32_t mousePitch = -1, bool immediateYaw = false);
void G_SnapshotSprites(short angle, const VisibleSprites &view);

uint8_t ld_render_sprite_palette(short index, short sectnum);
void G_SetPresenting(int enabled);

int32_t G_GetViewPalette(void);
void G_SetViewPalette(int32_t palette);
typedef struct { int32_t left, top, right, bottom; } ViewWindow;
ViewWindow G_GetViewWindow(void);
void G_SetViewWindow(ViewWindow window);
void G_PresentViewPage(void);

void G_DrawPlayerHud(short player);
void G_DrawDemoHud(short player);
void G_DrawCameraIcon(int presented);
void G_FinishViewPage(int presented);
void G_SetViewHud(void (*update)(short));
void G_RunLogicalView(short player);
void G_DrawView(short player);
void G_UseLogicalTarget(int enabled);
ViewWindow G_ScaleViewWindow(ViewWindow window);
int G_DrawRequestedView(short player);
int G_CollectingView(void);
void G_GetReferenceWindow(short player, ViewWindow *window);
void G_CaptureCamera(int32_t x, int32_t y, int32_t z, short angle, short sector, short tile);

VisibleSprites G_GetVisibleSprites(void);
void G_ResetTileUse(void);
int G_TileUsed(short tile);
int G_PresentedTileUsed(short tile);
int G_PresentationEnabled(void);

extern char gotpic[LD_VIEW_TILE_BYTES];

void vscrn(short snum);

int32_t gametext(int32_t x, int32_t y, const unsigned char *t, unsigned char s);
int32_t minitext(int32_t x, int32_t y, const unsigned char *t, unsigned char s);

inline int32_t gametext(int32_t x, int32_t y, const char *text, unsigned char shade)
{
    return gametext(x, y, reinterpret_cast<const unsigned char *>(text), shade);
}

inline int32_t minitext(int32_t x, int32_t y, const char *text, unsigned char shade)
{
    return minitext(x, y, reinterpret_cast<const unsigned char *>(text), shade);
}
} // namespace lameduke
