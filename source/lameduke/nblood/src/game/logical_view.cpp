#include "game_engine.h"

namespace lameduke
{
namespace
{
constexpr int kReplayTile = MAXTILES - 1;
ld_view_window viewWindow = {0, 0, 319, 199};
int32_t viewPalette;
bool presenting;
ld_render_visibility frameSeen;
uint8_t idlePixels[LD_CLASSIC_WIDTH*LD_CLASSIC_HEIGHT];
int32_t idleRows[LD_CLASSIC_HEIGHT];
const ld_render_target idleTarget = {LD_CLASSIC_WIDTH, LD_CLASSIC_HEIGHT, LD_CLASSIC_WIDTH, idleRows, idlePixels};

int16_t indices[LD_MAXSPRITES], picnums[LD_MAXSPRITES];
char palettes[LD_MAXSPRITES];
uint8_t flags[LD_MAXSPRITES];
int32_t depths[LD_MAXSPRITES];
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
}

ld_render_sprites ld_render_current_sprites()
{
    return {indices, candidateCount, picnums, palettes, flags};
}

void ld_render_pass(ld_view_pass *pass, int logical, int)
{
    if (!logical)
        return;
    pass->clock = ld_render_effect_clock();
    if ((unsigned)pass->sector >= (unsigned)numsectors)
        return;

    beginView(*pass);
    ::drawrooms(pass->x, pass->y, pass->z, pass->angle, pass->horizon, pass->sector);

    // Shared candidates carry the persistent sprite ID in owner. The
    // legacy effect stream owns the palette, animation and flip updates.
    candidateCount = 0;
    int16_t const sine = sintable[pass->angle & 2047];
    int16_t const cosine = sintable[(pass->angle + 512) & 2047];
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
        depths[j] = ((candidate.x - pass->x)*cosine + (candidate.y - pass->y)*sine) >> 6;
    }

    auto const view = ld_render_current_sprites();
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
    renderDrawMasks();

    // The historical trace exposes the candidate palette list after the
    // depth sort. Keep this observation separate from shared mask sorting.
    for (int gap = candidateCount >> 1; gap > 0; gap >>= 1)
        for (int i = 0; i < candidateCount-gap; ++i)
            for (int j = i; j >= 0 && depths[j] > depths[j+gap]; j -= gap)
            {
                std::swap(depths[j], depths[j+gap]);
                std::swap(palettes[j], palettes[j+gap]);
            }
    ld_render_effect_sprite_palettes(palettes, candidateCount);

    ld_render_visibility seen{};
    memcpy(seen.tiles, ::gotpic, sizeof seen.tiles);
    for (unsigned i = 0; i < sizeof seen.tiles; ++i)
        frameSeen.tiles[i] |= seen.tiles[i];
    ld_render_effect_visibility(&seen);
    renderRestoreTarget();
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
void ld_render_use_logical_target(int) {}
void ld_render_use_camera_target(int) {}
void ld_render_set_presenting(int enabled) { presenting = enabled; }
int ld_render_classic_projection() { return 1; }
ld_view_window ld_render_get_window() { return viewWindow; }
void ld_render_set_window(ld_view_window window) { viewWindow = window; }
ld_view_window ld_render_scale_window(ld_view_window window) { return window; }
int32_t ld_render_get_pal() { return viewPalette; }
void ld_render_set_pal(int32_t pal) { viewPalette = pal; }
void ld_render_ui_anchor(ld_ui_anchor) {}
void ld_render_capture_overlay(ld_overlay_draw *, unsigned) {}
unsigned ld_render_end_overlay() { return 0; }
void ld_render_draw_overlay(const ld_overlay_draw *, unsigned) {}
void ld_render_present_page() {}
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
void draw2dscreen(int32_t, int32_t, int32_t, int32_t, int32_t) {}
void overwritesprite(int32_t, int32_t, int32_t tile, int32_t, int32_t, int32_t)
{
    if (!presenting && (unsigned)tile < LD_MAXTILES && tilesiz[tile].x > 0 && tilesiz[tile].y > 0)
    {
        frameSeen.tiles[tile >> 3] |= 1u << (tile & 7);
        ld_render_effect_tile_used(tile);
    }
}
void permanentwritesprite(int32_t x, int32_t y, int32_t tile, int32_t shade,
                          int32_t, int32_t, int32_t, int32_t)
{
    overwritesprite(x, y, tile, shade, 0, viewPalette);
}
void rotatesprite(int32_t, int32_t, int32_t, int16_t, int16_t tile)
{
    overwritesprite(0, 0, tile, 0, 0, viewPalette);
}
void nextpage() {}
void int5() {}
void ld_render_probe_camera_tile(short) {}
} // namespace lameduke
