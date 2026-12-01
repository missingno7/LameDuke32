#include "game_engine.h"
#include "cache1d.h"

uint8_t renderGet19941230SectorSpritePalette(int16_t sectnum);

namespace lameduke
{
#include "ld_render_effects.h"
#include "ld_actor_state.h"
#include "ld_con_ref.h"

#include "records.h"

extern struct player_struct ps[17];
extern struct user_defs ud;
extern struct animwalltype animwall[];
extern struct sound_voice sound_voices[39];
extern int32_t totalclock;
extern int32_t totalclocklock;
extern short hudpulse, user_quote_time;

enum { FORCEFIELD = 1184, LAVASIZ = LD_LAVA_SIZE, LAVALOGSIZ = 7, LAVAMAXDROPS = 16,
       LAVA_PIXELS = LAVASIZ * LAVASIZ };
int32_t lavanumdrops, lavanumframes;
unsigned char lavabakpic[LD_LAVA_FIELD_BYTES];
int32_t lavadropx[LAVAMAXDROPS], lavadropy[LAVAMAXDROPS], lavadropsiz[LAVAMAXDROPS];
static int32_t lavadropsizlookup[LAVAMAXDROPS];
static int32_t lavaradcnt[32], lavaradx[32][128], lavarady[32][128];
static unsigned char lavainc[LD_LAVA_SIZE];

/* Ken Silverman's lava/water effect (Ken-Build GAME.C initlava/movelava; BUILD.TXT 9/29/94). LameDuke uses
   at most 16 drops and the palette base 64 where Ken's June-1995 GAME.C has 32 drops and 192. */
/* Ken's lava/slime effect: precompute drop rings and the per-row wave ramp (K95 GAME.C initlava). */
void initlava(void)
{
    int32_t x, y, z, r;

    for (x = -16; x <= 16; x++)
        for (y = -16; y <= 16; y++)
        {
            r = ksqrt(x * x + y * y);
            lavaradx[r][lavaradcnt[r]] = x;
            lavarady[r][lavaradcnt[r]] = y;
            lavaradcnt[r]++;
        }

    for (z = 0; z < LAVAMAXDROPS; z++)
        lavadropsizlookup[z] = 8 / (ksqrt(z) + 1);

    for (z = 0; z < LD_LAVA_SIZE; z++)
        lavainc[z] = klabs((((z ^ 17) >> 4) & 7) - 4) + 12;

    lavanumdrops = 0;
    lavanumframes = 0;
}

static unsigned char lava_input[LAVA_PIXELS];
unsigned char ld_logical_art, ld_lava_evolved;

static void animate_visible(short angle, const short *indices, int32_t count,
                            const ld_render_sprites &draw, bool apply);
static void advance_wall(short index);
static void advance_lava_field(unsigned char *field);
static void sample_lava_field(const unsigned char *field, int32_t phase, unsigned char *samples);

static void merge_bits(char *target, const unsigned char *bits, size_t count)
{
    for (size_t i = 0; i < count; ++i)
        target[i] |= bits[i];
}

static unsigned art_bit(short tile)
{
    switch (tile) {
    case 49: return 1;
    case 570: return 2;
    case 572: return 4;
    default: return 0;
    }
}

void ld_render_mark_logical_art(short tile)
{
    unsigned bit = art_bit(tile);
    if (bit && tilesiz[tile].x > 0 && tilesiz[tile].y > 0)
        ld_logical_art |= bit;
}

int ld_render_art_resident(short tile)
{
    return (ld_logical_art & art_bit(tile)) != 0;
}

void ld_render_effect_visibility(const ld_render_visibility *seen)
{
    if (seen->tiles[49 >> 3] & 2)
        ld_render_mark_logical_art(49);
    if (seen->tiles[570 >> 3] & 4)
        ld_render_mark_logical_art(570);
    if (seen->tiles[572 >> 3] & 16)
        ld_render_mark_logical_art(572);
    merge_bits(gotpic, seen->tiles, sizeof(seen->tiles));
    merge_bits(show2dwall, seen->walls, sizeof(seen->walls));
    merge_bits(show2dsprite, seen->sprites, sizeof(seen->sprites));
}

void ld_render_effect_tile_used(int32_t tile)
{
    ld_render_mark_logical_art(tile);
    gotpic[(uint32_t)tile >> 3] |= 1u << (tile & 7);
}

void ld_render_effect_clear_tile_feed(void)
{
    gotpic[49 >> 3] &= ~2;
    gotpic[570 >> 3] &= 0xeb;
}

void ld_render_effect_visible_sprites(short angle, const ld_render_sprites *view)
{
    animate_visible(angle, view->indices, view->count, *view, true);
}

void ld_render_snapshot_sprites(short angle, const ld_render_sprites &view)
{
    animate_visible(angle, view.indices, view.count, view, false);
}

void ld_render_effect_sprite_palettes(const char *palettes, int32_t count)
{
    if (count)
        memcpy(spritepal, palettes, count);
}

int32_t ld_render_effect_clock(void)
{
    totalclocklock = totalclock;
    return totalclocklock;
}

short ld_render_effect_camera_horizon(short camera)
{
    auto &horizon = sprite[camera].yvel;
    horizon = clamp<int>(horizon, 0, 199);
    return horizon;
}

short ld_render_effect_camera_screen(short screen, short player)
{
    if (hittype[screen][0] >= 11) {
        LD_ACTOR_SCALAR(hittype[screen][0]) = 0;
        if (ps[player].newowner >= 0)
            sprite[screen].owner = ps[player].newowner;
        return sprite[screen].owner;
    }
    LD_ACTOR_MODIFY(hittype[screen][0])++;
    return -1;
}

void ld_render_effect_wall(short index)
{
    advance_wall(index);
}

void ld_render_effect_lava(unsigned char *tile)
{
    advance_lava_field(tile);
    sample_lava_field(lavabakpic, lavanumframes - 1, tile);
}

void ld_render_logical_lava(void)
{
    if (ld_lava_evolved)
        sample_lava_field(lavabakpic, lavanumframes - 1, lava_input);
    else
        ld_render_read_art(49, lava_input);
    advance_lava_field(lava_input);
    ld_lava_evolved = 1;
}

void ld_render_snapshot_lava(ld_lava_view *view)
{
    view->evolved = ld_lava_evolved;
    if (view->evolved) {
        view->phase = lavanumframes - 1;
        memcpy(view->field, lavabakpic, sizeof(view->field));
    }
}

void ld_render_present_lava(const ld_lava_view *view)
{
    if (!view->evolved || tilesiz[49].x != LAVASIZ || tilesiz[49].y != LAVASIZ)
        return;
    if (waloff[49] == 0)
        loadtile(49);
    if (!waloff[49])
        return;
    walock[49] = CACHE1D_LOCKED;
    unsigned char pixels[LAVA_PIXELS];
    sample_lava_field(view->field, view->phase, pixels);
    auto *tile = reinterpret_cast<unsigned char *>(waloff[49]);
    if (memcmp(tile, pixels, sizeof pixels))
    {
        memcpy(tile, pixels, sizeof pixels);
        tileInvalidate(49, -1, -1);
    }
}

void ld_render_effect_user_quote(void)
{
    user_quote_time--;
}

void ld_render_effect_player_quote(short player)
{
    ps[player].fta[ps[player].ftq]--;
}

short ld_render_effect_hud_pulse(void)
{
    hudpulse += 128;
    return hudpulse;
}

short ld_render_effect_pause_sign(void)
{
    ud.gamepaused = min(int(ud.gamepaused) + 348, 8192);
    return ud.gamepaused;
}

void ld_render_effect_weapon_visibility(int flash)
{
    if (flash)
        visibility++;
    else
        visibility = ud.visibility;
}

void ld_render_effect_sound_request(short number, short source)
{
    spritesound(number, source);
}

void ld_render_effect_sound_started(short number, short source, int32_t voice,
                                    int32_t x, int32_t /* y */, int32_t z)
{
    auto &sound = sound_voices[number];
    // The prototype wrote Z into the Y field and left Z unchanged.
    sound.y = z;
    sound.x = x;
    sound.i = source == -1 ? ps[0].i : source;
    sound.voice = voice;
    sound.num++;
}

void ld_render_effect_sound_finished(int32_t number)
{
    if (sound_voices[number].num > 0)
        sound_voices[number].num--;
}

uint8_t ld_render_sprite_palette(short index, short sectnum)
{
    uint8_t const palette = renderGet19941230SectorSpritePalette(sectnum);
    if ((unsigned)index >= LD_MAXSPRITES)
        return palette;

    auto const &s = sprite[index];
    if (!(s.xrepeat | s.yrepeat))
        return palette;

    // FUN_000139fc clears BULLET's scan palette before the actor-action branch.
    if (s.picnum == 389)
        return 0;
    if (s.picnum != 283)
        return palette;

    // APLAYER's override is in the fallback branch for actors with no action.
    auto const &action = *ld_actor_cell_type(index, 4);
    if (ld_con_actor_header(s.picnum) && action.kind == LD_CON_SCRIPT_REFERENCE &&
        action.value <= LD_CON_SCRIPT_WORDS - LD_ACTOR_ACTION_WORDS)
        return palette;
    if ((unsigned)s.sectnum >= (unsigned)numsectors || sector[s.sectnum].floorpal == 2)
        return palette;

    return s.owner >= 0 && (unsigned)s.yvel < ARRAY_SIZE(ps) ? ps[s.yvel].palookup : 0;
}

/* Choose rotation/animation frames for visible sprites. Duke Nukem 3D 1.5 keeps the name (Ken's analyzesprites). */
static void animate_visible(short daang, const short *indices, int32_t count,
                            const ld_render_sprites &draw, bool apply)
{
    short j, k;
    int32_t l;

    for (j = 0; j < count; j++) {
        short i; /* COMPILER_STEERED: the sprite index belongs to this iteration. */

        i = indices[j];
        unsigned char flags = sprite[i].cstat;
        if ((sprite[i].xrepeat | sprite[i].yrepeat) == 0)
            continue;
        const int32_t *action = ld_con_actor_header(sprite[i].picnum)
            ? ld_actor_script_span(i, 4, LD_ACTOR_ACTION_WORDS) : nullptr;
        if (draw.palettes)
            draw.palettes[j] = ld_render_sprite_palette(i, sprite[i].sectnum);
        if (action) {
            l = action[2];
            if (l < 0) {
                flags |= 16;
                l = -l;
            } else {
                flags &= ~16;
            }
            switch (l) {
                case 2:
                    k = (((sprite[i].ang + 3200 - daang) & 2047) >> 8) & 1;
                    break;
                case 3:
                    k = (((sprite[i].ang + 3200 - daang) & 2047) / 192) % 5;
                    if (k > 2) {
                        flags |= 4;
                        k = 4 - k;
                    } else {
                        flags &= ~4;
                    }
                    break;
                case 5:
                    k = (((sprite[i].ang + 3200 - daang) & 2047) >> 8) & 7;
                    if (k > 4) {
                        k = 8 - k;
                        flags |= 4;
                    } else {
                        flags &= ~4;
                    }
                    break;
                case 7:
                    k = ((sprite[i].ang + 3200 - daang) & 2047) / 170;
                    if (k > 6) {
                        k = 12 - k;
                        flags |= 4;
                    } else {
                        flags &= ~4;
                    }
                    break;
                case 8:
                    k = (((sprite[i].ang + 3200 - daang) & 2047) >> 8) & 7;
                    break;
                default:
                    k = 0;
                    break;
            }
            if (apply)
                sprite[i].cstat = flags;
            draw.flags[j] = flags;
            draw.picnums[j] += k + action[0] + l * hittype[i][3];
            continue;
        }

        if (sprite[i].picnum == 1165) {
            int32_t counter = hittype[i][0] & 3;
            draw.picnums[j] = 1165 + (counter & 1);
            counter = (counter + 1) & 3;
            if (apply) {
                LD_ACTOR_MODIFY(hittype[i][0])++;
                LD_ACTOR_MODIFY(hittype[i][0]) &= 3;
                counter = hittype[i][0];
            }
            flags |= 12;
            if (counter > 1)
                flags &= ~4;
            if (counter > 2)
                flags &= ~12;
        } else if (sprite[i].picnum == 1280) {
            k = (((sprite[i].ang + 3200 - daang) & 2047) >> 8) & 7;
            l = hittype[i][0];
            if (k > 4) {
                if (l == 2)
                    l--;
                else if (l == 1)
                    l++;
                k = 8 - k;
                flags |= 4;
            } else {
                flags &= ~4;
            }
            draw.picnums[j] = 1280 + k + l * 5;
        } else if (sprite[i].picnum == 263 || sprite[i].picnum == 264) {
            if (hittype[i][0] != 0) {
                k = (((sprite[i].ang + 3200 - daang) & 2047) >> 8) & 7;
                if (k > 4) {
                    k = 8 - k;
                    flags |= 4;
                } else {
                    flags &= ~4;
                }
                if (sprite[i].zvel < 0)
                    k += (hittype[i][1] & 1) * 5;
                draw.picnums[j] = k + 247;
            }
        } else if (sprite[i].picnum >= 930 && sprite[i].picnum <= 931) {
            k = (((sprite[i].ang + 3200 - daang) & 2047) >> 8) & 7;
            if (k > 4) {
                k = 8 - k;
                flags |= 4;
            } else {
                flags &= ~4;
            }
            if (sprite[i].picnum == 931)
                k--;
            if (hittype[i][4] == 1)
                k += 5;
            draw.picnums[j] = k + sprite[i].picnum;
        }
        if (apply && flags != sprite[i].cstat)
            sprite[i].cstat = flags;
        draw.flags[j] = flags;
    }
}

static void advance_wall(short p)
{
    short i = animwall[p].wallnum, t;

    switch (wall[i].picnum) {
    case 819: case 820: case 821: case 822:
        if (wall[i].picnum == 822)
            wall[i].picnum = 819;
        else
            wall[i].picnum++;
        break;
    case 823: case 824: case 825: case 826:
        if (wall[i].picnum == 826)
            wall[i].picnum = 823;
        else
            wall[i].picnum++;
        break;
    case 860: case 861: case 862: case 863:
        if (wall[i].picnum == 859)
            wall[i].picnum = 860;
        else
            wall[i].picnum++;
        break;
    case 864: case 865: case 866: case 867:
        if (wall[i].picnum == 867)
            wall[i].picnum = 864;
        else
            wall[i].picnum++;
        break;
    case 764: case 765: case 766: case 767:
        if ((ld_rand() & 255) < 16) {
            animwall[p].tag = wall[i].picnum;
            wall[i].picnum = 761;
        }
        break;
    case 761: case 762: case 763:
        wall[i].picnum = (short)animwall[p].tag;
        break;
    default:
        switch (wall[i].overpicnum) {
        case FORCEFIELD: case FORCEFIELD + 1: case FORCEFIELD + 2:
            t = (short)animwall[p].tag;
            if (wall[i].cstat & 254) {
                wall[i].xpanning += engineGetSineTable()[(t + 512) & 2047] >> 12;
                wall[i].ypanning += engineGetSineTable()[t & 2047] >> 12;
                animwall[p].tag += 128;
                if (++wall[i].overpicnum > FORCEFIELD + 2)
                    wall[i].overpicnum = FORCEFIELD;
                if (ld_rand() & 4)
                    wall[i].cstat ^= 128;
            }
            break;
        }
        break;
    }
}

/* Advance the drop list and save the padded, five-bit wave field. */
static void advance_lava_field(unsigned char *dapic)
{
    int32_t x, y, z, zx, dalavadropsiz, dadropsizlookup, offs;
    int32_t dalavax, dalavay;

    z = 3;
    if (lavanumdrops + z >= LAVAMAXDROPS)
        z = LAVAMAXDROPS - lavanumdrops - 1;
    while (z >= 0)
    {
        lavadropx[lavanumdrops] = (ld_rand() & (LAVASIZ - 1));
        lavadropy[lavanumdrops] = (ld_rand() & (LAVASIZ - 1));
        lavadropsiz[lavanumdrops] = 1;
        lavanumdrops++;
        z--;
    }

    z = lavanumdrops - 1;
    while (z >= 0)
    {
        dadropsizlookup = lavadropsizlookup[lavadropsiz[z]] * (((z & 1) << 1) - 1);
        dalavadropsiz = lavadropsiz[z];
        dalavax = lavadropx[z]; dalavay = lavadropy[z];
        for (zx = lavaradcnt[lavadropsiz[z]] - 1; zx >= 0; zx--)
        {
            offs = (((lavaradx[dalavadropsiz][zx] + dalavax) & (LAVASIZ - 1)) << LAVALOGSIZ);
            offs += ((lavarady[dalavadropsiz][zx] + dalavay) & (LAVASIZ - 1));
            dapic[offs] += dadropsizlookup;
            if (dapic[offs] < 64) dapic[offs] = 64;
        }

        lavadropsiz[z]++;
        if (lavadropsiz[z] > 10)
        {
            lavanumdrops--;
            lavadropx[z] = lavadropx[lavanumdrops];
            lavadropy[z] = lavadropy[lavanumdrops];
            lavadropsiz[z] = lavadropsiz[lavanumdrops];
        }
        z--;
    }

        /* Back up dapic with 1 pixel extra on each boundary
           (to prevent anding for wrap-around) */
    const unsigned char *source = dapic;
    unsigned char *dest = lavabakpic + LAVASIZ + 3;
    for (x = 0; x < LAVASIZ; x++)
    {
			ld_copybuf((intptr_t)source, (intptr_t)dest, LAVASIZ >> 2);
        source += LAVASIZ;
        dest += LAVASIZ + 2;
    }
    for (y = 0; y < LAVASIZ; y++)
    {
        lavabakpic[y + 1] = dapic[y + ((LAVASIZ - 1) << LAVALOGSIZ)];
        lavabakpic[y + 1 + (LAVASIZ + 1) * (LAVASIZ + 2)] = dapic[y];
    }
    for (x = 0; x < LAVASIZ; x++)
    {
        lavabakpic[(x + 1) * (LAVASIZ + 2)] = dapic[(x << LAVALOGSIZ) + (LAVASIZ - 1)];
        lavabakpic[(x + 1) * (LAVASIZ + 2) + (LAVASIZ + 1)] = dapic[x << LAVALOGSIZ];
    }
    lavabakpic[0] = dapic[LAVASIZ * LAVASIZ - 1];
    lavabakpic[LAVASIZ + 1] = dapic[LAVASIZ * (LAVASIZ - 1)];
    lavabakpic[(LAVASIZ + 2) * (LAVASIZ + 1)] = dapic[LAVASIZ - 1];
    lavabakpic[(LAVASIZ + 2) * (LAVASIZ + 2) - 1] = dapic[0];

    for (z = (LAVASIZ + 2) * (LAVASIZ + 2) - 4; z >= 0; z -= 4)
    {
        lavabakpic[z + 0] &= 31;
        lavabakpic[z + 1] &= 31;
        lavabakpic[z + 2] &= 31;
        lavabakpic[z + 3] &= 31;
    }

    lavanumframes++;
}

static void sample_lava_field(const unsigned char *field, int32_t phase, unsigned char *samples)
{
    for (int32_t x = LAVASIZ - 1; x >= 0; x--)
    {
        int32_t offs = (x + 1) * (LAVASIZ + 2) + 1;
        unsigned char *ptr = samples + (x << LAVALOGSIZ);
        int32_t zx = (x + phase) & (LAVASIZ - 1);

        int32_t offs2 = LAVASIZ - 1;
        for (int32_t y = offs; y < offs + LAVASIZ; y++)
        {
            unsigned char dat = lavainc[(offs2--) & zx];
            dat += field[y - (LAVASIZ + 2) - 1];
            dat += field[y - (LAVASIZ + 2)];
            dat += field[y - (LAVASIZ + 2) + 1];
            dat += field[y - 1];
            dat += field[y + 1];
            dat += field[y + (LAVASIZ + 2)];
            dat += field[y + (LAVASIZ + 2) - 1];
            *ptr++ = (dat >> 3) + 64;
        }
    }
}

} // namespace lameduke
