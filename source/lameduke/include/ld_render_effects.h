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
    long count;
    short *picnums;
    char *palettes;
    unsigned char *flags;
} ld_render_sprites;

ld_render_sprites ld_render_current_sprites(void);
void ld_render_reset_tile_use(void);
int ld_render_tile_used(short tile);

void ld_render_effect_visibility(const ld_render_visibility *seen);
void ld_render_effect_tile_used(long tile);
void ld_render_effect_clear_tile_feed(void);
void ld_render_effect_visible_sprites(short angle, const ld_render_sprites *view);
void ld_render_effect_sprite_palettes(const char *palettes, long count);

long ld_render_effect_clock(void);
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
void ld_render_effect_sound_started(short number, short source, long voice,
                                    long x, long y, long z);
void ld_render_effect_sound_finished(long number);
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
