/* Native single-player snapshots. The in-memory staging object has no wire
 * ABI. Both directions use the same field order and widths below. */
#include "ld_platform.h"
#include "../engine/build.h"
#include "records.h"
#include "game.h"
#include "ld_actor_state.h"
#include "ld_animation.h"
#include "ld_con_ref.h"
#include "ld_savegame.h"
#include "ld_v5_io.h"
#include "sounds.h"
#include <errno.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

enum { PLAYER_ROWS = 17, ANIMWALLS = 256, MOTION_POINTS = 1024,
       LAVA_DROPS = 16, SAVE_HEADER_BYTES = 36,
       SAVE_PAYLOAD_LIMIT = 1 << 20, BOARD_SOURCE_LIMIT = 1 << 20 };
static const uint8_t save_magic[8] = {'L','D','S','A','V','E',0,0};

#define SESSION_FIELDS(F) \
    F(s16, short, numsectors) F(s16, short, numwalls) F(s16, short, numextras) \
    F(s16, short, numanimwalls) F(s32, long, tempwallptr) F(s32, int32_t, animatecnt) \
    F(u8, unsigned char, level_tick_state) F(s32, long, randomseed) F(u8, char, parallaxtype) \
    F(u32, uint32_t, ld_libc_rand_state) F(s16, short, randomstash) \
    F(s32, long, lockclock) F(s32, volatile long, totalclock) F(s32, long, totalclocklock) \
    F(u32, ld_con_ref, ld_con_instruction) F(u8, char, killit_flag) \
    F(s16, short, cached_cansee) F(s16, short, hit_sprite) \
    F(s16, short, neartagsprite) F(s16, short, neartagsector) F(s16, short, neartagwall) \
    F(s32, long, neartaghitdist) F(s16, short, camsprite) F(s16, short, screenpeek) \
    F(u32, ld_quote_source, user_quote_source) F(s16, short, user_quote_time) \
    F(s16, short, hudpulse) F(u8, unsigned char, synctics) F(u8, unsigned char, typemessageleng) \
    F(s32, long, vel) F(s32, long, svel) F(s32, long, angvel) \
    F(s32, long, lavanumdrops) F(s32, long, lavanumframes)

#define SESSION_ARRAYS(F) \
    F(s16, short, headspritesect, MAXSECTORS+1) F(s16, short, headspritestat, MAXSTATUS+1) \
    F(s16, short, prevspritesect, MAXSPRITES) F(s16, short, prevspritestat, MAXSPRITES) \
    F(s16, short, nextspritesect, MAXSPRITES) F(s16, short, nextspritestat, MAXSPRITES) \
    F(s32, long, msx, MOTION_POINTS) F(s32, long, msy, MOTION_POINTS) \
    F(u32, unsigned long, syncbits, PLAYER_ROWS) F(u32, unsigned long, osyncbits, PLAYER_ROWS) \
    F(s8, signed char, syncvel, PLAYER_ROWS) F(s8, signed char, osyncvel, PLAYER_ROWS) \
    F(s8, signed char, syncsvel, PLAYER_ROWS) F(s8, signed char, osyncsvel, PLAYER_ROWS) \
    F(s8, signed char, syncangvel, PLAYER_ROWS) F(s8, signed char, osyncangvel, PLAYER_ROWS) \
    F(u8, unsigned char, typemessage, 80) \
    F(u8, char, show2dwall, MAXWALLS/8) F(u8, char, show2dsprite, MAXSPRITES/8) \
    F(s32, long, lavadropx, LAVA_DROPS) F(s32, long, lavadropy, LAVA_DROPS) \
    F(s32, long, lavadropsiz, LAVA_DROPS)

#define DECLARE_FIELD(wire, type, name) extern type name;
#define DECLARE_ARRAY(wire, type, name, count) extern type name[count];
SESSION_FIELDS(DECLARE_FIELD)
SESSION_ARRAYS(DECLARE_ARRAY)
#undef DECLARE_FIELD
#undef DECLARE_ARRAY

extern struct player_struct ps[PLAYER_ROWS];
extern struct animwalltype animwall[ANIMWALLS];
extern struct user_defs ud;
extern short numplayers, myconnectindex, connecthead, connectpoint2[16];
extern long recstat, reccnt, mapversion, current_menu;

extern int precache(void);
extern void vscrn(short player);
extern void loadtile(short tile);
extern int qsetmode640350(void);
extern void setgamemode(void);

