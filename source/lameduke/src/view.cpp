#include "game_engine.h"
#include "lameduke.h"
#include "cache1d.h"
#include "colmatch.h"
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
constexpr int kCameraTile = MAXTILES - 2;
ld_view_window viewWindow = {0, 0, 319, 199};
int32_t viewPalette;
bool presenting;
bool logicalTarget;
bool mapPresentation;
bool screenshotRequested;
ld_ui_anchor uiAnchor;
ld_overlay_draw *overlay;
unsigned overlayCapacity, overlayCount;
ld_render_visibility frameSeen;

int16_t indices[LD_MAXSPRITES], picnums[LD_MAXSPRITES];
char palettes[LD_MAXSPRITES];
uint8_t flags[LD_MAXSPRITES];
int candidateCount;
void drawOverlay(ld_overlay_draw const &draw, bool cameraTarget = false);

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
    RP_WRITE(renderPresentationTap, RP_PASS, pass.target, pass.x, pass.y, pass.z,
             pass.angle, pass.horizon, pass.sector, pass.clock);
    ::totalclock = pass.clock;
    auto *spriteX = renderGet19941230SpriteX();
    int32_t logicalX[ARRAY_SSIZE(pass.sprite_x)];
    bool const classic = videoGetRenderMode() == REND_CLASSIC;
    if (classic)
    {
        memcpy(logicalX, spriteX, sizeof(logicalX));
        memcpy(spriteX, pass.sprite_x, sizeof(pass.sprite_x));
    }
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
        // The v5 renderer ignores bit 7, which the shared renderers use to center sprites vertically.
        candidate.cstat = (candidate.cstat & ~0xff) | (appearance.flags & ~CSTAT_SPRITE_YCENTER);
    }
    renderDrawMasks();
    if (classic)
        memcpy(spriteX, logicalX, sizeof(logicalX));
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

    auto *pixels = reinterpret_cast<uint8_t *>(waloff[tile]);
    memcpy(pixels, staging, LD_CAMERA_SIZE * LD_CAMERA_SIZE);
    drawOverlay({47 << 16, 47 << 16, 1 << 16, tile, 0, 0, 0, 0, LD_ROTATE, LD_UI_CENTER}, true);
    memcpy(pixels, staging, LD_CAMERA_SIZE * LD_CAMERA_SIZE);
    renderRestoreTarget();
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

