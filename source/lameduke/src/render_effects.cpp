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
extern int32_t lavanumdrops, lavanumframes, lavadropx[16], lavadropy[16], lavadropsiz[16];
extern int32_t lavaradcnt[32], lavaradx[32][128], lavarady[32][128], lavadropsizlookup[16];
extern unsigned char lavabakpic[LD_LAVA_FIELD_BYTES], lavainc[LAVASIZ];

typedef enum {
    EFFECT_VISIBILITY, EFFECT_TILE_USED, EFFECT_CLEAR_TILE_FEED,
    EFFECT_VISIBLE_SPRITES, EFFECT_SPRITE_PALETTES, EFFECT_CLOCK,
    EFFECT_CAMERA_HORIZON, EFFECT_CAMERA_SCREEN, EFFECT_WALL, EFFECT_LAVA,
    EFFECT_USER_QUOTE, EFFECT_PLAYER_QUOTE, EFFECT_HUD_PULSE, EFFECT_PAUSE,
    EFFECT_WEAPON_VISIBILITY, EFFECT_SOUND_REQUEST, EFFECT_SOUND_STARTED,
    EFFECT_SOUND_FINISHED
} effect_kind;

typedef struct {
    effect_kind kind;
    int32_t a, b;
    size_t payload;
} effect_event;

typedef struct {
    short source;
    int32_t voice, x, y, z;
} sound_start;

static int recording, no_apply;
static uint64_t rng_calls, frame_rng_start;
static ld_render_effect_counts counts;
static effect_event *events;
static unsigned char *payloads;
static size_t event_count, event_capacity, payload_size, payload_capacity;
static unsigned char replay_lava[LAVA_PIXELS];
static unsigned char lava_input[LAVA_PIXELS];
unsigned char ld_logical_art, ld_lava_evolved;
static int replay_matches;

static void *grow_log(void *buffer, size_t *capacity, size_t needed, size_t item_size)
{
    if (needed <= *capacity)
        return buffer;
    size_t next = *capacity ? *capacity * 2 : 64;
    if (next < needed)
        next = needed;
    void *grown = realloc(buffer, next * item_size);
    if (!grown)
        ld_fatal("cannot allocate render effect log");
    *capacity = next;
    return grown;
}

static unsigned char *record_event(effect_kind kind, int32_t a, int32_t b, size_t bytes)
{
    size_t offset = payload_size;
    payload_size += (bytes + 3) & ~(size_t)3;
    events = static_cast<effect_event *>(grow_log(events, &event_capacity, event_count + 1, sizeof(*events)));
    payloads = static_cast<unsigned char *>(grow_log(payloads, &payload_capacity, payload_size, 1));
    events[event_count++] = (effect_event){kind, a, b, offset};
    return bytes ? payloads + offset : NULL;
}

/* The DOS-compatible libc stream is shared with gameplay. Compound wall
 * and lava events replay through this same entry in the original order. */
static int effect_rand(void)
{
    ++rng_calls;
    return ld_rand();
}

static void animate_visible(short angle, const short *indices, int32_t count,
                            const ld_render_sprites *draw, bool apply);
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

