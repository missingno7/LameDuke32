#include "game_engine.h"
#include "lameduke.h"
#include "cache1d.h"
#include "colmatch.h"
#include "osd.h"
#include "render_presentation.h"
#include "screenshot.h"
#include "timer.h"
#include "ld_clock.h"

#include "view.h"

namespace lameduke
{
#include "game.h"
#include "ld_savegame.h"
#include "player.h"

int32_t r_interpolate = 1;
int32_t fov = 90;
int32_t r_showfps;
int32_t hud_stats;
int32_t hud_scale = 100;
int32_t hud_statusbarmode = 1;
int32_t hud_showmapname = 1;
int32_t cl_viewbob = 1;

extern int32_t lockclock;
extern const char *userMapFile;

void ld_view_register_cvars()
{
    static osdcvardata_t cvars[] =
    {
        { "fov", "horizontal field of view at 4:3", &fov, CVAR_INT | CVAR_FUNCPTR, 70, 120 },
        { "r_showfps", "show frame rate, its range, and draw timing", &r_showfps, CVAR_INT, 0, 3 },
        { "hud_stats", "display level statistics", &hud_stats, CVAR_BOOL, 0, 1 },
        { "hud_scale", "status and inventory scale", &hud_scale, CVAR_INT | CVAR_FUNCPTR, 36, 100 },
        { "hud_statusbarmode", "draw the status bar over the view", &hud_statusbarmode, CVAR_BOOL | CVAR_FUNCPTR, 0, 1 },
        { "hud_showmapname", "display the level or map name on load", &hud_showmapname, CVAR_BOOL, 0, 1 },
        { "cl_viewbob", "enable vertical view bobbing", &cl_viewbob, CVAR_BOOL, 0, 1 },
    };

    // The draw pass reads the current values, including changes made by menus.
    for (auto &cvar : cvars)
        OSD_RegisterCvar(&cvar, osdcmd_cvar_set);
}

namespace
{
constexpr int kReplayTile = MAXTILES - 1;
constexpr int kCameraTile = MAXTILES - 2;
constexpr int kSaveTile = MAXTILES - 3;
constexpr int kLaserSight = 214;
constexpr int kStatusBarTile = 1381;
constexpr int kStatusBarY = 189;
constexpr int kMapTitleTicks = 85 * (LD_CLOCK_HZ / 30);
ld_view_window viewWindow = {0, 0, 319, 199};
int32_t viewPalette;
bool presenting;
bool logicalTarget;
bool mapPresentation;
bool screenshotRequested;
ld_ui_anchor uiAnchor;
bool weaponOverlay;
bool statusOverlay;
ld_overlay_draw *overlay;
unsigned overlayCapacity, overlayCount;
ld_render_visibility frameSeen;

int16_t indices[LD_MAXSPRITES], picnums[LD_MAXSPRITES];
char palettes[LD_MAXSPRITES];
uint8_t flags[LD_MAXSPRITES];
int candidateCount;
void drawOverlay(ld_overlay_draw const &draw, bool cameraTarget = false, int32_t xoff = 0, int32_t yoff = 0);

struct SpritePosition
{
    vec3_t pos;
    int16_t angle, sector;
};

struct PlayerView
{
    vec3_t pos;
    int32_t horizon;
    int16_t angle, sector, owner, health;
    int32_t bobZ;
};

struct Interpolation
{
    int32_t *value;
    int32_t previous, backup;
};

Interpolation geometry[2 * (MAXWALLS + MAXSECTORS)];
int movingGeometry[ARRAY_SIZE(geometry)];
int geometryCount, movingCount;
SpritePosition bpos[LD_MAXSPRITES], spriteBackup[LD_MAXSPRITES];
int16_t movingSprites[LD_MAXSPRITES];
int movingSpriteCount;
uint32_t spriteGeneration[LD_MAXSPRITES];
PlayerView previousView;
short previousPlayer = -1;

int32_t interpolate(int32_t from, int32_t to, int ratio)
{
    return from + ((int64_t(to) - from) * ratio >> 16);
}

fix16_t interpolateAngle(int from, int to, int ratio)
{
    int const delta = ((to - from + 1024) & 2047) - 1024;
    return (F16(from & 2047) + delta * ratio) & 0x7ffffff;
}

PlayerView playerView(short player)
{
    auto const &p = ps[player];
    int32_t bobZ = 0;
    // Surface water embeds the bob in posz. Recover the displacement around
    // the 34-unit eye height only while settled at the surface.
    if (p.on_ground && p.health > 0 && !p.jetpack_on && p.on_crane < 0 && !p.jumping_counter &&
        (unsigned)p.cursectnum < (unsigned)numsectors && (sector[p.cursectnum].lotag & 0x7fff) == 1)
    {
        int const crouch = (syncbits[player] & SB_CROUCH) ? 2048 : 0;
        int const eyeZ = getflorzofslope(p.cursectnum, p.posx, p.posy) - (34 << 8) + crouch;
        int const offset = p.posz - eyeZ;
        // The quarter-step settling in processinput bounds this offset to
        // three times the maximum sine contribution (256 z units).
        if ((unsigned)offset <= 3 * 256)
            bobZ = offset;
    }
    return {{p.posx, p.posy, p.posz}, p.horiz, int16_t(p.ang + p.look_ang), p.cursectnum, p.newowner, p.health, bobZ};
}

SpritePosition spritePosition(int i)
{
    auto const &s = sprite[i];
    return {{s.x, s.y, s.z}, s.ang, s.sectnum};
}

void setSpritePosition(int i, SpritePosition const &p)
{
    auto &s = sprite[i];
    s.x = p.pos.x;
    s.y = p.pos.y;
    s.z = p.pos.z;
    s.ang = p.angle;
}

vec3_t interpolatePosition(vec3_t const &from, vec3_t const &to, int ratio)
{
    return {interpolate(from.x, to.x, ratio), interpolate(from.y, to.y, ratio),
            interpolate(from.z, to.z, ratio)};
}

// Rednukem's update/apply/restore pattern. Sample the live map fields as
// candidates so indirect dragpoint writes and coupled sector effectors are
// covered as well as coordinates driven by the door animation list.
struct ScopedInterpolations
{
    const bool active;
    ScopedInterpolations(int ratio) : active(ratio != 65536)
    {
        if (!active)
            return;
        for (int j = 0; j < movingCount; ++j)
        {
            auto &entry = geometry[movingGeometry[j]];
            entry.backup = *entry.value;
            *entry.value = interpolate(entry.previous, entry.backup, ratio);
        }
        for (int j = 0; j < movingSpriteCount; ++j)
        {
            int const i = movingSprites[j];
            auto const &from = bpos[i];
            auto &to = spriteBackup[i];
            to = spritePosition(i);
            setSpritePosition(i, {interpolatePosition(from.pos, to.pos, ratio),
                                  int16_t(fix16_to_int(interpolateAngle(from.angle, to.angle, ratio))), to.sector});
        }
    }

