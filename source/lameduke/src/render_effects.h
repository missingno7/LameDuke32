#pragma once

#include "view.h"

namespace lameduke
{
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
void initlava();
extern int32_t lavanumdrops, lavanumframes;
extern int32_t lavadropx[16], lavadropy[16], lavadropsiz[16];
extern unsigned char lavabakpic[LD_LAVA_FIELD_BYTES];
} // namespace lameduke