static void apply_event(effect_kind kind, int32_t a, int32_t b, const void *data)
{
    switch (kind) {
    case EFFECT_VISIBILITY: {
        const auto *seen = static_cast<const ld_render_visibility *>(data);
        if (seen->tiles[49 >> 3] & 2)
            ld_render_mark_logical_art(49);
        if (seen->tiles[570 >> 3] & 4)
            ld_render_mark_logical_art(570);
        if (seen->tiles[572 >> 3] & 16)
            ld_render_mark_logical_art(572);
        merge_bits(gotpic, seen->tiles, sizeof(seen->tiles));
        merge_bits(show2dwall, seen->walls, sizeof(seen->walls));
        merge_bits(show2dsprite, seen->sprites, sizeof(seen->sprites));
        break;
    }
    case EFFECT_TILE_USED:
        ld_render_mark_logical_art(a);
        gotpic[(uint32_t)a >> 3] |= 1u << (a & 7);
        break;
    case EFFECT_CLEAR_TILE_FEED:
        gotpic[49 >> 3] &= ~2;
        gotpic[570 >> 3] &= 0xeb;
        break;
    case EFFECT_VISIBLE_SPRITES:
        animate_visible(a, static_cast<const short *>(data), b, nullptr, true);
        break;
    case EFFECT_SPRITE_PALETTES:
        memcpy(spritepal, data, a);
        break;
    case EFFECT_CLOCK:
        totalclocklock = a;
        break;
    case EFFECT_CAMERA_HORIZON:
        sprite[a].yvel = b;
        break;
    case EFFECT_CAMERA_SCREEN:
        if (hittype[a][0] >= 11) {
            LD_ACTOR_SCALAR(hittype[a][0]) = 0;
            if (ps[b].newowner >= 0)
                sprite[a].owner = ps[b].newowner;
        } else
            LD_ACTOR_MODIFY(hittype[a][0])++;
        break;
    case EFFECT_WALL:
        advance_wall(a);
        break;
    case EFFECT_LAVA: {
        const auto *pixels = static_cast<const unsigned char *>(data);
        memcpy(replay_lava, pixels, LAVA_PIXELS);
        advance_lava_field(replay_lava);
        if (a) {
            sample_lava_field(lavabakpic, lavanumframes - 1, replay_lava);
            if (memcmp(replay_lava, pixels + LAVA_PIXELS, LAVA_PIXELS))
                replay_matches = 0;
        } else {
            ld_lava_evolved = 1;
        }
        break;
    }
    case EFFECT_USER_QUOTE:
        user_quote_time--;
        break;
    case EFFECT_PLAYER_QUOTE:
        ps[a].fta[ps[a].ftq]--;
        break;
    case EFFECT_HUD_PULSE:
        hudpulse = a;
        break;
    case EFFECT_PAUSE:
        ud.gamepaused = a;
        break;
    case EFFECT_WEAPON_VISIBILITY:
        if (a)
            visibility++;
        else
            visibility = ud.visibility;
        break;
    case EFFECT_SOUND_REQUEST:
        /* Replay uses the separately logged allocation and completion
         * events, since the device owns the returned voice handle. */
        break;
    case EFFECT_SOUND_STARTED: {
        const auto *started = static_cast<const sound_start *>(data);
        /* Preserve the prototype storing Z in the Y field. */
        sound_voices[a].y = started->y;
        sound_voices[a].y = started->z;
        sound_voices[a].x = started->x;
        sound_voices[a].i = started->source == -1 ? ps[0].i : started->source;
        sound_voices[a].voice = started->voice;
        sound_voices[a].num++;
        break;
    }
    case EFFECT_SOUND_FINISHED:
        if (sound_voices[a].num > 0)
            sound_voices[a].num--;
        break;
    }
}

static void submit(effect_kind kind, int32_t a, int32_t b, const void *data, size_t bytes)
{
    if (no_apply)
        return;
    if (recording) {
        unsigned char *payload = record_event(kind, a, b, bytes);
        if (bytes)
            memcpy(payload, data, bytes);
    }
    apply_event(kind, a, b, data);
}

void ld_render_effect_visibility(const ld_render_visibility *seen)
{
    submit(EFFECT_VISIBILITY, 0, 0, seen, sizeof(*seen));
}

void ld_render_effect_tile_used(int32_t tile)
{
    submit(EFFECT_TILE_USED, tile, 0, NULL, 0);
}

void ld_render_effect_clear_tile_feed(void)
{
    submit(EFFECT_CLEAR_TILE_FEED, 0, 0, NULL, 0);
}

void ld_render_effect_visible_sprites(short angle, const ld_render_sprites *view)
{
    if (recording && view->count) {
        size_t bytes = view->count * sizeof(*view->indices);
        unsigned char *payload = record_event(EFFECT_VISIBLE_SPRITES, angle, view->count, bytes);
        memcpy(payload, view->indices, bytes);
        counts.sprite_visits += view->count;
    }
    animate_visible(angle, view->indices, view->count, view, true);
}

void ld_render_snapshot_sprites(short angle, const ld_render_sprites &view)
{
    animate_visible(angle, view.indices, view.count, &view, false);
}

void ld_render_effect_sprite_palettes(const char *palettes, int32_t count)
{
    if (count)
        submit(EFFECT_SPRITE_PALETTES, count, 0, palettes, count);
}

int32_t ld_render_effect_clock(void)
{
    int32_t clock = totalclock;
    submit(EFFECT_CLOCK, clock, 0, NULL, 0);
    return clock;
}

short ld_render_effect_camera_horizon(short camera)
{
    short horizon = sprite[camera].yvel;
    if (horizon < 0)
        horizon = 0;
    else if (horizon > 199)
        horizon = 199;
    if (horizon != sprite[camera].yvel)
        submit(EFFECT_CAMERA_HORIZON, camera, horizon, NULL, 0);
    return horizon;
}

short ld_render_effect_camera_screen(short screen, short player)
{
    short camera = -1;
    if (hittype[screen][0] >= 11)
        camera = ps[player].newowner >= 0 ? ps[player].newowner : sprite[screen].owner;
    submit(EFFECT_CAMERA_SCREEN, screen, player, NULL, 0);
    return camera;
}

void ld_render_effect_wall(short index)
{
    submit(EFFECT_WALL, index, 0, NULL, 0);
}

