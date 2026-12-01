#pragma once

#include "fix16.h"

namespace lameduke
{
extern int32_t r_interpolate;
extern int32_t fov, r_showfps, hud_stats, hud_scale, hud_statusbarmode, hud_showmapname, cl_viewbob;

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
void ld_view_draw_menus();
}
