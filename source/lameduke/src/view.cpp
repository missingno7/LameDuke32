#include "game_engine.h"
#include "lameduke.h"
#include "cache1d.h"
#include "osd.h"
#include "screenshot.h"

#include "view.h"

namespace lameduke
{
#include "game.h"

namespace
{
constexpr int kReplayTile = MAXTILES - 1;
constexpr int kCameraTile = MAXTILES - 2;
ld_view_window viewWindow = {0, 0, 319, 199};
int32_t viewPalette;
bool presenting;
bool logicalTarget;
bool screenshotRequested;
ld_ui_anchor uiAnchor;
ld_overlay_draw *overlay;
unsigned overlayCapacity, overlayCount;
ld_render_visibility frameSeen;

int16_t indices[LD_MAXSPRITES], picnums[LD_MAXSPRITES];
char palettes[LD_MAXSPRITES];
uint8_t flags[LD_MAXSPRITES];
int candidateCount;

void snapshotSpriteAppearance(ld_view_pass &pass)
{
    candidateCount = 0;
    for (int i = 0; i < LD_MAXSPRITES; ++i)
    {
        auto const &spr = sprite[i];
        if ((unsigned)spr.statnum >= MAXSTATUS || (unsigned)spr.sectnum >= (unsigned)numsectors)
            continue;
        auto const &sec = sector[spr.sectnum];
        int const j = candidateCount++;
        indices[j] = i;
        picnums[j] = spr.picnum;
        palettes[j] = (sec.ceilingstat & 1) ? sec.ceilingpal : sec.floorpal;
        flags[j] = uint8_t(spr.cstat);
    }

    ld_render_snapshot_sprites(pass.angle, {indices, candidateCount, picnums, palettes, flags});
    for (int i = 0; i < candidateCount; ++i)
        pass.appearance[indices[i]] = {picnums[i], palettes[i], flags[i]};
}

void drawPass(const ld_view_pass &pass)
{
    ::totalclock = pass.clock;
    spritesortcnt = 0;
    ::drawrooms(pass.x, pass.y, pass.z, pass.angle, pass.horizon, pass.sector);
    for (int i = 0; i < spritesortcnt; ++i)
    {
        auto &candidate = tsprite[i];
        if ((unsigned)candidate.owner >= LD_MAXSPRITES)
            continue;
        auto const &appearance = pass.appearance[candidate.owner];
        candidate.picnum = appearance.picnum;
        candidate.pal = appearance.palette;
        candidate.cstat = (candidate.cstat & ~63) | (appearance.flags & 63);
    }
    renderDrawMasks();
}

void drawCamera(const ld_view_pass &pass)
{
    auto const tile = pass.target;
    if ((unsigned)tile >= MAXTILES)
        return;
    if (tilesiz[tile].x != LD_CAMERA_SIZE || tilesiz[tile].y != LD_CAMERA_SIZE)
        tileCreate(tile, LD_CAMERA_SIZE, LD_CAMERA_SIZE);
    else if (!waloff[tile])
        loadtile(tile);
    if (!waloff[tile])
        return;
    walock[tile] = CACHE1D_LOCKED;
    if (!waloff[kCameraTile])
        tileCreate(kCameraTile, LD_CAMERA_SIZE, LD_CAMERA_SIZE);
    if (!waloff[kCameraTile])
        return;

    // Keep the previous image available to any screen drawn in this view.
    auto *staging = reinterpret_cast<uint8_t *>(waloff[kCameraTile]);
    memset(staging, 0, LD_CAMERA_SIZE * LD_CAMERA_SIZE);
    renderSetTarget(kCameraTile, LD_CAMERA_SIZE, LD_CAMERA_SIZE);
    drawPass(pass);
    renderRestoreTarget();

    auto *pixels = reinterpret_cast<uint8_t *>(waloff[tile]);
    for (int x = 0; x < LD_CAMERA_SIZE; ++x)
        for (int y = 0; y < LD_CAMERA_SIZE; ++y)
            pixels[x * LD_CAMERA_SIZE + y] = staging[y * LD_CAMERA_SIZE + x];
    tileInvalidate(tile, -1, -1);
}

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
    int const canvas = xdim == LD_CLASSIC_WIDTH && ydim == LD_CLASSIC_HEIGHT
        ? xdim : min(xdim, scale(ydim, 4, 3));
    return {
        scale(viewWindow.left, canvas, LD_UI_WIDTH),
        scale(viewWindow.top, ydim, LD_UI_HEIGHT),
        xdim - 1 - scale(LD_UI_WIDTH - 1 - viewWindow.right, canvas, LD_UI_WIDTH),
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
    ::rotatesprite(x, y, zoom, draw.angle, draw.tile, shade, draw.palette, flags,
                   clip.left, clip.top, clip.right, clip.bottom);
}

void submitOverlay(ld_overlay_draw draw)
{
    if (ld_headless || (unsigned)draw.tile >= LD_MAXTILES ||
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

void setWorldViewAspect()
{
    bool const dosCanvas = xdim == LD_CLASSIC_WIDTH && ydim == LD_CLASSIC_HEIGHT;
    int const baseWidth = dosCanvas ? LD_CLASSIC_WIDTH : scale(ydim, 4, 3);
    int const viewWidth = windowxy2.x - windowxy1.x + 1;
    int const baseView = max(2, baseWidth - (xdim - viewWidth));
    renderSetAspect(divscale16(viewWidth, baseView), dosCanvas ? 65536 : 65536 * 6 / 5);
}

ld_render_sprites ld_render_current_sprites()
{
    return {indices, candidateCount, picnums, palettes, flags};
}

void ld_render_pass(ld_view_pass *pass, int logical)
{
    if (!logical)
    {
        if (ld_headless || (unsigned)pass->sector >= (unsigned)numsectors)
            return;
        if (pass->target >= 0)
            drawCamera(*pass);
        else
        {
            videoClearScreen(0);
            auto const window = screenWindow();
            videoSetViewableArea(window.left, window.top, window.right, window.bottom);
            setWorldViewAspect();
            memset(::gotpic, 0, sizeof(::gotpic));
            drawPass(*pass);
        }
        return;
    }
    if (!ld_headless)
        snapshotSpriteAppearance(*pass);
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
}

void ld_render_reset_tile_use() { frameSeen = {}; }
int ld_render_tile_used(short tile) { return (frameSeen.tiles[tile >> 3] >> (tile & 7)) & 1; }
int ld_render_present_tile_used(short tile) { return bitmap_test(::gotpic, tile); }
void ld_render_read_art(short tile, void *pixels)
{
    loadtile(tile);
    if (waloff[tile])
        memcpy(pixels, reinterpret_cast<const void *>(waloff[tile]), tilesiz[tile].x * tilesiz[tile].y);
}
void ld_render_use_logical_target(int enabled) { logicalTarget = enabled; }
void ld_render_set_presenting(int enabled) { presenting = enabled; }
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

void setview(int32_t x1, int32_t y1, int32_t x2, int32_t y2) { viewWindow = {x1, y1, x2, y2}; }
void drawrooms(int32_t, int32_t, int32_t, int32_t, int32_t, int32_t) {}
void drawmasks() {}
void draw2dscreen(int32_t x, int32_t y, int32_t angle, int32_t zoom, int32_t)
{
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
} // namespace lameduke
