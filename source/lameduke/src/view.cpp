#include "game_engine.h"
#include "osd.h"
#include "render_presentation.h"
#include "screenshot.h"

#include "view.h"

namespace lameduke
{
#include "game.h"

namespace
{
constexpr int kReplayTile = MAXTILES - 1;
ld_view_window viewWindow = {0, 0, 319, 199};
int32_t viewPalette;
bool presenting;
bool logicalTarget;
bool screenshotRequested;
ld_ui_anchor uiAnchor;
ld_overlay_draw *overlay;
unsigned overlayCapacity, overlayCount;
ld_render_visibility frameSeen;
uint8_t idlePixels[LD_CLASSIC_WIDTH*LD_CLASSIC_HEIGHT];
int32_t idleRows[LD_CLASSIC_HEIGHT];
const ld_render_target idleTarget = {LD_CLASSIC_WIDTH, LD_CLASSIC_HEIGHT, LD_CLASSIC_WIDTH, idleRows, idlePixels};

int16_t indices[LD_MAXSPRITES], picnums[LD_MAXSPRITES];
char palettes[LD_MAXSPRITES];
uint8_t flags[LD_MAXSPRITES];
int candidateCount;

void beginView(const ld_view_pass &pass)
{
    if (!waloff[kReplayTile])
        tileCreate(kReplayTile, LD_CLASSIC_HEIGHT, LD_CLASSIC_WIDTH);
    renderSetTarget(kReplayTile, LD_CLASSIC_HEIGHT, LD_CLASSIC_WIDTH);
    const bool camera = pass.target >= 0;
    auto const window = camera ? ld_view_window{0, 0, 95, 95} : viewWindow;
    videoSetViewableArea(window.left, window.top, window.right, window.bottom);
    renderSetAspect(65536, 65536);
    ::totalclock = totalclock;
    memset(::gotpic, 0, sizeof(::gotpic));
}

void publishTiles(ld_render_visibility &seen)
{
    seen = {};
    memcpy(seen.tiles, ::gotpic, sizeof seen.tiles);
    for (unsigned i = 0; i < sizeof seen.tiles; ++i)
        frameSeen.tiles[i] |= seen.tiles[i];
    ld_render_effect_visibility(&seen);
    memset(::gotpic, 0, sizeof(::gotpic));
}

ld_view_window screenWindow()
{
    return {
        scale(viewWindow.left, xdim, LD_UI_WIDTH),
        scale(viewWindow.top, ydim, LD_UI_HEIGHT),
        scale(viewWindow.right + 1, xdim, LD_UI_WIDTH) - 1,
        scale(viewWindow.bottom + 1, ydim, LD_UI_HEIGHT) - 1,
    };
}

void drawOverlay(ld_overlay_draw const &draw)
{
    int32_t x = draw.x, y = draw.y, zoom = draw.zoom;
    int flags = RS_AUTO | RS_NOCLIP;
    if (draw.anchor == LD_UI_LEFT || draw.anchor == LD_UI_BOTTOM_LEFT)
        flags |= RS_ALIGN_L;
    if (draw.anchor == LD_UI_RIGHT || draw.anchor == LD_UI_BOTTOM_RIGHT)
        flags |= RS_ALIGN_R;

    auto clip = ld_view_window{0, 0, xdim - 1, ydim - 1};
    if (draw.kind == LD_OVERWRITE)
    {
        x *= 65536;
        y *= 65536;
        zoom = 65536;
        if (!(draw.flags & 1))
            flags |= RS_TOPLEFT;
        // In the 1994 engine, overwritesprite bit 4 selects transluc[] blending
        // (ui_blit), not a vertical flip; the demo camera logo uses it.
        if (draw.flags & 4)
            flags |= RS_TRANS1;
        if (draw.flags & 2)
        {
            clip = screenWindow();
            y += ((viewWindow.top + viewWindow.bottom + 1) / 2 - LD_UI_HEIGHT / 2) * 65536;
        }
    }

    // v5 UI shades are unsigned at the call sites, then clamped as signed bytes.
    int const shade = clamp<int>(draw.shade, 0, max(0, ::numshades - 1));
    if (renderPresentationTap)
    {
        int tile = draw.tile;
        if (picanm[tile].sf & PICANM_ANIMTYPE_MASK)
            tile += animateoffs(tile, (int16_t)0xc000);
        const int orientation = (!(flags & RS_TOPLEFT) ? RP_CENTERED : 0)
            | ((draw.flags & 2) ? RP_VIEWPORT : 0) | ((flags & RS_TRANS1) ? RP_TRANSLUCENT : 0)
            | ((flags & RS_YFLIP) ? RP_YFLIP : 0);
        const auto bounds = draw.flags & 2 ? viewWindow : ld_view_window{0, 0, 319, 199};
        const int anchor = draw.anchor == LD_UI_BOTTOM ? LD_UI_CENTER
            : draw.anchor == LD_UI_BOTTOM_LEFT ? LD_UI_LEFT
            : draw.anchor == LD_UI_BOTTOM_RIGHT ? LD_UI_RIGHT : draw.anchor;
        RP_WRITE(renderPresentationTap, RP_OVERLAY, tile, x, y, zoom, draw.angle, shade,
                 draw.palette, orientation, bounds.left, bounds.top, bounds.right, bounds.bottom, anchor);
    }
    ::rotatesprite(x, y, zoom, draw.angle, draw.tile, shade, draw.palette, flags,
                   clip.left, clip.top, clip.right, clip.bottom);
}

void submitOverlay(ld_overlay_draw draw)
{
    if ((ld_headless && !renderPresentationTap) || (unsigned)draw.tile >= LD_MAXTILES ||
        tilesiz[draw.tile].x <= 0 || tilesiz[draw.tile].y <= 0)
        return;
    draw.anchor = uiAnchor;
    if (overlay)
    {
        if (overlayCount == overlayCapacity)
            ld_fatal("View overlay command capacity exceeded");
        overlay[overlayCount++] = draw;
    }
    else if (!logicalTarget)
        drawOverlay(draw);
}
}

ld_render_sprites ld_render_current_sprites()
{
    return {indices, candidateCount, picnums, palettes, flags};
}

void ld_render_pass(ld_view_pass *pass, int logical, int)
{
    if (!logical)
    {
        // Camera-tile uploads, water and lava presentation are checkpoint 3.
        if ((!ld_headless || renderPresentationTap) && pass->target < 0 && (unsigned)pass->sector < (unsigned)numsectors)
        {
            RP_WRITE(renderPresentationTap, RP_PASS, pass->target, pass->x, pass->y, pass->z,
                     pass->angle, pass->horizon, pass->sector, pass->clock);
            videoClearScreen(0);
            auto const window = screenWindow();
            videoSetViewableArea(window.left, window.top, window.right, window.bottom);
            ::totalclock = pass->clock;
            ::drawrooms(pass->x, pass->y, pass->z, pass->angle, pass->horizon, pass->sector);
            renderDrawMasks();
        }
        return;
    }
    auto const tap = renderPresentationTap;
    renderPresentationTap = nullptr;
    pass->clock = ld_render_effect_clock();
    beginView(*pass);
    renderSet19941230Logical(true);
    spritesortcnt = 0;
    ::drawrooms(pass->x, pass->y, pass->z, pass->angle, pass->horizon, pass->sector);
    publishTiles(pass->rooms);

    // Shared candidates carry the persistent sprite ID in owner. The
    // legacy effect stream owns the palette, animation and flip updates.
    candidateCount = 0;
    for (int i = 0; i < spritesortcnt; ++i)
    {
        auto const &candidate = tsprite[i];
        int16_t const index = candidate.owner;
        if ((unsigned)index >= LD_MAXSPRITES)
            continue;
        auto const &sect = sector[candidate.sectnum];
        int const j = candidateCount++;
        indices[j] = index;
        picnums[j] = candidate.picnum;
        flags[j] = uint8_t(sprite[index].cstat);
        palettes[j] = (sect.ceilingstat & 1) ? sect.ceilingpal : sect.floorpal;
    }

    auto const view = ld_render_current_sprites();
    ld_render_effect_sprite_palettes(palettes, candidateCount);
    ld_render_effect_visible_sprites(pass->angle, &view);
    for (int i = 0, j = 0; i < spritesortcnt; ++i)
    {
        auto &candidate = tsprite[i];
        if ((unsigned)candidate.owner >= LD_MAXSPRITES)
            continue;
        candidate.picnum = picnums[j];
        candidate.pal = palettes[j];
        candidate.cstat = flags[j] & 63;
        ++j;
    }
    ld_render_effect_sprite_palettes(palettes, candidateCount);
    renderDrawMasks();
    publishTiles(pass->masks);

    ld_render_effect_sprite_palettes(renderGet19941230SpritePalettes(), candidateCount);
    renderSet19941230Logical(false);

    renderRestoreTarget();
    renderPresentationTap = tap;
}

void ld_render_reset_tile_use() { frameSeen = {}; }
int ld_render_tile_used(short tile) { return (frameSeen.tiles[tile >> 3] >> (tile & 7)) & 1; }
int ld_render_present_tile_used(short) { return 0; }
void ld_render_read_art(short tile, void *pixels)
{
    loadtile(tile);
    if (waloff[tile])
        memcpy(pixels, reinterpret_cast<const void *>(waloff[tile]), tilesiz[tile].x * tilesiz[tile].y);
}
void ld_render_use_logical_target(int enabled) { logicalTarget = enabled; }
void ld_render_use_camera_target(int) {}
void ld_render_set_presenting(int enabled) { presenting = enabled; }
int ld_render_classic_projection() { return 1; }
ld_view_window ld_render_get_window() { return viewWindow; }
void ld_render_set_window(ld_view_window window) { viewWindow = window; }
ld_view_window ld_render_scale_window(ld_view_window window) { return window; }
int32_t ld_render_get_pal() { return viewPalette; }
void ld_render_set_pal(int32_t pal) { viewPalette = pal; }
void ld_render_ui_anchor(ld_ui_anchor anchor) { uiAnchor = anchor; }
void ld_render_capture_overlay(ld_overlay_draw *commands, unsigned capacity)
{
    overlay = commands;
    overlayCapacity = capacity;
    overlayCount = 0;
}
unsigned ld_render_end_overlay()
{
    overlay = nullptr;
    return overlayCount;
}
void ld_render_draw_overlay(const ld_overlay_draw *commands, unsigned count)
{
    for (unsigned i = 0; i < count; ++i)
        drawOverlay(commands[i]);
}
void ld_render_present_page()
{
    if (ld_headless)
        return;
    if (screenshotRequested)
    {
        if (osd && (osd->flags & OSD_CAPTURE))
        {
            videoBeginDrawing();
            OSD_Draw();
            videoEndDrawing();
        }
        videoCaptureScreen("lameduke0000.png", 0);
        screenshotRequested = false;
    }
    videoNextPage();
}

void ld_view_request_screenshot() { screenshotRequested = true; }

void ld_view_draw_menus()
{
    ld_overlay_draw commands[256];
    ld_render_capture_overlay(commands, ARRAY_SIZE(commands));
    menus();
    unsigned const count = ld_render_end_overlay();
    ld_render_draw_overlay(commands, count);
}
int32_t ld_render_target_row(int32_t row) { return row; }
int32_t ld_render_reference_rows(int32_t rows) { return rows; }

const ld_render_target *ld_video_target()
{
    for (int y = 0; y < LD_CLASSIC_HEIGHT; ++y)
        idleRows[y] = y * LD_CLASSIC_WIDTH;
    return &idleTarget;
}
const ld_render_target *ld_render_target_current() { return ld_video_target(); }
void ld_video_check_target() {}

void setview(int32_t x1, int32_t y1, int32_t x2, int32_t y2) { viewWindow = {x1, y1, x2, y2}; }
void drawrooms(int32_t, int32_t, int32_t, int32_t, int32_t, int32_t) {}
void drawmasks() {}
void draw2dscreen(int32_t x, int32_t y, int32_t angle, int32_t zoom, int32_t)
{
    RP_WRITE(renderPresentationTap, RP_MAP, x, y, angle, zoom);
    if (ld_headless)
        return;
    videoClearScreen(0);
    videoSetViewableArea(0, 0, xdim - 1, ydim - 1);
    char previous[sizeof(show2dsector)];
    memcpy(previous, show2dsector, sizeof(previous));
    for (int i = 0; i < numsectors; ++i)
        bitmap_set(show2dsector, i);
    renderDrawMapView(x, y, zoom, angle);
    memcpy(show2dsector, previous, sizeof(previous));
}
void overwritesprite(int32_t x, int32_t y, int32_t tile, int32_t shade, int32_t flags, int32_t pal)
{
    if (!presenting && (unsigned)tile < LD_MAXTILES && tilesiz[tile].x > 0 && tilesiz[tile].y > 0)
    {
        frameSeen.tiles[tile >> 3] |= 1u << (tile & 7);
        ld_render_effect_tile_used(tile);
    }
    submitOverlay({x, y, 0, int16_t(tile), 0, int8_t(shade), uint8_t(flags), uint8_t(pal),
                   LD_OVERWRITE, LD_UI_CENTER});
}
void permanentwritesprite(int32_t x, int32_t y, int32_t tile, int32_t shade,
                          int32_t, int32_t, int32_t, int32_t)
{
    overwritesprite(x, y, tile, shade, 0, viewPalette);
}
void rotatesprite(int32_t x, int32_t y, int32_t zoom, int16_t angle, int16_t tile)
{
    if (!presenting && (unsigned)tile < LD_MAXTILES && tilesiz[tile].x > 0 && tilesiz[tile].y > 0)
    {
        frameSeen.tiles[tile >> 3] |= 1u << (tile & 7);
        ld_render_effect_tile_used(tile);
    }
    submitOverlay({x, y, zoom, tile, angle, 0, 0, uint8_t(viewPalette), LD_ROTATE, LD_UI_CENTER});
}
void nextpage() { ld_render_present_page(); }
void int5() {}
void ld_render_probe_camera_tile(short) {}
} // namespace lameduke
