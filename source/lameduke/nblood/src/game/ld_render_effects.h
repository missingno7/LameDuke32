#ifndef LD_RENDER_EFFECTS_H
#define LD_RENDER_EFFECTS_H

#include <stddef.h>
#include <stdint.h>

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
typedef struct {
    short picnum, overpicnum, cstat;
    unsigned char xpanning, ypanning;
} ld_view_wall;

typedef struct {
    int32_t x, y, z, horizon, clock;
    short angle, sector, target;
    char shade_visibility;
    ld_view_wall walls[8192];
    unsigned char sprite_flags[4096], shell_counters[4096];
    ld_render_visibility rooms, masks;
    int32_t sprite_x[4096];
    short candidates[4096];
    int32_t candidate_count;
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
} ld_overlay_draw;

void ld_render_capture_overlay(ld_overlay_draw *commands, unsigned capacity);
unsigned ld_render_end_overlay(void);
void ld_render_draw_overlay(const ld_overlay_draw *commands, unsigned count);
void ld_render_pass(ld_view_pass *pass, int logical, int verify);
unsigned char ld_render_shell_counter(short index);
void ld_render_sprite_appearance(short angle, const ld_render_sprites *view,
                                 const ld_view_pass *pass);
void ld_render_set_presenting(int enabled);
/* These two bytes are also covered by the effect replay and purity proofs. */
extern unsigned char ld_logical_art, ld_lava_evolved;
int ld_render_art_resident(short tile);
void ld_render_mark_logical_art(short tile);
void ld_render_read_art(short tile, void *pixels);
enum { LD_LAVA_SIZE = 128, LD_LAVA_FIELD_BYTES = 130 * 130 };
typedef struct {
    int32_t phase;
    unsigned char evolved, field[LD_LAVA_FIELD_BYTES];
} ld_lava_view;
void ld_render_logical_lava(void);
void ld_render_snapshot_lava(ld_lava_view *view);
void ld_render_present_lava(const ld_lava_view *view);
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
void ld_render_configure_fov(double degrees);
int ld_render_classic_projection(void);
void ld_render_use_logical_target(int enabled);
void ld_render_use_camera_target(int enabled);
ld_view_window ld_render_scale_window(ld_view_window window);
int32_t ld_render_target_row(int32_t row);
int32_t ld_render_reference_rows(int32_t rows);
int ld_view_present_requested(short player);
void ld_view_configure_presentation(unsigned extra, unsigned skip, const ld_view_window *window);
void ld_view_verify_visibility(int enabled);
unsigned ld_view_verified_passes(void);
int ld_view_collecting(void);
void ld_view_reference_window(short player, ld_view_window *window);
void ld_view_capture_camera(int32_t x, int32_t y, int32_t z, short angle, short sector, short tile);
void ld_view_copy_camera(short tile);

ld_render_sprites ld_render_current_sprites(void);
void ld_render_reset_tile_use(void);
int ld_render_tile_used(short tile);
int ld_render_present_tile_used(short tile);

void ld_render_effect_visibility(const ld_render_visibility *seen);
void ld_render_effect_tile_used(int32_t tile);
void ld_render_effect_clear_tile_feed(void);
void ld_render_effect_visible_sprites(short angle, const ld_render_sprites *view);
void ld_render_effect_sprite_palettes(const char *palettes, int32_t count);

int32_t ld_render_effect_clock(void);
short ld_render_effect_camera_horizon(short camera);
short ld_render_effect_camera_screen(short screen, short player);
void ld_render_effect_wall(short index);
void ld_render_effect_lava(unsigned char *tile);
void ld_render_effect_user_quote(void);
void ld_render_effect_player_quote(short player);
short ld_render_effect_hud_pulse(void);
short ld_render_effect_pause_sign(void);
void ld_render_effect_weapon_visibility(int flash);
void ld_render_effect_sound_request(short number, short source);
void ld_render_effect_sound_started(short number, short source, int32_t voice,
                                    int32_t x, int32_t y, int32_t z);
void ld_render_effect_sound_finished(int32_t number);
void ld_render_effect_present_events(void);

/* Validation hooks. An ordinary frame never allocates or appends a log. */
typedef struct {
    uint64_t events, rng_calls, sprite_visits, sound_requests;
} ld_render_effect_counts;
void ld_render_effect_record(void);
ld_render_effect_counts ld_render_effect_record_end(void);
int ld_render_effect_replay(void);
void ld_render_effect_no_apply(int enabled);
void ld_render_probe_begin(void);
int ld_render_probe_lava_unchanged(void);
void ld_render_probe_reset(void);
void ld_render_probe_end(void);
void ld_render_probe_camera_tile(short tile);

#endif