void drawOverlay(ld_overlay_draw const &draw, bool cameraTarget)
{
    int32_t x = draw.x, y = draw.y, zoom = draw.zoom;
    bool const viewport = draw.kind == LD_ROTATE || (draw.flags & 2);
    bool const centered = draw.kind == LD_ROTATE || (draw.flags & 1);
    bool const translucent = draw.kind == LD_OVERWRITE && (draw.flags & 4);
    int flags = RS_STRETCH | RS_NOCLIP | RS_USE_ASPECT;
    if (!centered)
        flags |= RS_TOPLEFT;
    if (translucent)
        flags |= RS_TRANS1;
    if (draw.kind == LD_OVERWRITE)
    {
        x *= 65536;
        y *= 65536;
        zoom = 65536;
    }

    int const shade = clamp<int>(draw.shade, 0, max(0, ::numshades - 1));
    auto const full = ld_view_window{0, 0, xdim - 1, ydim - 1};
    auto clip = viewport && !cameraTarget ? screenWindow() : full;
    int tile = draw.tile;
    if (picanm[tile].sf & PICANM_ANIMTYPE_MASK)
        tile += animateoffs(tile, (int16_t)0xc000);
    if (renderPresentationTap)
    {
        int const orientation = (centered ? RP_CENTERED : 0) | (viewport ? RP_VIEWPORT : 0)
            | (translucent ? RP_TRANSLUCENT : 0);
        auto const bounds = cameraTarget ? full : viewport ? viewWindow : ld_view_window{0, 0, 319, 199};
        int32_t const yoff = draw.kind == LD_OVERWRITE && viewport
            ? ((bounds.top + bounds.bottom + 1) / 2 - LD_UI_HEIGHT / 2) * 65536 : 0;
        RP_WRITE(renderPresentationTap, RP_OVERLAY, tile, x, y + yoff, zoom, draw.angle, shade,
                 draw.palette, orientation, bounds.left, bounds.top, bounds.right, bounds.bottom, draw.anchor);
    }

    // The camera logo targets the game surface, which the planar map replaces.
    constexpr int cameraLogo = 481;
    if (!cameraTarget && draw.tile == cameraLogo && mapPresentation)
        return;

    int const oldAspect = yxaspect;
    bool const originalCanvas = cameraTarget || (xdim == LD_UI_WIDTH && ydim == LD_UI_HEIGHT);
    if (originalCanvas)
    {
        if (draw.kind == LD_OVERWRITE && viewport)
        {
            int const width = clip.right - clip.left + 1;
            zoom = scale(65536, width, LD_UI_WIDTH);
            x = ((clip.left + clip.right + 1) / 2) * 65536 + mulscale16(x - LD_UI_WIDTH * 32768, zoom);
            y = ((clip.top + clip.bottom + 1) / 2) * 65536 + mulscale16(y - LD_UI_HEIGHT * 32768, zoom);
        }
        renderSetAspect(viewingrange, 65536);
    }
    else
    {
        int const canvas = min(xdim, scale(ydim, 4, 3));
        auto const area = draw.kind == LD_OVERWRITE && viewport ? clip : full;
        int const width = area.right - area.left + 1;
        int const fit = max(1, canvas - (xdim - width));
        int const height = max(1, scale(ydim, fit, canvas));
        int left = (area.left + area.right + 1 - fit) * 32768;
        int top = (area.top + area.bottom + 1 - height) * 32768;
        if (draw.anchor == LD_UI_LEFT || draw.anchor == LD_UI_BOTTOM_LEFT)
            left = area.left * 65536;
        if (draw.anchor == LD_UI_RIGHT || draw.anchor == LD_UI_BOTTOM_RIGHT)
            left = (area.right + 1 - fit) * 65536;
        if (draw.anchor == LD_UI_BOTTOM || draw.anchor == LD_UI_BOTTOM_LEFT || draw.anchor == LD_UI_BOTTOM_RIGHT)
            top = (area.bottom + 1 - height) * 65536;
        x = left + scale(x, fit, LD_UI_WIDTH);
        y = top + scale(y, height, LD_UI_HEIGHT);
        zoom = scale(zoom, height, LD_UI_HEIGHT);
        renderSetAspect(viewingrange, scale(height, LD_UI_WIDTH * 65536, fit * LD_UI_HEIGHT));
    }
    if (draw.kind == LD_OVERWRITE && (unsigned)tile < MAXTILES)
    {
        int const origin = centered ? picanm[tile].yofs + (tilesiz[tile].y >> 1) : 0;
        int const top = y - origin * zoom;
        if (top < clip.top * 65536)
        {
            // v5 begins reading at source row zero after clipping the top.
            clip.bottom = min(clip.bottom, (top + tilesiz[tile].y * zoom - 1) >> 16);
            y += clip.top * 65536 - top;
        }
    }
    ::rotatesprite(x, y, zoom, draw.angle, draw.tile, shade, draw.palette, flags,
                   clip.left, clip.top, clip.right, clip.bottom);
    renderSetAspect(viewingrange, oldAspect);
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
        if (!ld_render_presentation_enabled())
            return;
        if (pass->target >= 0)
            drawCamera(*pass);
        else
        {
            auto const window = screenWindow();
            videoSetViewableArea(window.left, window.top, window.right, window.bottom);
            setWorldViewAspect();
            memset(::gotpic, 0, sizeof(::gotpic));
            drawPass(*pass);
        }
        return;
    }
    if (ld_render_presentation_enabled())
    {
        snapshotSpriteAppearance(*pass);
        memcpy(pass->sprite_x, renderGet19941230SpriteX(), sizeof(pass->sprite_x));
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
        candidate.cstat = flags[j] & 127;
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

int ld_render_presentation_enabled() { return !ld_headless || renderPresentationTap; }
void ld_render_reset_tile_use() { frameSeen = {}; }
int ld_render_tile_used(short tile) { return (frameSeen.tiles[tile >> 3] >> (tile & 7)) & 1; }
int ld_render_present_tile_used(short tile) { return bitmap_test(::gotpic, tile); }
void ld_render_read_art(short tile, void *pixels)
{
    loadtile(tile);
    if (waloff[tile])
        memcpy(pixels, reinterpret_cast<const void *>(waloff[tile]), tilesiz[tile].x * tilesiz[tile].y);
}
void ld_render_use_logical_target(int enabled)
{
    logicalTarget = enabled;
    if (enabled)
        mapPresentation = false;
}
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
    RP_WRITE(renderPresentationTap, RP_MAP, x, y, angle, zoom);
    if (!ld_render_presentation_enabled())
        return;
    mapPresentation = true;
    videoClearScreen(0);
    videoSetViewableArea(0, 0, xdim - 1, ydim - 1);

    // Keep the v5 map north-up and honor its separate wall and sprite visibility.
    constexpr int mapHeight = 350;
    constexpr int mapCenterY = 200;
    auto color = [](uint8_t r, uint8_t g, uint8_t b) {
        return palette_t{r, g, b, uint8_t(paletteGetClosestColor(r, g, b))};
    };
    auto const solid = color(170, 170, 170);
    auto const portal = color(170, 0, 0);
    auto const blocking = color(170, 0, 170);
    auto const hitscanBlocking = color(255, 85, 255);
    auto const actor = color(0, 170, 170);
    auto const player = color(255, 255, 255);
    int const xScale = xdim == LD_CLASSIC_WIDTH && ydim == LD_CLASSIC_HEIGHT
        ? 4096 / 2 : scale(ydim, 4096, mapHeight);
    auto line = [&](vec2_t a, vec2_t b, palette_t ink) {
        drawlinergb(xdim * 2048 + a.x * xScale,
                    scale(a.y + mapCenterY, ydim * 4096, mapHeight),
                    xdim * 2048 + b.x * xScale,
                    scale(b.y + mapCenterY, ydim * 4096, mapHeight), ink);
    };
    auto point = [&](int32_t wx, int32_t wy) -> vec2_t {
        return {mulscale14(wx - x, zoom), mulscale14(wy - y, zoom)};
    };
    auto direction = [&](int32_t yaw) -> vec2_t {
        auto const &sine = engineGetSineTable();
        return {mulscale11(sine[(yaw + 512) & 2047], zoom) / 768,
                mulscale11(sine[yaw & 2047], zoom) / 768};
    };

    videoBeginDrawing();
    for (int i = 0; i < numwalls; ++i)
    {
        if (!bitmap_test(show2dwall, i))
            continue;
        auto const &w = wall[i];
        int const mate = w.nextwall;
        if (mate >= 0 && mate < i && bitmap_test(show2dwall, mate))
            continue;
        auto const a = point(w.x, w.y);
        auto const b = point(wall[w.point2].x, wall[w.point2].y);
        if (mate >= 0 && (w.cstat & 64))
        {
            for (auto const offset : {vec2_t{-1, 0}, vec2_t{1, 0}, vec2_t{0, -1}, vec2_t{0, 1}})
                line({a.x + offset.x, a.y + offset.y}, {b.x + offset.x, b.y + offset.y}, blocking);
            line(a, b, hitscanBlocking);
        }
        else
            line(a, b, mate < 0 ? solid : (w.cstat & 1) ? blocking : portal);
    }

    for (int s = 0; s < numsectors; ++s)
        for (int i = headspritesect[s]; i >= 0; i = nextspritesect[i])
        {
            if (!bitmap_test(show2dsprite, i))
                continue;
            auto const &spr = sprite[i];
            auto const a = point(spr.x, spr.y);
            auto const d = direction(spr.ang);
            auto const ink = (spr.cstat & 1) ? blocking : actor;
            line({a.x - 2, a.y - 2}, {a.x + 2, a.y - 2}, ink);
            line({a.x + 2, a.y - 2}, {a.x + 2, a.y + 2}, ink);
            line({a.x + 2, a.y + 2}, {a.x - 2, a.y + 2}, ink);
            line({a.x - 2, a.y + 2}, {a.x - 2, a.y - 2}, ink);
            line(a, {a.x + d.x, a.y + d.y}, ink);
        }

    auto const d = direction(angle);
    line(d, {-d.x, -d.y}, player);
    line(d, {d.y, -d.x}, player);
    line(d, {-d.y, d.x}, player);
    videoEndDrawing();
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