    ~ScopedInterpolations()
    {
        if (!active)
            return;
        for (int j = 0; j < movingSpriteCount; ++j)
            setSpritePosition(movingSprites[j], spriteBackup[movingSprites[j]]);
        for (int j = 0; j < movingCount; ++j)
        {
            auto const &entry = geometry[movingGeometry[j]];
            *entry.value = entry.backup;
        }
    }
};

uint8_t spriteSectorPalette(int16_t sect)
{
    auto const &s = sector[sect];
    return (s.ceilingstat & 1) ? s.ceilingpal : s.floorpal;
}

void snapshotSpriteAppearance(ld_view_pass &pass)
{
    candidateCount = 0;
    for (int i = 0; i < LD_MAXSPRITES; ++i)
    {
        auto const &spr = sprite[i];
        if ((unsigned)spr.statnum >= MAXSTATUS || (unsigned)spr.sectnum >= (unsigned)numsectors)
        {
            pass.appearance[i].picnum = -1;
            continue;
        }
        int const j = candidateCount++;
        indices[j] = i;
        picnums[j] = spr.picnum;
        palettes[j] = spriteSectorPalette(spr.sectnum);
        flags[j] = uint8_t(spr.cstat);
    }

    ld_render_snapshot_sprites(pass.angle, {indices, candidateCount, picnums, palettes, flags});
    for (int i = 0; i < candidateCount; ++i)
        pass.appearance[indices[i]] = {picnums[i], palettes[i], flags[i], spriteGeneration[indices[i]]};
}

void drawPistolLaser(short player, vec3_t const &pos, int16_t sect, fix16_t angle, fix16_t horizon, bool classic)
{
    auto const &p = ps[player];
    int const roomCandidates = spritesortcnt;
    for (int index = headspritestat[STAT_MISC]; index >= 0; index = nextspritestat[index])
    {
        auto const &spr = sprite[index];
        if (spr.picnum != kLaserSight || spr.owner != p.i)
            continue;

        // Match spawn_pistol_tracer's muzzle, ray and hit offset using the draw pose.
        auto const &sine = engineGetSineTable();
        auto const sinAngle = [&](fix16_t a) {
            int const whole = (a >> 16) & 2047;
            return interpolate(sine[whole], sine[(whole + 1) & 2047], a & 65535);
        };
        int const weaponPos = p.weapon_pos & 127;
        fix16_t const yaw = classic ? F16(fix16_to_int(angle)) : angle;
        fix16_t const aim = yaw + (5 - weaponPos) * F16(16);
        int const muzzleX = sinAngle(aim + F16(512)) >> 8, muzzleY = sinAngle(aim) >> 8;
        fix16_t const ray = aim + (syncangvel[player] >> 3) * F16(1);
        if (classic && yxaspect == 65536 && viewingrange == 65536)
            horizon = F16(fix16_to_int(horizon));
        int const dz = (F16(100) - horizon) >> 5;
        hitdata_t hit;
        hitscan(pos.x + muzzleX, pos.y + muzzleY, pos.z + 5376 - (weaponPos << 10), sect,
                sinAngle(ray + F16(512)), sinAngle(ray), dz,
                &hit.sect, &hit.wall, &hit.sprite, &hit.x, &hit.y, &hit.z);

        int slot = 0;
        while (slot < roomCandidates && tsprite[slot].owner != index)
            ++slot;
        if ((unsigned)hit.sect >= (unsigned)numsectors || !bitmap_test(::gotsector, hit.sect))
        {
            if (slot < roomCandidates)
                tsprite[slot].xrepeat = tsprite[slot].yrepeat = 0;
            continue;
        }

        // Rooms may have culled the old position, including a hidden tic miss.
        if (slot == roomCandidates)
        {
            if (spritesortcnt >= MAXSPRITESONSCREEN)
                continue;
            slot = spritesortcnt;
            renderAddTSpriteFromSprite(index);
        }
        auto &dot = tsprite[slot];
        auto const &surface = sector[hit.sect];
        dot.sectnum = hit.sect;
        dot.pal = spriteSectorPalette(hit.sect);
        dot.x = hit.x + (sinAngle(aim + F16(1536)) >> 8);
        dot.y = hit.y + (sinAngle(aim + F16(1024)) >> 8);
        dot.z = hit.z + 1024 + (sine[p.bobcounter & 2047] >> 8);
        if (surface.floorz - 768 < dot.z)
            dot.z -= 768;
        int const dx = pos.x - dot.x, dy = pos.y - dot.y;
        dot.xrepeat = dot.yrepeat = min(32, (ksqrt(uint32_t(dx)*dx + uint32_t(dy)*dy) >> 8) + 1);
        if (classic && !renderProject19941230TSprite(slot))
            dot.xrepeat = dot.yrepeat = 0;
    }
}

void drawPass(const ld_view_pass &pass, int ratio = 65536, short player = -1,
              fix16_t mouseYaw = 0, fix16_t mousePitch = -1, bool immediateYaw = false)
{
    vec3_t pos = {pass.x, pass.y, pass.z};
    fix16_t angle = F16(pass.angle), horizon = F16(pass.horizon);
    int16_t sect = pass.sector;
    bool updateLaser = false;
    if (player >= 0)
    {
        auto const current = playerView(player);
        if (current.owner < 0 && (unsigned)current.sector < (unsigned)numsectors)
        {
            auto const &old = previousPlayer == player ? previousView : current;
            pos = interpolatePosition(old.pos, current.pos, ratio);
            sect = current.sector;
            if (ratio != 65536)
            {
                updatesector(pos.x, pos.y, &sect);
                if (sect < 0)
                {
                    pos = {current.pos.x, current.pos.y, pos.z};
                    sect = current.sector;
                }
            }
            angle = immediateYaw ? F16(current.angle) : interpolateAngle(old.angle, current.angle, ratio);
            angle = (angle + mouseYaw) & 0x7ffffff;
            horizon = mousePitch >= 0 ? mousePitch : F16(old.horizon) + (current.horizon - old.horizon) * ratio;
            int const bobZ = cl_viewbob ? 0 : interpolate(old.bobZ, current.bobZ, ratio);
            pos.z -= bobZ;
            updateLaser = ratio != 65536 || mouseYaw != 0 || horizon != F16(current.horizon) || bobZ != 0;
        }
    }
    RP_WRITE(renderPresentationTap, RP_PASS, pass.target, pos.x, pos.y, pos.z,
             fix16_to_int(angle), fix16_to_int(horizon), sect, pass.clock);
    if (renderPresentationTap && player >= 0)
        for (int j = 0; j < movingCount; ++j)
        {
            int const i = movingGeometry[j];
            RP_WRITE(renderPresentationTap, RP_WORLD_POSITION, i, *geometry[i].value);
        }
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
    renderDrawRoomsQ16(pos.x, pos.y, pos.z, angle, horizon, sect);
    for (int i = 0; i < spritesortcnt; ++i)
    {
        auto &candidate = tsprite[i];
        if ((unsigned)candidate.owner >= LD_MAXSPRITES)
            continue;
        auto const &appearance = pass.appearance[candidate.owner];
        if (appearance.picnum < 0 || appearance.generation != spriteGeneration[candidate.owner])
        {
            // Fresh candidates still use their sector's palette in the v5 draw path.
            if ((unsigned)candidate.sectnum < (unsigned)numsectors)
                candidate.pal = spriteSectorPalette(candidate.sectnum);
            candidate.cstat &= ~CSTAT_SPRITE_YCENTER;
            continue;
        }
        candidate.picnum = appearance.picnum;
        candidate.pal = appearance.palette;
        // The v5 renderer ignores bit 7, which the shared renderers use to center sprites vertically.
        candidate.cstat = (candidate.cstat & ~0xff) | (appearance.flags & ~CSTAT_SPRITE_YCENTER);
    }
    if (updateLaser)
        drawPistolLaser(player, pos, sect, angle, horizon, classic);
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

void drawOverlay(ld_overlay_draw const &draw, bool cameraTarget, int32_t xoff, int32_t yoff)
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

    x += xoff;
    y += yoff;
    if (draw.status && hud_scale != 100)
    {
        int const anchorX = draw.anchor == LD_UI_BOTTOM ? LD_UI_WIDTH / 2 * 65536 : 0;
        int const anchorY = draw.anchor == LD_UI_BOTTOM ? LD_UI_HEIGHT * 65536 : 0;
        x = anchorX + scale(x - anchorX, hud_scale, 100);
        y = anchorY + scale(y - anchorY, hud_scale, 100);
        zoom = scale(zoom, hud_scale, 100);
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
    draw.status = statusOverlay;
    if (overlay)
    {
        if (overlayCount == overlayCapacity)
            ld_fatal("View overlay command capacity exceeded");
        draw.weapon = weaponOverlay;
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
    int range = divscale16(viewWidth, baseView);
    if (fov != 90)
        range = Blrintf(float(range) * tanf(fov * (fPI / 360.f)));
    renderSetAspect(range, dosCanvas ? 65536 : 65536 * 6 / 5);
}

int ld_view_statusbar_top()
{
    int const top = kStatusBarY - (tilesiz[kStatusBarTile].y >> 1) - picanm[kStatusBarTile].yofs;
    return LD_UI_HEIGHT - (LD_UI_HEIGHT - top) * hud_scale / 100;
}

namespace
{
void drawFPS(double prepTime, double drawTime)
{
    static double previousTime, sampleStart;
    static double fps, minFPS, maxFPS;
    static int frameCount, previousMode;

    if (!r_showfps)
    {
        previousMode = 0;
        return;
    }
    double const now = timerGetFractionalTicks();
    double const frameTime = previousMode ? now - previousTime : 0;
    previousTime = now;
    if (!previousMode)
        fps = 0;
    if (!previousMode || (previousMode < 2 && r_showfps >= 2))
    {
        sampleStart = now;
        frameCount = 0;
        minFPS = maxFPS = 0;
    }
    previousMode = r_showfps;

    ++frameCount;
    double const elapsed = now - sampleStart;
    if (elapsed >= 1000.)
    {
        fps = 1000. * frameCount / elapsed;
        minFPS = minFPS ? min(minFPS, fps) : fps;
        maxFPS = max(maxFPS, fps);
        sampleStart = now;
        frameCount = 0;
    }

    auto const area = mapPresentation ? ld_view_window{0, 0, xdim - 1, ydim - 1} : screenWindow();
    bool const small = xdim <= 640;
    int const glyphWidth = small ? 4 : 8;
    int const shadow = paletteGetClosestColor(0, 0, 0);
    int const white = paletteGetClosestColor(255, 255, 255);
    int const red = paletteGetClosestColor(255, 0, 0);
    auto const print = [&](int row, char const *line, bool slow) {
        int const x = max(1, area.right - int(strlen(line)) * glyphWidth);
        int const y = area.top + 1 + row * 10;
        printext256(x + 1, y + 1, shadow, -1, line, small);
        printext256(x, y, slow ? red : white, -1, line, small);
    };

    char line[64];
    Bsnprintf(line, sizeof(line), "%.1f ms, %5.1f fps", frameTime, fps);
    print(0, line, fps > 0 && fps < 30);
    if (r_showfps >= 2)
    {
        Bsnprintf(line, sizeof(line), "max: %5.1f fps", maxFPS);
        print(1, line, maxFPS > 0 && maxFPS < 30);
        Bsnprintf(line, sizeof(line), "min: %5.1f fps", minFPS);
        print(2, line, minFPS > 0 && minFPS < 30);
    }
    if (r_showfps >= 3)
    {
        Bsnprintf(line, sizeof(line), "View prep: %.2f ms + draw: %.2f ms", prepTime, drawTime);
        print(3, line, prepTime + drawTime >= 1000. / 30);
    }
}

void drawMapName()
{
    char builtin[] = "L1.MAP";
    builtin[0] += ps[0].volume;
    builtin[1] += ps[0].level;
    char const *name = userMapFile && !ps[0].volume && !ps[0].level ? userMapFile : builtin;
    for (auto const *p = name; *p; ++p)
        if (*p == '/' || *p == '\\')
            name = p + 1;

    char title[LD_UI_WIDTH];
    int length = 0, width = 0;
    for (auto const *p = name; *p && length < int(sizeof(title)) - 1; ++p)
    {
        unsigned char const ch = *p;
        int const tile = 991 + ch;
        bool const glyph = ch > ' ' && ch < 127 && tilesiz[tile].x > 0;
        int const advance = glyph ? tilesiz[tile].x + 1 : 2;
        if (width + advance > LD_UI_WIDTH - 8)
            break;
        width += advance;
        title[length++] = glyph ? ch : ' ';
    }
    title[length] = 0;
    minitext((LD_UI_WIDTH - width) / 2, 114, title, 0);
}
}

void ld_view_draw_hud_text(short player, bool statusBar, double prepTime, double drawTime)
{
    if (ld_headless || player < 0)
        return;
    drawFPS(prepTime, drawTime);
    if (mapPresentation || (ps[myconnectindex].gm & MODE_MENU))
        return;

    auto const &p = ps[player];
    int const ticks = max(0, lockclock);
    if (hud_showmapname && (ps[myconnectindex].gm & MODE_GAME) && ticks < kMapTitleTicks)
        drawMapName();

    if (hud_stats)
    {
        int const bottom = statusBar ? ld_view_statusbar_top() : LD_UI_HEIGHT;
        int const seconds = ticks / int(LD_CLOCK_HZ);
        char line[64];
        Bsnprintf(line, sizeof(line), "T: %d:%02d.%02d", seconds / 60, seconds % 60,
                  ticks % int(LD_CLOCK_HZ) * 100 / int(LD_CLOCK_HZ));
        ld_render_ui_anchor(LD_UI_BOTTOM_LEFT);
        minitext(2, bottom - 36, line, 0);
        Bsnprintf(line, sizeof(line), "K: %d/%d", p.actors_killed, p.max_actors_killed);
        minitext(2, bottom - 24, line, 0);
        Bsnprintf(line, sizeof(line), "S: %d/%d", p.secret_rooms, p.max_secret_rooms);
        minitext(2, bottom - 12, line, 0);
        ld_render_ui_anchor(LD_UI_CENTER);
    }
}

ld_render_sprites ld_render_current_sprites()
{
    return {indices, candidateCount, picnums, palettes, flags};
}

void ld_view_update_interpolations(short player)
{
    geometryCount = 0;
    for (int i = 0; i < numsectors; ++i)
    {
        geometry[geometryCount++] = {&sector[i].ceilingz, sector[i].ceilingz, 0};
        geometry[geometryCount++] = {&sector[i].floorz, sector[i].floorz, 0};
    }
    for (int i = 0; i < numwalls; ++i)
    {
        geometry[geometryCount++] = {&wall[i].x, wall[i].x, 0};
        geometry[geometryCount++] = {&wall[i].y, wall[i].y, 0};
    }
    for (int i = 0; i < LD_MAXSPRITES; ++i)
    {
        bpos[i].sector = -1;
        if ((unsigned)sprite[i].statnum < MAXSTATUS)
            bpos[i] = spritePosition(i);
    }
    previousView = playerView(player);
    previousPlayer = previousView.owner < 0 ? player : -1;
}

void ld_view_finish_interpolations()
{
    if (previousPlayer >= 0 && previousView.health <= 0 && ps[previousPlayer].health > 0)
        ld_view_reset_player(previousPlayer);
    movingCount = 0;
    for (int i = 0; i < geometryCount; ++i)
        if (*geometry[i].value != geometry[i].previous)
            movingGeometry[movingCount++] = i;

    movingSpriteCount = 0;
    for (int i = 0; i < LD_MAXSPRITES; ++i)
    {
        auto const &old = bpos[i];
        if ((unsigned)sprite[i].statnum >= MAXSTATUS || (unsigned)old.sector >= (unsigned)numsectors)
            continue;
        auto const current = spritePosition(i);
        if ((unsigned)current.sector >= (unsigned)numsectors)
            continue;
        if (old.pos.x != current.pos.x || old.pos.y != current.pos.y ||
            old.pos.z != current.pos.z || old.angle != current.angle)
            movingSprites[movingSpriteCount++] = i;
    }
}

void ld_view_reset_interpolations()
{
    geometryCount = movingCount = movingSpriteCount = 0;
    previousPlayer = -1;
}

void ld_view_reset_sprite(short index)
{
    if ((unsigned)index < LD_MAXSPRITES)
    {
        ++spriteGeneration[index];
        bpos[index].sector = -1;
    }
}

void ld_view_reset_actor_position(short index)
{
    if ((unsigned)index < LD_MAXSPRITES)
        bpos[index].sector = -1;
}

void ld_view_reset_player(short player)
{
    if (previousPlayer == player)
        previousPlayer = -1;
    ld_view_reset_actor_position(ps[player].i);
}

void ld_render_pass(ld_view_pass *pass, int logical, int smoothratio, short player,
                    int32_t mouseYaw, int32_t mousePitch, bool immediateYaw)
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
            ScopedInterpolations const interpolation(smoothratio);
            drawPass(*pass, smoothratio, player, mouseYaw, mousePitch, immediateYaw);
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
        int const j = candidateCount++;
        indices[j] = index;
        picnums[j] = candidate.picnum;
        flags[j] = uint8_t(sprite[index].cstat);
        palettes[j] = spriteSectorPalette(candidate.sectnum);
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

bool ld_view_capture_thumbnail(uint8_t *pixels)
{
    if (ld_headless)
        return false;
    auto const player = playerView(screenpeek);
    ld_view_pass pass{};
    pass.x = player.pos.x;
    pass.y = player.pos.y;
    pass.z = player.pos.z;
    pass.angle = player.angle;
    pass.horizon = player.horizon;
    pass.sector = player.sector;
    pass.target = -1;
    pass.clock = totalclock;
    if (player.owner >= 0)
    {
        auto const &camera = sprite[player.owner];
        pass.x = camera.x;
        pass.y = camera.y;
        pass.z = camera.z;
        pass.angle = camera.ang;
        pass.horizon = clamp<int>(camera.yvel, 0, 199);
        pass.sector = camera.sectnum;
    }
    if ((unsigned)pass.sector >= (unsigned)numsectors)
        return false;

    if (!waloff[kSaveTile])
        tileCreate(kSaveTile, LD_SAVE_THUMB_HEIGHT, LD_SAVE_THUMB_WIDTH);
    if (!waloff[kSaveTile])
        return false;

    // Draw the current rooms without advancing logical view effects or drawing the menu.
    snapshotSpriteAppearance(pass);
    memcpy(pass.sprite_x, renderGet19941230SpriteX(), sizeof(pass.sprite_x));
    auto const clock = ::totalclock;
    auto const aspect = yxaspect, range = viewingrange;
    uint8_t oldTiles[sizeof(::gotpic)];
    memcpy(oldTiles, ::gotpic, sizeof(oldTiles));
    auto *target = reinterpret_cast<uint8_t *>(waloff[kSaveTile]);
    memset(target, 0, LD_SAVE_THUMB_BYTES);
    renderSetTarget(kSaveTile, LD_SAVE_THUMB_HEIGHT, LD_SAVE_THUMB_WIDTH);
    drawPass(pass);
    renderRestoreTarget();
    renderSetAspect(range, aspect);
    ::totalclock = clock;
    memcpy(::gotpic, oldTiles, sizeof(oldTiles));
    memcpy(pixels, target, LD_SAVE_THUMB_BYTES);
    return true;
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
void ld_render_set_weapon_overlay(bool enabled) { weaponOverlay = enabled; }
void ld_render_set_status_overlay(bool enabled) { statusOverlay = enabled; }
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

void ld_render_draw_view_overlay(const ld_overlay_draw *commands, unsigned count,
                                const ld_overlay_draw *previous, unsigned previous_count, int ratio)
{
    unsigned weaponIndex = 0;
    for (unsigned i = 0; i < count; ++i)
    {
        auto const &draw = commands[i];
        if (ratio != 65536 && previousPlayer >= 0 && draw.weapon)
        {
            while (weaponIndex < previous_count && !previous[weaponIndex].weapon)
                ++weaponIndex;
            if (weaponIndex < previous_count)
            {
                auto const &old = previous[weaponIndex++];
                if (old.tile == draw.tile && old.kind == draw.kind && old.flags == draw.flags)
                {
                    int32_t const units = draw.kind == LD_OVERWRITE ? 65536 : 1;
                    drawOverlay(draw, false, interpolate(0, (old.x - draw.x) * units, 65536 - ratio),
                                             interpolate(0, (old.y - draw.y) * units, 65536 - ratio));
                    continue;
                }
            }
        }
        drawOverlay(draw);
    }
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
