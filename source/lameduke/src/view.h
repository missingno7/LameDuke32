#pragma once

#include "fix16.h"

namespace lameduke
{
extern int32_t r_interpolate;
extern int32_t fov, r_showfps, hud_stats, hud_scale, hud_statusbarmode, hud_showmapname;

void ld_view_register_cvars();
int ld_view_statusbar_top();
void ld_view_draw_hud_text(short player, bool statusBar, double prepTime, double drawTime);
void ld_view_update_interpolations(short player);
void ld_view_finish_interpolations();
void ld_view_reset_interpolations();
void ld_view_reset_sprite(short sprite);
void ld_view_reset_actor_position(short sprite);
void ld_view_reset_player(short player);
void ld_view_prepare_cameras();
void ld_view_present_interpolated(short player, int ratio, fix16_t mouseYaw = 0, fix16_t mousePitch = -1,
                                  bool immediateYaw = false);
void ld_view_request_screenshot();
bool ld_view_capture_thumbnail(uint8_t *pixels);

/* Classic traversal produces one record for rooms and one for masks. The
 * candidate list is visited in scan order, before the mask pass sorts it. */
enum { LD_VIEW_TILE_BYTES = 4096 / 8, LD_VIEW_WALL_BYTES = 8192 / 8,
       LD_VIEW_SPRITE_BYTES = 4096 / 8 };
typedef struct {
    unsigned char tiles[LD_VIEW_TILE_BYTES];
    unsigned char walls[LD_VIEW_WALL_BYTES];
    unsigned char sprites[LD_VIEW_SPRITE_BYTES];
} ld_render_visibility;

typedef struct {
    const short *indices;
    int32_t count;
    short *picnums;
    char *palettes;
    unsigned char *flags;
} ld_render_sprites;

/* A view keeps the inputs that render effects can change during this frame.
 * Geometry and actor data are read from the current simulation step. */
struct ld_sprite_appearance {
    short picnum;
    unsigned char flags;
    uint32_t generation;
};

typedef struct {
    int32_t x, y, z, horizon, clock;
    short angle, sector, target;
    ld_sprite_appearance appearance[4096];
    int32_t sprite_x[4096];
    ld_render_visibility rooms, masks;
} ld_view_pass;

typedef enum {
    LD_UI_CENTER, LD_UI_BOTTOM, LD_UI_LEFT, LD_UI_RIGHT,
    LD_UI_BOTTOM_LEFT, LD_UI_BOTTOM_RIGHT
} ld_ui_anchor;
void ld_render_ui_anchor(ld_ui_anchor anchor);

typedef enum { LD_OVERWRITE, LD_ROTATE } ld_overlay_kind;
typedef struct {
    int32_t x, y, zoom;
    short tile, angle;
    signed char shade;
    unsigned char flags, palette;
    ld_overlay_kind kind;
    ld_ui_anchor anchor;
    bool weapon = false;
    bool status = false;
} ld_overlay_draw;

void ld_render_set_weapon_overlay(bool enabled);
void ld_render_set_status_overlay(bool enabled);
void ld_render_capture_overlay(ld_overlay_draw *commands, unsigned capacity);
unsigned ld_render_end_overlay(void);
void ld_render_draw_overlay(const ld_overlay_draw *commands, unsigned count);
void ld_render_draw_view_overlay(const ld_overlay_draw *commands, unsigned count,
                                const ld_overlay_draw *previous, unsigned previous_count, int ratio);
void ld_render_pass(ld_view_pass *pass, int logical, int smoothratio = 65536, short player = -1,
                    int32_t mouseYaw = 0, int32_t mousePitch = -1, bool immediateYaw = false);
void ld_render_snapshot_sprites(short angle, const ld_render_sprites &view);

uint8_t ld_render_sprite_palette(short index, short sectnum);
void ld_render_set_presenting(int enabled);

int32_t ld_render_get_pal(void);
void ld_render_set_pal(int32_t palette);
typedef struct { int32_t left, top, right, bottom; } ld_view_window;
ld_view_window ld_render_get_window(void);
void ld_render_set_window(ld_view_window window);
void ld_render_present_page(void);

void ld_view_player_hud(short player);
void ld_view_demo_hud(short player);
void ld_view_camera_icon(int presented);
void ld_view_finish_page(int presented);
void ld_view_set_ui(void (*update)(short));
void ld_view_logical_frame(short player);
void ld_view_present(short player);
void ld_render_use_logical_target(int enabled);
ld_view_window ld_render_scale_window(ld_view_window window);
int ld_view_present_requested(short player);
int ld_view_collecting(void);
void ld_view_reference_window(short player, ld_view_window *window);
void ld_view_capture_camera(int32_t x, int32_t y, int32_t z, short angle, short sector, short tile);

ld_render_sprites ld_render_current_sprites(void);
void ld_render_reset_tile_use(void);
int ld_render_tile_used(short tile);
int ld_render_present_tile_used(short tile);
int ld_render_presentation_enabled(void);

extern char gotpic[LD_VIEW_TILE_BYTES];


uint8_t ld_render_sprite_palette(short index, short sectnum);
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