void ld_render_effect_lava(unsigned char *tile)
{
    if (no_apply)
        return;
    unsigned char *payload = NULL;
    if (recording) {
        payload = record_event(EFFECT_LAVA, 1, 0, LAVA_PIXELS * 2);
        memcpy(payload, tile, LAVA_PIXELS);
    }
    advance_lava_field(tile);
    sample_lava_field(lavabakpic, lavanumframes - 1, tile);
    if (payload)
        memcpy(payload + LAVA_PIXELS, tile, LAVA_PIXELS);
}

void ld_render_logical_lava(void)
{
    if (ld_lava_evolved)
        sample_lava_field(lavabakpic, lavanumframes - 1, lava_input);
    else
        ld_render_read_art(49, lava_input);
    submit(EFFECT_LAVA, 0, 0, lava_input, sizeof(lava_input));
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
    submit(EFFECT_USER_QUOTE, 0, 0, NULL, 0);
}

void ld_render_effect_player_quote(short player)
{
    submit(EFFECT_PLAYER_QUOTE, player, 0, NULL, 0);
}

short ld_render_effect_hud_pulse(void)
{
    short phase = hudpulse + 128;
    submit(EFFECT_HUD_PULSE, phase, 0, NULL, 0);
    return phase;
}

short ld_render_effect_pause_sign(void)
{
    short phase = ud.gamepaused < 8192 - 348 ? ud.gamepaused + 348 : 8192;
    submit(EFFECT_PAUSE, phase, 0, NULL, 0);
    return phase;
}

void ld_render_effect_weapon_visibility(int flash)
{
    submit(EFFECT_WEAPON_VISIBILITY, flash, 0, NULL, 0);
}

void ld_render_effect_sound_request(short number, short source)
{
    if (no_apply)
        return;
    if (recording) {
        record_event(EFFECT_SOUND_REQUEST, number, source, 0);
        ++counts.sound_requests;
    }
    spritesound(number, source);
}

void ld_render_effect_sound_started(short number, short source, int32_t voice,
                                    int32_t x, int32_t y, int32_t z)
{
    const sound_start started = {source, voice, x, y, z};
    submit(EFFECT_SOUND_STARTED, number, 0, &started, sizeof(started));
}

void ld_render_effect_sound_finished(int32_t number)
{
    submit(EFFECT_SOUND_FINISHED, number, 0, NULL, 0);
}

void ld_render_effect_present_events(void)
{
    if (!no_apply)
        ld_pump_events();
}

void ld_render_effect_record(void)
{
    recording = 1;
    event_count = payload_size = 0;
    counts = (ld_render_effect_counts){0};
    frame_rng_start = rng_calls;
}

ld_render_effect_counts ld_render_effect_record_end(void)
{
    recording = 0;
    counts.events = event_count;
    counts.rng_calls = rng_calls - frame_rng_start;
    return counts;
}

int ld_render_effect_replay(void)
{
    uint64_t original_rng_calls = rng_calls;
    replay_matches = 1;
    for (size_t i = 0; i < event_count; ++i) {
        const effect_event *event = &events[i];
        apply_event(event->kind, event->a, event->b,
                    payloads ? payloads + event->payload : NULL);
    }
    int matches = replay_matches && rng_calls - original_rng_calls == counts.rng_calls;
    rng_calls = original_rng_calls;
    return matches;
}

void ld_render_effect_no_apply(int enabled)
{
    no_apply = enabled;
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
                            const ld_render_sprites *draw, bool apply)
{
    apply = apply && !no_apply;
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
        if (draw && draw->palettes)
            draw->palettes[j] = ld_render_sprite_palette(i, sprite[i].sectnum);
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
            if (draw) {
                draw->flags[j] = flags;
                draw->picnums[j] += k + action[0] + l * hittype[i][3];
            }
            continue;
        }

        if (sprite[i].picnum == 1165) {
            int32_t counter = hittype[i][0] & 3;
            if (draw)
                draw->picnums[j] = 1165 + (counter & 1);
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
            if (draw)
                draw->picnums[j] = 1280 + k + l * 5;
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
                if (draw)
                    draw->picnums[j] = k + 247;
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
            if (draw)
                draw->picnums[j] = k + sprite[i].picnum;
        }
        if (apply && flags != sprite[i].cstat)
            sprite[i].cstat = flags;
        if (draw)
            draw->flags[j] = flags;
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
        if ((effect_rand() & 255) < 16) {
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
                if (effect_rand() & 4)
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
        lavadropx[lavanumdrops] = (effect_rand() & (LAVASIZ - 1));
        lavadropy[lavanumdrops] = (effect_rand() & (LAVASIZ - 1));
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