struct saved_cell { int32_t bits; ld_con_value type; };
struct saved_animation { ld_world_ref target; int16_t sector; int32_t goal, velocity; };
struct snapshot {
#define STAGE_FIELD(wire, type, name) type name;
#define STAGE_ARRAY(wire, type, name, count) type name[count];
    SESSION_FIELDS(STAGE_FIELD)
    SESSION_ARRAYS(STAGE_ARRAY)
#undef STAGE_FIELD
#undef STAGE_ARRAY
    int16_t paused, camera;
    uint8_t effect_tiles; /* Pending visibility effects for lava, mirror and water. */
    struct ld_sound_snapshot sound;
    struct sectortype sectors[MAXSECTORS];
    struct walltype walls[MAXWALLS];
    struct spritetype sprites[MAXSPRITES];
    struct extratype extras[MAXEXTRAS];
    struct player_struct players[PLAYER_ROWS];
    struct saved_cell actors[LD_ACTOR_ROWS][LD_ACTOR_CELLS];
    struct animwalltype animwalls[ANIMWALLS];
    struct saved_animation animations[LD_ANIMATION_CAPACITY];
};

static char error_text[120];
const char *ld_savegame_error(void) { return error_text; }

static int reject(const char *message)
{
    snprintf(error_text, sizeof(error_text), "%s", message);
    return 0;
}

static int bad_index(const char *message, unsigned index)
{
    snprintf(error_text, sizeof(error_text), "%s %u", message, index);
    return 0;
}

static uint32_t read32(const uint8_t *p)
{
    return ld_v5_read_u16(p) | ((uint32_t)ld_v5_read_u16(p+2) << 16);
}

static uint64_t read64(const uint8_t *p)
{
    return read32(p) | ((uint64_t)read32(p+4) << 32);
}

static void write32(uint8_t *p, uint32_t value)
{
    ld_v5_write_u16(p, (uint16_t)value);
    ld_v5_write_u16(p+2, (uint16_t)(value >> 16));
}

static void write64(uint8_t *p, uint64_t value)
{
    write32(p, (uint32_t)value);
    write32(p+4, (uint32_t)(value >> 32));
}

static uint32_t checksum(const uint8_t *data, size_t len)
{
    uint32_t crc = UINT32_MAX;
    for (size_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for (unsigned bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ (UINT32_C(0xedb88320) & (0u - (crc & 1u)));
    }
    return ~crc;
}

#define FNV_START UINT64_C(14695981039346656037)
static uint64_t hash_bytes(uint64_t hash, const void *data, size_t len)
{
    const uint8_t *bytes = data;
    for (size_t i = 0; i < len; ++i)
        hash = (hash ^ bytes[i]) * UINT64_C(1099511628211);
    return hash;
}

/* The contract seed uses a process-local projection for tagged references.
 * Use their historical projection on disk and reproject only those tags on
 * import. Once the bytecode lane fixes the base these operations are identity. */
static uint32_t wire_actor_bits(struct saved_cell cell)
{
    if (cell.type.kind == LD_CON_SCRIPT_REFERENCE)
        return LD_CON_HISTORICAL_SCRIPT_BASE + 4u * cell.type.value;
    return (uint32_t)cell.bits;
}

static int con_identity(uint64_t *identity)
{
    const ld_con_metadata *metadata = ld_con_compiled_metadata();
    uint64_t hash = FNV_START;
    uint8_t wire[12];
    for (unsigned i = 0; i < LD_CON_SCRIPT_WORDS; ++i) {
        const ld_con_value type = metadata->words[i];
        ld_con_value observation;
        int result = ld_con_observe_script_word(i, &observation);
        if (result == LD_CON_OBSERVATION_INVALID)
            return bad_index("Inconsistent compiled CON word", i);
        if (result == LD_CON_OBSERVATION_ADDRESS_EXPRESSION &&
            ld_con_reference_base() != LD_CON_HISTORICAL_SCRIPT_BASE)
            return reject("Save CON address expression needs fixed projection");
        write32(wire, wire_actor_bits((struct saved_cell){script[i], type}));
        write32(wire+4, type.kind);
        write32(wire+8, type.value);
        hash = hash_bytes(hash, wire, sizeof(wire));
    }
    for (unsigned i = 0; i < LD_CON_ACTOR_TILES; ++i) {
        write32(wire, ld_con_actor_roots[i]);
        hash = hash_bytes(hash, wire, 4);
    }
    hash = hash_bytes(hash, music_fn, sizeof(music_fn));
    *identity = hash_bytes(hash, env_music_fn, sizeof(env_music_fn));
    return 1;
}

static int board_identity(const struct player_struct *player, uint64_t *identity)
{
    char name[] = "L1.MAP";
    if (player->volume >= LD_MUSIC_EPISODES || player->level >= LD_MUSIC_LEVELS)
        return reject("Invalid save episode or level");

    name[0] += player->volume;
    name[1] += player->level;
    FILE *file = ld_fopen(name, "rb");
    if (!file)
        return reject("Save board source is missing");

    uint8_t buffer[8192];
    uint64_t hash = FNV_START;
    size_t length = 0, bytes;
    while ((bytes = fread(buffer, 1, sizeof(buffer), file)) > 0) {
        length += bytes;
        if (length > BOARD_SOURCE_LIMIT) {
            fclose(file);
            return reject("Save board source is oversized");
        }
        hash = hash_bytes(hash, buffer, bytes);
    }
    int failed = ferror(file);
    if (fclose(file) || failed || length < 20)
        return reject("Cannot read save board source");

    *identity = hash;
    return 1;
}

struct codec { uint8_t *next; size_t left; int reading, failed; };

static uint8_t *take(struct codec *io, size_t len)
{
    if (io->failed || io->left < len) {
        io->failed = 1;
        return NULL;
    }
    uint8_t *bytes = io->next;
    io->next += len;
    io->left -= len;
    return bytes;
}

static uint8_t io_u8(struct codec *io, uint8_t value)
{
    uint8_t *p = take(io, 1);
    if (!p) return 0;
    if (io->reading) return *p;
    return *p = value;
}

static int8_t io_s8(struct codec *io, int8_t value)
{
    uint8_t bits = io_u8(io, (uint8_t)value);
    return bits <= INT8_MAX ? bits : -1 - (UINT8_MAX - bits);
}

static int16_t io_s16(struct codec *io, int16_t value)
{
    uint8_t *p = take(io, 2);
    if (!p) return 0;
    if (!io->reading) {
        ld_v5_write_u16(p, (uint16_t)value);
        return value;
    }
    uint16_t bits = ld_v5_read_u16(p);
    return bits <= INT16_MAX ? bits : -1 - (UINT16_MAX - bits);
}

static uint32_t io_u32(struct codec *io, uint32_t value)
{
    uint8_t *p = take(io, 4);
    if (!p) return 0;
    if (io->reading) return read32(p);
    write32(p, value);
    return value;
}

static int32_t io_s32(struct codec *io, int32_t value)
{
    uint32_t bits = io_u32(io, (uint32_t)value);
    return bits <= INT32_MAX ? (int32_t)bits : -1 - (int32_t)(UINT32_MAX - bits);
}

static void io_player(struct codec *io, struct player_struct *p)
{
#define P(wire, member) p->member = io_##wire(io, p->member)
    P(s16, i); P(s32, dimensionmode); P(s32, zoom);
    P(s32, posx); P(s32, posy); P(s32, posz); P(s32, horiz);
    P(s32, oposx); P(s32, oposy); P(s32, oposz); P(s32, poszv);
    P(s32, startposx); P(s32, startposy); P(s32, startposz);
    P(u32, score); P(s32, bobcounter);
    P(s16, ang); P(s16, startang); P(s16, oang); P(s16, cursectnum);
    P(s16, startsectnum); P(s16, look_ang); P(s16, screen_size);
    P(s16, ammo_amount); P(s16, ammo_bat_amount); P(s16, ammo_h_amount); P(s16, ammo_r_amount);
    P(s16, health); P(s16, newowner); P(s16, holoduke_on); P(s16, jumping_counter);
    P(s16, airleft); P(s16, last_weapon);
    for (unsigned j = 0; j < 13; ++j) { P(s16, fta[j]); }
    P(s16, ftq); P(s16, kickback_pic); P(s16, current_weapon); P(s16, somethingonplayer);
    P(s16, on_crane); P(s16, one_parallax_sectnum); P(u32, music); P(u8, gm);
    P(u8, weapon_clock); P(u8, skill); P(u8, level); P(u8, volume); P(u8, on_ground);
    P(u8, hbomb_on); P(u8, knee_sequence); P(u8, show_inventory); P(u8, scuba_on);
    P(u8, jetpack_on); P(u8, steroids_on); P(u8, shield_amount);
    for (unsigned j = 0; j < 5; ++j) { P(u8, inventory[j]); }
    for (unsigned j = 0; j < 5; ++j) { P(u8, gotweapon[j]); }
    P(u8, weapon_pos); P(u8, toggle_key_flag); P(u8, knuckle_incs); P(u8, knee_flash);
    P(u8, walking_snd_toggle); P(u8, interface_toggle_flag); P(u8, palookup); P(u8, hard_landing);
    P(u8, max_secret_rooms); P(u8, secret_rooms); P(u8, fire_flag); P(u8, max_squashable);
    P(u8, squashable); P(u8, max_actors_killed); P(u8, actors_killed);
#undef P
}

static void io_sound(struct codec *io, struct ld_sound_snapshot *sound)
{
    sound->toggle = io_u8(io, sound->toggle);
    sound->last_handle = io_s32(io, sound->last_handle);
    for (unsigned i = 0; i < NUM_SOUNDS; ++i) {
        struct sound_voice *voice = &sound->latest[i];
        voice->x = io_s32(io, voice->x);
        voice->y = io_s32(io, voice->y);
        voice->z = io_s32(io, voice->z);
        voice->i = io_s16(io, voice->i);
        voice->voice = io_s32(io, voice->voice);
        voice->num = io_u8(io, voice->num);
    }
    for (unsigned i = 0; i < LD_SOUND_VOICE_LIMIT; ++i) {
        struct ld_logical_voice *voice = &sound->active[i];
        voice->handle = io_s32(io, voice->handle);
        voice->remaining = io_u32(io, voice->remaining);
        voice->sound = io_u8(io, voice->sound);
        voice->angle = io_u8(io, voice->angle);
        voice->distance = io_u8(io, voice->distance);
    }
}

static void io_snapshot(struct codec *io, struct snapshot *s)
{
#define FIELD(wire, type, name) s->name = io_##wire(io, s->name);
#define ARRAY(wire, type, name, count) \
    for (unsigned j = 0; j < (count); ++j) s->name[j] = io_##wire(io, s->name[j]);
    SESSION_FIELDS(FIELD)
    SESSION_ARRAYS(ARRAY)
#undef FIELD
#undef ARRAY
    s->paused = io_s16(io, s->paused);
    s->camera = io_s16(io, s->camera);
    s->effect_tiles = io_u8(io, s->effect_tiles);
    io_sound(io, &s->sound);

#define RECORDS(codec, member, count, size) \
    for (unsigned j = 0; j < (count); ++j) { \
        uint8_t *p = take(io, (size)); \
        if (!p) return; \
        if (io->reading) ld_v5_decode_##codec(&s->member[j], p); \
        else ld_v5_encode_##codec(p, &s->member[j]); \
    }
    RECORDS(sector, sectors, MAXSECTORS, LD_V5_SECTOR_BYTES)
    RECORDS(wall, walls, MAXWALLS, LD_V5_WALL_BYTES)
    RECORDS(sprite, sprites, MAXSPRITES, LD_V5_SPRITE_BYTES)
    RECORDS(extra, extras, MAXEXTRAS, LD_V5_EXTRA_BYTES)
#undef RECORDS

    for (unsigned j = 0; j < PLAYER_ROWS; ++j)
        io_player(io, &s->players[j]);
    for (unsigned row = 0; row < LD_ACTOR_ROWS; ++row)
        for (unsigned col = 0; col < LD_ACTOR_CELLS; ++col) {
            struct saved_cell *cell = &s->actors[row][col];
            cell->bits = io_s32(io, cell->bits);
            cell->type.kind = io_u32(io, cell->type.kind);
            cell->type.value = io_u32(io, cell->type.value);
        }
    for (unsigned j = 0; j < ANIMWALLS; ++j) {
        s->animwalls[j].wallnum = io_s16(io, s->animwalls[j].wallnum);
        s->animwalls[j].tag = io_s32(io, s->animwalls[j].tag);
    }
    /* The count is part of the scalar block and must be bounded on read. */
    if (s->animatecnt < 0 || s->animatecnt >= LD_ANIMATION_CAPACITY) {
        reject("Invalid save animation count");
        io->failed = 1;
        return;
    }
    for (int j = 0; j < s->animatecnt; ++j) {
        struct saved_animation *a = &s->animations[j];
        a->target.object = io_u32(io, a->target.object);
        a->target.index = io_u32(io, a->target.index);
        a->target.field = io_u32(io, a->target.field);
        a->sector = io_s16(io, a->sector);
        a->goal = io_s32(io, a->goal);
        a->velocity = io_s32(io, a->velocity);
    }
}
static int in_range(int value, int count) { return value >= 0 && value < count; }
static int optional_index(int value, int count) { return value == -1 || in_range(value, count); }

static int validate_lists(const struct snapshot *s, int sectors, int last)
{
    const short *head = sectors ? s->headspritesect : s->headspritestat;
    const short *prev = sectors ? s->prevspritesect : s->prevspritestat;
    const short *next = sectors ? s->nextspritesect : s->nextspritestat;
    uint8_t seen[MAXSPRITES] = {0};
    const char *what = sectors ? "Invalid save sprite sector list" : "Invalid save sprite status list";

    /* Include the free list. Its order determines subsequent sprite IDs. */
    for (int list = 0; list <= last; ++list) {
        int i = head[list], previous = -1;
        while (i != -1) {
            if (!in_range(i, MAXSPRITES) || seen[i] || prev[i] != previous)
                return bad_index(what, list);
            const struct spritetype *sp = &s->sprites[i];
            if ((sectors ? sp->sectnum : sp->statnum) != list)
                return bad_index(what, list);
            seen[i] = 1;
            previous = i;
            i = next[i];
        }
    }
    for (unsigned i = 0; i < MAXSPRITES; ++i)
        if (!seen[i]) return bad_index(what, i);
    return 1;
}

static int validate_world(const struct snapshot *s)
{
    if (s->numsectors <= 0 || s->numsectors > MAXSECTORS ||
        s->numwalls <= 0 || s->numwalls > MAXWALLS ||
        s->numextras < 0 || s->numextras > MAXEXTRAS)
        return reject("Invalid save world counts");

    uint8_t predecessors[MAXWALLS] = {0};
    uint8_t covered[MAXWALLS] = {0};
    for (int i = 0; i < s->numsectors; ++i) {
        const struct sectortype *sc = &s->sectors[i];
        unsigned end = (unsigned)sc->wallptr + sc->wallnum;
        if (end > (unsigned)s->numwalls || !sc->wallnum ||
            !in_range(sc->ceilingpicnum, MAXTILES) || !in_range(sc->floorpicnum, MAXTILES))
            return bad_index("Invalid save sector", i);
        for (unsigned j = sc->wallptr; j < end; ++j) {
            const struct walltype *w = &s->walls[j];
            if (covered[j] || w->point2 < sc->wallptr || w->point2 >= (int)end ||
                predecessors[w->point2]++)
                return bad_index("Invalid save wall loop at wall", j);
            covered[j] = 1;
        }
    }

    for (int i = 0; i < s->numwalls; ++i) {
        const struct walltype *w = &s->walls[i];
        if (!covered[i] || !in_range(w->picnum, MAXTILES) ||
            !optional_index(w->overpicnum, MAXTILES) ||
            !optional_index(w->nextwall1, s->numwalls) || !optional_index(w->nextwall2, s->numwalls) ||
            !optional_index(w->nextsector1, s->numsectors) || !optional_index(w->nextsector2, s->numsectors))
            return bad_index("Invalid save wall reference at wall", i);
    }

    for (unsigned i = 0; i < MAXSPRITES; ++i) {
        const struct spritetype *sp = &s->sprites[i];
        if (sp->sectnum == MAXSECTORS && sp->statnum == MAXSTATUS)
            continue;
        /* An authored sector -1 uses a private engine list and legacy alias.
         * Its head is outside the public sprite-list storage. */
        if (sp->sectnum == -1)
            return bad_index("Unsupported legacy sprite sector -1 at sprite", i);
        if (!in_range(sp->sectnum, s->numsectors) || !in_range(sp->statnum, MAXSTATUS) ||
            !in_range(sp->picnum, MAXTILES))
            return bad_index("Invalid save sprite reference at sprite", i);
    }
    return validate_lists(s, 1, MAXSECTORS) && validate_lists(s, 0, MAXSTATUS);
}

static int validate_player(const struct snapshot *s)
{
    for (unsigned i = 0; i < PLAYER_ROWS; ++i) {
        const struct player_struct *p = &s->players[i];
        if (p->music > LD_MUSIC_EPISODES * LD_MUSIC_LEVELS + LD_MUSIC_ENVIRONMENT)
            return bad_index("Invalid save song ID for player", i);
        if (!optional_index(p->newowner, MAXSPRITES) || !optional_index(p->holoduke_on, MAXSPRITES) ||
            !optional_index(p->somethingonplayer, MAXSPRITES) || !optional_index(p->on_crane, MAXSPRITES) ||
            !optional_index(p->one_parallax_sectnum, s->numsectors))
            return bad_index("Invalid save reference for player", i);
    }
    const struct player_struct *p = s->players;
    if (p->gm != MODE_GAME || p->volume >= LD_MUSIC_EPISODES || p->level >= LD_MUSIC_LEVELS || p->skill > 3 ||
        (p->dimensionmode != 2 && p->dimensionmode != 3) || p->screen_size < -4 || p->screen_size > 64 ||
        !in_range(p->ftq, 13) || !in_range(p->ang, 2048) || !in_range(p->horiz, 200) ||
        !in_range(p->i, MAXSPRITES) || !in_range(p->cursectnum, s->numsectors) ||
        !in_range(p->startsectnum, s->numsectors) || s->sprites[p->i].statnum != STAT_PLAYER)
        return reject("Invalid save local player state");
    return 1;
}

static int validate_snapshot(struct snapshot *s)
{
    if (!validate_world(s) || !validate_player(s))
        return 0;
    if (!ld_sound_validate(&s->sound))
        return reject("Invalid save logical sound state");

    if (s->numanimwalls < 0 || s->numanimwalls > ANIMWALLS ||
        s->tempwallptr < 0 || s->tempwallptr > MOTION_POINTS)
        return reject("Invalid save wall animation or motion count");
    for (int i = 0; i < s->numanimwalls; ++i)
        if (!in_range(s->animwalls[i].wallnum, s->numwalls))
            return bad_index("Invalid save animated wall reference at slot", i);

    ld_world_view world = {s->sectors, MAXSECTORS, s->walls, MAXWALLS, s->sprites, MAXSPRITES};
    for (int i = 0; i < s->animatecnt; ++i) {
        const struct saved_animation *a = &s->animations[i];
        if (!in_range(a->sector, s->numsectors) || a->target.object == LD_WORLD_NULL ||
            !ld_world_ref_valid(&world, a->target))
            return bad_index("Invalid save animation reference at slot", i);
        for (int j = 0; j < i; ++j)
            if (ld_world_ref_equal(a->target, s->animations[j].target))
                return bad_index("Duplicate save animation target at slot", i);
    }

    for (unsigned row = 0; row < LD_ACTOR_ROWS; ++row)
        for (unsigned col = 0; col < LD_ACTOR_CELLS; ++col) {
            const struct saved_cell *cell = &s->actors[row][col];
            ld_con_value ignored;
            int result = ld_con_observe(cell->type, (uint32_t)cell->bits,
                                        LD_CON_HISTORICAL_SCRIPT_BASE, 4, &ignored);
            if (result == LD_CON_OBSERVATION_INVALID ||
                (cell->type.kind == LD_CON_SCRIPT_REFERENCE && cell->type.value >= LD_CON_SCRIPT_WORDS)) {
                snprintf(error_text, sizeof(error_text), "Invalid save actor reference at row %u cell %u", row, col);
                return 0;
            }
            if (result == LD_CON_OBSERVATION_ADDRESS_EXPRESSION &&
                ld_con_reference_base() != LD_CON_HISTORICAL_SCRIPT_BASE)
                return reject("Save actor address expression needs fixed CON projection");
        }

    if ((s->ld_con_instruction && !ld_con_ref_fits(s->ld_con_instruction, 0)) ||
        !optional_index(s->hit_sprite, MAXSPRITES))
        return reject("Invalid save CON interpreter reference");
    if (!optional_index(s->neartagsprite, MAXSPRITES) ||
        !optional_index(s->neartagsector, MAXSECTORS) || !optional_index(s->neartagwall, MAXWALLS) ||
        !optional_index(s->camera, MAXSPRITES) || !optional_index(s->camsprite, MAXSPRITES) ||
        s->screenpeek != 0 || s->paused < 0 || s->paused > 8192)
        return reject("Invalid save view or interaction reference");
    if (s->user_quote_source > LD_QUOTE_TYPED_MESSAGE || s->typemessageleng >= sizeof(s->typemessage) ||
        !memchr(s->typemessage, 0, sizeof(s->typemessage)))
        return reject("Invalid save chat reference");
    if (s->lavanumdrops < 0 || s->lavanumdrops > LAVA_DROPS || s->effect_tiles > 7 || s->parallaxtype > 2)
        return reject("Invalid save level effect state");
    for (int i = 0; i < s->lavanumdrops; ++i)
        if (!in_range(s->lavadropx[i], 128) || !in_range(s->lavadropy[i], 128) ||
            s->lavadropsiz[i] <= 0 || s->lavadropsiz[i] > 10)
            return bad_index("Invalid save lava drop at slot", i);
    return 1;
}

static int local_session(void)
{
    return numplayers == 1 && myconnectindex == 0 && connecthead == 0 && connectpoint2[0] == -1;
}

static int capture(struct snapshot *s)
{
    if (!local_session() || !(ps[0].gm & MODE_GAME) || (ps[0].gm & (MODE_DEMO | MODE_EOL | MODE_END)) || recstat)
        return reject("Save requires a running single-player level");
#define CAPTURE_FIELD(wire, type, name) s->name = name;
#define CAPTURE_ARRAY(wire, type, name, count) memcpy(s->name, name, sizeof(s->name));
    SESSION_FIELDS(CAPTURE_FIELD)
    SESSION_ARRAYS(CAPTURE_ARRAY)
#undef CAPTURE_FIELD
#undef CAPTURE_ARRAY
    s->paused = ud.gamepaused;
    s->camera = ud.camerasprite;
    ld_sound_capture(&s->sound);
    s->effect_tiles = ((gotpic[49/8] & 2) != 0) |
                      (((gotpic[570/8] & 4) != 0) << 1) |
                      (((gotpic[572/8] & 16) != 0) << 2);
    memcpy(s->sectors, sector, sizeof(s->sectors));
    memcpy(s->walls, wall, sizeof(s->walls));
    memcpy(s->sprites, sprite, sizeof(s->sprites));
    memcpy(s->extras, extra, sizeof(s->extras));
    memcpy(s->players, ps, sizeof(s->players));
    for (unsigned i = 0; i < PLAYER_ROWS; ++i)
        s->players[i].gm = i == 0 ? MODE_GAME : 0;
    memcpy(s->animwalls, animwall, sizeof(s->animwalls));
    if (s->animatecnt < 0 || s->animatecnt >= LD_ANIMATION_CAPACITY)
        return reject("Invalid save animation count");
    for (int i = 0; i < s->animatecnt; ++i)
        s->animations[i] = (struct saved_animation){ld_animation_target(i), animatesect[i],
                                                   animategoal[i], animatevel[i]};
    for (unsigned row = 0; row < LD_ACTOR_ROWS; ++row)
        for (unsigned col = 0; col < LD_ACTOR_CELLS; ++col) {
            struct saved_cell *cell = &s->actors[row][col];
            ld_actor_export_cell(row, col, &cell->type, &cell->bits);
            if (cell->type.kind == LD_CON_SCRIPT_REFERENCE) {
                if (cell->type.value >= LD_CON_SCRIPT_WORDS ||
                    (uint32_t)cell->bits != ld_con_reference_bits(cell->type.value))
                    return reject("Inconsistent live CON actor reference");
                cell->bits = (int32_t)wire_actor_bits(*cell);
            }
        }
    return validate_snapshot(s);
}

static void restore_music(ld_music_id id)
{
    extern unsigned char music_buffer[40000];
    ld_music_stop_song();
    const char *name = ld_music_name(id);
    if (!option[2] || !name || !*name)
        return;
    FILE *file = ld_fopen(name, "rb");
    if (!file)
        return;
    size_t length = fread(music_buffer, 1, sizeof(music_buffer), file);
    int complete = fgetc(file) == EOF && !ferror(file);
    fclose(file);
    if (complete && length)
        ld_music_play_song(music_buffer, (uint32_t)length, 1);
}

static void install(const struct snapshot *s)
{
    /* These effects run only after validation. The original loop applies the
     * next real command to the restored clock/input state. */
    memcpy(sector, s->sectors, sizeof(s->sectors));
    memcpy(wall, s->walls, sizeof(s->walls));
    memcpy(sprite, s->sprites, sizeof(s->sprites));
    memcpy(extra, s->extras, sizeof(s->extras));
    memcpy(ps, s->players, sizeof(s->players));
    memcpy(animwall, s->animwalls, sizeof(s->animwalls));

#define INSTALL_FIELD(wire, type, name) name = s->name;
#define INSTALL_ARRAY(wire, type, name, count) memcpy(name, s->name, sizeof(s->name));
    SESSION_FIELDS(INSTALL_FIELD)
    SESSION_ARRAYS(INSTALL_ARRAY)
#undef INSTALL_FIELD
#undef INSTALL_ARRAY

    ud.gamepaused = s->paused;
    ud.camerasprite = s->camera;
    mapversion = 5;
    recstat = reccnt = current_menu = 0;
    for (unsigned row = 0; row < LD_ACTOR_ROWS; ++row)
        for (unsigned col = 0; col < LD_ACTOR_CELLS; ++col) {
            const struct saved_cell *cell = &s->actors[row][col];
            int32_t bits = cell->bits;
            if (cell->type.kind == LD_CON_SCRIPT_REFERENCE)
                bits = (int32_t)ld_con_reference_bits(cell->type.value);
            if (!ld_actor_import_cell(row, col, cell->type, bits))
                ld_fatal("validated actor cell failed to install");
        }
    animatecnt = 0;
    for (int i = 0; i < s->animatecnt; ++i) {
        const struct saved_animation *a = &s->animations[i];
        if (setanimation(a->sector, a->target, a->goal, a->velocity) != i)
            ld_fatal("validated animation slot failed to install");
    }

    memset(gotpic, 0, sizeof(gotpic));
    memset(gotsector, 0, sizeof(gotsector));
    memset(spritepal, 0, sizeof(spritepal));
    spritesortcnt = 0;
    gotpic[49/8] = (s->effect_tiles & 1) << 1;
    gotpic[570/8] = ((s->effect_tiles & 2) << 1) | ((s->effect_tiles & 4) << 2);
    visibility = ud.visibility;
    precache();
    cacheit();
    if (gotpic[49/8] && waloff[49] == -1)
        loadtile(49);
    if (ps[0].dimensionmode == 2)
        qsetmode640350();
    else {
        setgamemode();
        vscrn(0);
    }
    ld_sound_restore(&s->sound);
    restore_music(ps[0].music);
}

static void slot_filename(char name[13], unsigned slot, const char *extension)
{
    snprintf(name, 13, "SAVE___%u.%s", slot+1, extension);
}

/* Use the existing write resolver to create an exclusive sibling. Renaming
 * the resolved path keeps the final publication in the same user directory. */
static int write_slot(const char *name, const uint8_t *data, size_t length)
{
    char temp[64], source[4096], destination[4096];
    int fd = -1;
    for (unsigned attempt = 0; attempt < 256; ++attempt) {
        snprintf(temp, sizeof(temp), "%s.%lu.%u.tmp", name, (unsigned long)GetCurrentProcessId(), attempt);
        fd = ld_open(temp, O_WRONLY | O_CREAT | O_EXCL | O_BINARY, S_IREAD | S_IWRITE);
        if (fd >= 0 || errno != EEXIST)
            break;
    }
    if (fd < 0)
        return reject("Cannot create temporary save in user directory");
    DWORD resolved = GetFinalPathNameByHandleA((HANDLE)_get_osfhandle(fd), source, sizeof(source),
                                              FILE_NAME_OPENED | VOLUME_NAME_DOS);
    if (resolved < strlen(temp) || resolved >= sizeof(source)) {
        close(fd);
        ld_unlink(temp);
        return reject("Cannot resolve temporary save path");
    }

    strcpy(destination, source);
    strcpy(destination + resolved - strlen(temp), name);
    FILE *file = _fdopen(fd, "wb");
    if (!file) {
        close(fd);
        ld_unlink(temp);
        return reject("Cannot open temporary save stream");
    }
    int written = fwrite(data, 1, length, file) == length && fflush(file) == 0 && _commit(fd) == 0;
    if (fclose(file) || !written) {
        ld_unlink(temp);
        return reject("Cannot write complete temporary save");
    }
    if (!MoveFileExA(source, destination, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        ld_unlink(temp);
        return reject("Cannot replace save slot in user directory");
    }
    return 1;
}

int ld_savegame_write(unsigned slot)
{
    error_text[0] = 0;
    if (slot >= LD_SAVEGAME_SLOTS)
        return reject("Invalid save slot number");

    struct snapshot *state = calloc(1, sizeof(*state));
    uint8_t *bytes = malloc(SAVE_HEADER_BYTES + SAVE_PAYLOAD_LIMIT + 4);
    int success = 0;
    uint64_t con, board;
    if (!state || !bytes) {
        reject("Cannot allocate temporary save state");
    } else if (capture(state) && con_identity(&con) && board_identity(state->players, &board)) {
        struct codec io = {bytes + SAVE_HEADER_BYTES, SAVE_PAYLOAD_LIMIT, 0, 0};
        io_snapshot(&io, state);
        if (io.failed) {
            reject("Save payload exceeds format bounds");
        } else {
            size_t length = SAVE_PAYLOAD_LIMIT - io.left;
            memcpy(bytes, save_magic, sizeof(save_magic));
            write32(bytes+8, LD_SAVEGAME_VERSION);
            write32(bytes+12, LD_CON_SEMANTIC_VERSION);
            write32(bytes+16, (uint32_t)length);
            write64(bytes+20, con);
            write64(bytes+28, board);
            write32(io.next, checksum(bytes, SAVE_HEADER_BYTES + length));
            char name[13];
            slot_filename(name, slot, "LDS");
            success = write_slot(name, bytes, SAVE_HEADER_BYTES + length + 4);
        }
    }
    free(bytes);
    free(state);
    return success;
}

static int read_slot(FILE *file, struct snapshot *state)
{
    uint8_t header[SAVE_HEADER_BYTES];
    size_t n = fread(header, 1, sizeof(header), file);
    if (ferror(file)) return reject("Cannot read save header");
    size_t prefix = n < sizeof(save_magic) ? n : sizeof(save_magic);
    if (memcmp(header, save_magic, prefix))
        return reject("Unrecognized save format; expected LDSAVE");
    if (n < sizeof(header))
        return reject("Truncated save header");
    if (read32(header+8) != LD_SAVEGAME_VERSION)
        return bad_index("Unsupported native save version", read32(header+8));
    if (read32(header+12) != LD_CON_SEMANTIC_VERSION)
        return bad_index("Unsupported save CON semantic version", read32(header+12));
    uint32_t length = read32(header+16);
    if (length > SAVE_PAYLOAD_LIMIT)
        return reject("Save payload is oversized");

    uint8_t *bytes = malloc(sizeof(header) + length + 4);
    if (!bytes)
        return reject("Cannot allocate save payload");
    memcpy(bytes, header, sizeof(header));
    int success = 0;
    uint64_t con;
    if (fread(bytes+sizeof(header), 1, length+4, file) != length+4) {
        reject(ferror(file) ? "Cannot read save payload" : "Truncated save payload or checksum");
    } else if (fgetc(file) != EOF) {
        reject("Oversized save file: trailing data");
    } else if (ferror(file)) {
        reject("Cannot read save file extent");
    } else if (read32(bytes+sizeof(header)+length) != checksum(bytes, sizeof(header)+length)) {
        reject("Save checksum mismatch");
    } else if (con_identity(&con)) {
        struct codec io = {bytes+sizeof(header), length, 1, 0};
        if (read64(header+20) != con)
            reject("Save CON content mismatch");
        else {
            io_snapshot(&io, state);
            if (io.failed) {
                if (!error_text[0]) reject("Truncated save state");
            } else if (io.left) {
                reject("Oversized save state");
            } else if (validate_snapshot(state)) {
                uint64_t board;
                if (board_identity(state->players, &board))
                    success = board == read64(header+28) ? 1 : reject("Save board content mismatch");
            }
        }
    }
    free(bytes);
    return success;
}

int ld_savegame_read(unsigned slot)
{
    error_text[0] = 0;
    if (slot >= LD_SAVEGAME_SLOTS)
        return reject("Invalid save slot number");
    if (!local_session())
        return reject("Load requires single-player mode");

    char name[13];
    slot_filename(name, slot, "LDS");
    FILE *file = ld_fopen(name, "rb");
    if (!file) {
        if (errno != ENOENT)
            return reject("Cannot open save slot");
        slot_filename(name, slot, "SAV");
        file = ld_fopen(name, "rb");
        if (!file)
            return reject("Save slot is empty");
        fclose(file);
        return reject("Legacy .SAV slot; DOS/raw save import is unsupported");
    }

    struct snapshot *state = calloc(1, sizeof(*state));
    int success = state ? read_slot(file, state) : reject("Cannot allocate temporary load state");
    if (fclose(file) && success)
        success = reject("Cannot close save slot");
    if (success)
        install(state);
    free(state);
    return success;
}
