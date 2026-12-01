/* Native single-player snapshots. The in-memory staging object has no wire
 * ABI. Both directions use the same field order and widths below. */
#include "game_engine.h"

#include "config.h"
#include "view.h"

#include <array>
#include <ctime>
#include <string>

namespace lameduke
{
#include "ld_game.h"
#include "ld_savegame.h"
#include "sounds.h"

void restoreV5Sidecars(const v5_sectortype *sectors, const v5_walltype *walls);
void precache();
void qsetmode640350();

enum { PLAYER_ROWS = 17, ANIMWALLS = 256, MOTION_POINTS = 1024,
       LAVA_DROPS = 16, SAVE_HEADER_BYTES = 36,
       SAVE_STATE_LIMIT = 1 << 20, SAVE_PAYLOAD_LIMIT = SAVE_STATE_LIMIT + 1 + LD_SAVE_THUMB_BYTES,
       BOARD_SOURCE_LIMIT = 1 << 20 };
static const uint8_t save_magic[8] = {'L','D','S','A','V','E',0,0};

#define LIVE_FIELDS(F) \
    F(s16, short, numextras) F(s16, short, numanimwalls) \
    F(s32, int32_t, tempwallptr) F(s32, int32_t, animatecnt) F(u8, unsigned char, level_tick_state)
#define WORLD_FIELDS(F) \
    F(s16, int16_t, numsectors) F(s16, int16_t, numwalls)
#define RNG_FIELDS(F) \
    F(s32, int32_t, randomseed) F(u8, char, parallaxtype)
#define SESSION_FIELDS(F) \
    F(u32, uint32_t, ld_libc_rand_state) F(s16, short, randomstash) \
    F(s32, int32_t, lockclock) F(s32, int32_t, totalclock) F(s32, int32_t, totalclocklock) \
    F(u32, ld_con_ref, ld_con_instruction) F(u8, char, killit_flag) \
    F(s16, short, cached_cansee) F(s16, short, hit_sprite) \
    F(s16, short, neartagsprite) F(s16, short, neartagsector) F(s16, short, neartagwall) \
    F(s32, int32_t, neartaghitdist) F(s16, short, camsprite) F(s16, short, screenpeek) \
    F(u32, ld_quote_source, user_quote_source) F(s16, short, user_quote_time) \
    F(s16, short, hudpulse) F(u8, unsigned char, synctics) F(u8, unsigned char, typemessageleng) \
    F(s32, int32_t, vel) F(s32, int32_t, svel) F(s32, int32_t, angvel) \
    F(s32, int32_t, lavanumdrops) F(s32, int32_t, lavanumframes)

#define SPRITE_LISTS(F) \
    F(s16, int16_t, headspritesect, LD_MAXSECTORS+1) F(s16, int16_t, headspritestat, LD_MAXSTATUS+1) \
    F(s16, int16_t, prevspritesect, LD_MAXSPRITES) F(s16, int16_t, prevspritestat, LD_MAXSPRITES) \
    F(s16, int16_t, nextspritesect, LD_MAXSPRITES) F(s16, int16_t, nextspritestat, LD_MAXSPRITES)
#define INPUT_ARRAYS(F) \
    F(s32, int32_t, msx, MOTION_POINTS) F(s32, int32_t, msy, MOTION_POINTS) \
    F(u32, uint32_t, syncbits, PLAYER_ROWS) F(u32, uint32_t, osyncbits, PLAYER_ROWS) \
    F(s8, signed char, syncvel, PLAYER_ROWS) F(s8, signed char, osyncvel, PLAYER_ROWS) \
    F(s8, signed char, syncsvel, PLAYER_ROWS) F(s8, signed char, osyncsvel, PLAYER_ROWS) \
    F(s8, signed char, syncangvel, PLAYER_ROWS) F(s8, signed char, osyncangvel, PLAYER_ROWS) \
    F(u8, unsigned char, typemessage, 80)
#define AUTOMAP_ARRAYS(F) \
    F(u8, char, show2dwall, LD_MAXWALLS/8) F(u8, char, show2dsprite, LD_MAXSPRITES/8)
#define LAVA_ARRAYS(F) \
    F(s32, int32_t, lavadropx, LAVA_DROPS) F(s32, int32_t, lavadropy, LAVA_DROPS) \
    F(s32, int32_t, lavadropsiz, LAVA_DROPS)

#define DECLARE_FIELD(wire, type, name) extern type name;
#define DECLARE_ARRAY(wire, type, name, count) extern type name[count];
LIVE_FIELDS(DECLARE_FIELD)
SESSION_FIELDS(DECLARE_FIELD)
INPUT_ARRAYS(DECLARE_ARRAY)
LAVA_ARRAYS(DECLARE_ARRAY)
#undef DECLARE_FIELD
#undef DECLARE_ARRAY

extern struct player_struct ps[PLAYER_ROWS];
extern struct animwalltype animwall[ANIMWALLS];
extern struct user_defs ud;
extern short numplayers, myconnectindex, connecthead, connectpoint2[16];
extern int32_t recstat, reccnt, current_menu;

struct saved_cell { int32_t bits; ld_con_value type; };
struct saved_animation { ld_world_ref target; int16_t sector; int32_t goal, velocity; };
struct snapshot {
#define STAGE_FIELD(wire, type, name) type name;
#define STAGE_ARRAY(wire, type, name, count) type name[count];
    WORLD_FIELDS(STAGE_FIELD)
    LIVE_FIELDS(STAGE_FIELD)
    RNG_FIELDS(STAGE_FIELD)
    SESSION_FIELDS(STAGE_FIELD)
    SPRITE_LISTS(STAGE_ARRAY)
    INPUT_ARRAYS(STAGE_ARRAY)
    AUTOMAP_ARRAYS(STAGE_ARRAY)
    LAVA_ARRAYS(STAGE_ARRAY)
#undef STAGE_FIELD
#undef STAGE_ARRAY
    int16_t detachedSpriteHead; // Derived from the saved sector numbers and links.
    int16_t paused, camera;
    uint8_t effect_tiles; /* Pending visibility effects for lava, mirror and water. */
    struct ld_sound_snapshot sound;
    v5_sectortype sectors[LD_MAXSECTORS];
    v5_walltype walls[LD_MAXWALLS];
    v5_spritetype sprites[LD_MAXSPRITES];
    struct extratype extras[MAXEXTRAS];
    struct player_struct players[PLAYER_ROWS];
    struct saved_cell actors[LD_ACTOR_ROWS][LD_ACTOR_CELLS];
    struct animwalltype animwalls[ANIMWALLS];
    struct saved_animation animations[LD_ANIMATION_CAPACITY];
};

static char error_text[120];
int32_t cl_autosave = 1;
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
    auto const *bytes = static_cast<const uint8_t *>(data);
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
    auto const file = kopen4load(name, 0);
    if (file == buildvfs_kfd_invalid)
        return reject("Save board source is missing");

    uint8_t buffer[8192];
    uint64_t hash = FNV_START;
    int const length = kfilelength(file);
    if (length < 20 || length > BOARD_SOURCE_LIMIT)
    {
        kclose(file);
        return reject("Invalid save board source extent");
    }
    for (int left = length; left > 0;)
    {
        int const bytes = min(left, int(sizeof(buffer)));
        if (kread_and_test(file, buffer, bytes))
        {
            kclose(file);
            return reject("Cannot read save board source");
        }
        hash = hash_bytes(hash, buffer, bytes);
        left -= bytes;
    }
    kclose(file);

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
    WORLD_FIELDS(FIELD)
    LIVE_FIELDS(FIELD)
    RNG_FIELDS(FIELD)
    SESSION_FIELDS(FIELD)
    SPRITE_LISTS(ARRAY)
    INPUT_ARRAYS(ARRAY)
    AUTOMAP_ARRAYS(ARRAY)
    LAVA_ARRAYS(ARRAY)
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
    RECORDS(sector, sectors, LD_MAXSECTORS, LD_V5_SECTOR_BYTES)
    RECORDS(wall, walls, LD_MAXWALLS, LD_V5_WALL_BYTES)
    RECORDS(sprite, sprites, LD_MAXSPRITES, LD_V5_SPRITE_BYTES)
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
    uint8_t seen[LD_MAXSPRITES] = {0};
    const char *what = sectors ? "Invalid save sprite sector list" : "Invalid save sprite status list";

    /* Include the detached sector and the free list. The free list order
     * determines subsequent sprite IDs. */
    for (int list = sectors ? -1 : 0; list <= last; ++list) {
        int i = list < 0 ? s->detachedSpriteHead : head[list];
        unsigned const index = list < 0 ? s->detachedSpriteHead : list;
        int previous = -1;
        while (i != -1) {
            if (!in_range(i, LD_MAXSPRITES) || seen[i] || prev[i] != previous)
                return bad_index(what, index);
            const v5_spritetype *sp = &s->sprites[i];
            if ((sectors ? sp->sectnum : sp->statnum) != list)
                return bad_index(what, index);
            seen[i] = 1;
            previous = i;
            i = next[i];
        }
    }
    for (unsigned i = 0; i < LD_MAXSPRITES; ++i)
        if (!seen[i]) return bad_index(what, i);
    return 1;
}

static int validate_world(struct snapshot *s)
{
    if (s->numsectors <= 0 || s->numsectors > LD_MAXSECTORS ||
        s->numwalls <= 0 || s->numwalls > LD_MAXWALLS ||
        s->numextras < 0 || s->numextras > MAXEXTRAS)
        return reject("Invalid save world counts");

    uint8_t predecessors[LD_MAXWALLS] = {0};
    uint8_t covered[LD_MAXWALLS] = {0};
    for (int i = 0; i < s->numsectors; ++i) {
        const v5_sectortype *sc = &s->sectors[i];
        unsigned end = (unsigned)sc->wallptr + sc->wallnum;
        if (end > (unsigned)s->numwalls || !sc->wallnum ||
            !in_range(sc->ceilingpicnum, LD_MAXTILES) || !in_range(sc->floorpicnum, LD_MAXTILES))
            return bad_index("Invalid save sector", i);
        for (unsigned j = sc->wallptr; j < end; ++j) {
            const v5_walltype *w = &s->walls[j];
            if (covered[j] || w->point2 < sc->wallptr || w->point2 >= (int)end ||
                predecessors[w->point2]++)
                return bad_index("Invalid save wall loop at wall", j);
            covered[j] = 1;
        }
    }

    for (int i = 0; i < s->numwalls; ++i) {
        const v5_walltype *w = &s->walls[i];
        if (!covered[i] || !in_range(w->picnum, LD_MAXTILES) ||
            !optional_index(w->overpicnum, LD_MAXTILES) ||
            !optional_index(w->nextwall1, s->numwalls) || !optional_index(w->nextwall2, s->numwalls) ||
            !optional_index(w->nextsector1, s->numsectors) || !optional_index(w->nextsector2, s->numsectors))
            return bad_index("Invalid save wall reference at wall", i);
    }

    s->detachedSpriteHead = -1;
    for (unsigned i = 0; i < LD_MAXSPRITES; ++i) {
        const v5_spritetype *sp = &s->sprites[i];
        if (sp->sectnum == LD_MAXSECTORS && sp->statnum == LD_MAXSTATUS)
            continue;
        if (!optional_index(sp->sectnum, s->numsectors) || !in_range(sp->statnum, LD_MAXSTATUS) ||
            !in_range(sp->picnum, LD_MAXTILES))
            return bad_index("Invalid save sprite reference at sprite", i);
        if (sp->sectnum == -1 && s->prevspritesect[i] == -1) {
            if (s->detachedSpriteHead != -1)
                return bad_index("Invalid save sprite sector list at sprite", i);
            s->detachedSpriteHead = i;
        }
    }
    return validate_lists(s, 1, LD_MAXSECTORS) && validate_lists(s, 0, LD_MAXSTATUS);
}

static int validate_player(const struct snapshot *s)
{
    for (unsigned i = 0; i < PLAYER_ROWS; ++i) {
        const struct player_struct *p = &s->players[i];
        if (p->music > LD_MUSIC_EPISODES * LD_MUSIC_LEVELS + LD_MUSIC_ENVIRONMENT)
            return bad_index("Invalid save song ID for player", i);
        if (!optional_index(p->newowner, LD_MAXSPRITES) || !optional_index(p->holoduke_on, LD_MAXSPRITES) ||
            !optional_index(p->somethingonplayer, LD_MAXSPRITES) || !optional_index(p->on_crane, LD_MAXSPRITES) ||
            !optional_index(p->one_parallax_sectnum, s->numsectors))
            return bad_index("Invalid save reference for player", i);
    }
    const struct player_struct *p = s->players;
    if (p->gm != MODE_GAME || p->volume >= LD_MUSIC_EPISODES || p->level >= LD_MUSIC_LEVELS || p->skill > 3 ||
        (p->dimensionmode != 2 && p->dimensionmode != 3) || p->screen_size < -4 || p->screen_size > 64 ||
        !in_range(p->ftq, 13) || !in_range(p->ang, 2048) || !in_range(p->horiz, 200) ||
        !in_range(p->i, LD_MAXSPRITES) || !in_range(p->cursectnum, s->numsectors) ||
        !in_range(p->startsectnum, s->numsectors) || s->sprites[p->i].statnum != STAT_PLAYER ||
        !in_range(s->sprites[p->i].sectnum, s->numsectors))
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

    ld_world_view world = {sector, LD_MAXSECTORS, wall, LD_MAXWALLS, sprite, LD_MAXSPRITES};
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
        !optional_index(s->hit_sprite, LD_MAXSPRITES))
        return reject("Invalid save CON interpreter reference");
    if (!optional_index(s->neartagsprite, LD_MAXSPRITES) ||
        !optional_index(s->neartagsector, LD_MAXSECTORS) || !optional_index(s->neartagwall, LD_MAXWALLS) ||
        !optional_index(s->camera, LD_MAXSPRITES) || !optional_index(s->camsprite, LD_MAXSPRITES) ||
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

static void captureWorld(snapshot *s)
{
    // Use the canonical v5 projection for the authored heights and second wall links.
    std::array<uint8_t, LD_MAXSECTORS * LD_V5_SECTOR_BYTES> sectors;
    std::array<uint8_t, LD_MAXWALLS * LD_V5_WALL_BYTES> walls;
    std::array<uint8_t, LD_MAXSPRITES * LD_V5_SPRITE_BYTES> sprites;
    encodeWorld(sprites.data(), sectors.data(), walls.data(), s->headspritesect, s->headspritestat,
                s->prevspritesect, s->nextspritesect);
    // The trace projects a historical detached-list alias even after it empties.
    // The save needs the actual links for future insertions and deletions.
    memcpy(s->prevspritesect, prevspritesect, sizeof(s->prevspritesect));
    memcpy(s->nextspritesect, nextspritesect, sizeof(s->nextspritesect));
    memcpy(s->prevspritestat, prevspritestat, sizeof(s->prevspritestat));
    memcpy(s->nextspritestat, nextspritestat, sizeof(s->nextspritestat));
    for (int i = 0; i < LD_MAXSECTORS; ++i)
        ld_v5_decode_sector(&s->sectors[i], sectors.data() + i*LD_V5_SECTOR_BYTES);
    for (int i = 0; i < LD_MAXWALLS; ++i)
        ld_v5_decode_wall(&s->walls[i], walls.data() + i*LD_V5_WALL_BYTES);
    for (int i = 0; i < LD_MAXSPRITES; ++i)
        ld_v5_decode_sprite(&s->sprites[i], sprites.data() + i*LD_V5_SPRITE_BYTES);
}

static void installWorld(const snapshot *s)
{
    // Initialize engine-only list storage and metadata, then install the exact
    // saved free-list and active-list order inside the v5 sprite limit.
    initspritelists();
    for (int i = 0; i < numsectors; ++i)
    {
        auto const &record = s->sectors[i];
        sector[i] = {};
#define FIELD(type, name) sector[i].name = record.name;
        LD_V5_SECTOR_FIELDS(FIELD)
#undef FIELD
        sector[i].ceilingstat &= ~2u;
        sector[i].floorstat &= ~2u;
        sector[i].ceilingheinum = sector[i].floorheinum = 0;
    }
    for (int i = 0; i < numwalls; ++i)
    {
        auto const &record = s->walls[i];
        auto &w = wall[i];
        w = {};
        w.x = record.x; w.y = record.y; w.point2 = record.point2;
        w.nextsector = record.nextsector1; w.nextwall = record.nextwall1;
        w.cstat = record.cstat; w.picnum = record.picnum; w.overpicnum = record.overpicnum;
        w.shade = record.shade; w.xrepeat = record.xrepeat; w.yrepeat = record.yrepeat;
        w.xpanning = record.xpanning; w.ypanning = record.ypanning;
        w.lotag = record.lotag; w.hitag = record.hitag; w.extra = record.extra;
    }
    for (int i = 0; i < LD_MAXSPRITES; ++i)
    {
        auto const &record = s->sprites[i];
        sprite[i] = {};
#define FIELD(type, name) sprite[i].name = record.name;
        LD_V5_SPRITE_FIELDS(FIELD)
#undef FIELD
        if (record.sectnum == LD_MAXSECTORS)
            sprite[i].sectnum = MAXSECTORS;
        if (record.statnum == LD_MAXSTATUS)
            sprite[i].statnum = MAXSTATUS;
        else
            ++Numsprites;
    }
    memcpy(headspritesect, s->headspritesect, LD_MAXSECTORS*sizeof(int16_t));
    memcpy(headspritestat, s->headspritestat, LD_MAXSTATUS*sizeof(int16_t));
    headspritesect[MAXSECTORS] = s->headspritesect[LD_MAXSECTORS];
    headspritestat[MAXSTATUS] = s->headspritestat[LD_MAXSTATUS];
    memcpy(prevspritesect, s->prevspritesect, sizeof(s->prevspritesect));
    memcpy(nextspritesect, s->nextspritesect, sizeof(s->nextspritesect));
    memcpy(prevspritestat, s->prevspritestat, sizeof(s->prevspritestat));
    memcpy(nextspritestat, s->nextspritestat, sizeof(s->nextspritestat));
    engineSetDetachedSpriteHead_19941230(s->detachedSpriteHead);
    memset(spriteext, 0, sizeof(*spriteext)*MAXSPRITES);
    memset(spritesmooth, 0, sizeof(*spritesmooth)*MAXSPRITES);
    restoreV5Sidecars(s->sectors, s->walls);
#ifdef YAX_ENABLE
    yax_update(1);
#endif
}

static int capture(struct snapshot *s)
{
    if (!local_session() || !(ps[0].gm & MODE_GAME) || (ps[0].gm & (MODE_DEMO | MODE_EOL | MODE_END)) || recstat)
        return reject("Save requires a running single-player level");
#define CAPTURE_FIELD(wire, type, name) s->name = name;
#define CAPTURE_ARRAY(wire, type, name, count) memcpy(s->name, name, sizeof(s->name));
    WORLD_FIELDS(CAPTURE_FIELD)
    LIVE_FIELDS(CAPTURE_FIELD)
    RNG_FIELDS(CAPTURE_FIELD)
    SESSION_FIELDS(CAPTURE_FIELD)
    INPUT_ARRAYS(CAPTURE_ARRAY)
    AUTOMAP_ARRAYS(CAPTURE_ARRAY)
    LAVA_ARRAYS(CAPTURE_ARRAY)
#undef CAPTURE_FIELD
#undef CAPTURE_ARRAY
    s->paused = ud.gamepaused;
    s->camera = ud.camerasprite;
    ld_sound_capture(&s->sound);
    s->effect_tiles = ((gotpic[49/8] & 2) != 0) |
                      (((gotpic[570/8] & 4) != 0) << 1) |
                      (((gotpic[572/8] & 16) != 0) << 2);
    captureWorld(s);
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
    return validate_snapshot(s) &&
           (s->detachedSpriteHead == headspritesect_19941230(-1) ||
            reject("Invalid live detached sprite head"));
}

static void install(const struct snapshot *s)
{
    /* These effects run only after validation. The original loop applies the
     * next real command to the restored clock/input state. */

    memcpy(extra, s->extras, sizeof(s->extras));
    memcpy(ps, s->players, sizeof(s->players));
    memcpy(animwall, s->animwalls, sizeof(s->animwalls));

#define INSTALL_FIELD(wire, type, name) name = s->name;
#define INSTALL_ARRAY(wire, type, name, count) memcpy(name, s->name, sizeof(s->name));
    WORLD_FIELDS(INSTALL_FIELD)
    LIVE_FIELDS(INSTALL_FIELD)
    RNG_FIELDS(INSTALL_FIELD)
    SESSION_FIELDS(INSTALL_FIELD)
    INPUT_ARRAYS(INSTALL_ARRAY)
    AUTOMAP_ARRAYS(INSTALL_ARRAY)
    LAVA_ARRAYS(INSTALL_ARRAY)
#undef INSTALL_FIELD
#undef INSTALL_ARRAY

    installWorld(s);
    ud.gamepaused = s->paused;
    ud.camerasprite = s->camera;
    g_loadedMapVersion = 5;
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
    if (ps[0].dimensionmode == 2)
        qsetmode640350();
    else {
        setgamemode();
        vscrn(0);
    }
    ld_sound_restore(&s->sound);
    ld_game_reset_restored_view();
    ld_restart_level_music();
}

static void slot_filename(char name[13], unsigned slot, const char *extension)
{
    snprintf(name, 13, "game%04u.%s", slot, extension);
}

/* Use the existing write resolver to create an exclusive sibling. Renaming
 * the resolved path keeps the final publication in the same user directory. */
static int write_slot(const char *name, const uint8_t *data, size_t length)
{
    char temp[64], source[4096], destination[4096];
    int fd = -1;
    for (unsigned attempt = 0; attempt < 256; ++attempt) {
        snprintf(temp, sizeof(temp), "%s.%" PRIu32 ".%u.tmp", name, processId(), attempt);
        fd = ld_open(temp, O_WRONLY | O_CREAT | O_EXCL | O_BINARY, S_IREAD | S_IWRITE);
        if (fd >= 0 || errno != EEXIST)
            break;
    }
    if (fd < 0)
        return reject("Cannot create temporary save in user directory");
#ifdef _WIN32
    auto const resolved = GetFinalPathNameByHandleA((HANDLE)_get_osfhandle(fd), source, sizeof(source),
                                                  FILE_NAME_OPENED | VOLUME_NAME_DOS);
    bool const pathsOkay = resolved >= strlen(temp) && resolved < sizeof(source);
    if (pathsOkay) {
        strcpy(destination, source);
        strcpy(destination + resolved - strlen(temp), name);
    }
#else
    int const sourceLength = snprintf(source, sizeof(source), "%s/%s", CONFIG_UserDirectory(), temp);
    int const destLength = snprintf(destination, sizeof(destination), "%s/%s", CONFIG_UserDirectory(), name);
    bool const pathsOkay = unsigned(sourceLength) < sizeof(source) && unsigned(destLength) < sizeof(destination);
#endif
    if (!pathsOkay) {
        close(fd);
        ld_unlink(temp);
        return reject("Cannot resolve temporary save path");
    }

    FILE *file = fdopen(fd, "wb");
    if (!file) {
        close(fd);
        ld_unlink(temp);
        return reject("Cannot open temporary save stream");
    }
    bool const written = fwrite(data, 1, length, file) == length && fflush(file) == 0 &&
#ifdef _WIN32
                         _commit(fd) == 0;
#else
                         fsync(fd) == 0;
#endif
    if (fclose(file) || !written) {
        ld_unlink(temp);
        return reject("Cannot write complete temporary save");
    }
    if (!publishFile(source, destination, true)) {
        ld_unlink(temp);
        return reject("Cannot replace save slot in user directory");
    }
    return 1;
}

int ld_savegame_write(unsigned slot)
{
    return ld_savegame_write_preview(slot, nullptr);
}

int ld_savegame_write_preview(unsigned slot, const uint8_t *thumbnail)
{
    error_text[0] = 0;
    if (!*CONFIG_UserDirectory())
        return reject("Save slots require a user profile");
    if (slot >= LD_SAVEGAME_SLOTS)
        return reject("Invalid save slot number");

    auto *state = static_cast<snapshot *>(calloc(1, sizeof(snapshot)));
    auto *bytes = static_cast<uint8_t *>(malloc(SAVE_HEADER_BYTES + SAVE_PAYLOAD_LIMIT + 4));
    int success = 0;
    uint64_t con, board;
    if (!state || !bytes) {
        reject("Cannot allocate temporary save state");
    } else if (capture(state) && con_identity(&con) && board_identity(state->players, &board)) {
        struct codec io = {bytes + SAVE_HEADER_BYTES, SAVE_STATE_LIMIT, 0, 0};
        io_snapshot(&io, state);
        if (io.failed) {
            reject("Save payload exceeds format bounds");
        } else {
            size_t length = SAVE_STATE_LIMIT - io.left;
            uint8_t *const preview = io.next + 1;
            if (thumbnail)
                memcpy(preview, thumbnail, LD_SAVE_THUMB_BYTES);
            bool const hasThumbnail = thumbnail || (slot != LD_SAVEGAME_AUTO && ld_view_capture_thumbnail(preview));
            *io.next = hasThumbnail;
            length += 1 + (hasThumbnail ? LD_SAVE_THUMB_BYTES : 0);
            memcpy(bytes, save_magic, sizeof(save_magic));
            write32(bytes+8, LD_SAVEGAME_VERSION);
            write32(bytes+12, LD_CON_SEMANTIC_VERSION);
            write32(bytes+16, (uint32_t)length);
            write64(bytes+20, con);
            write64(bytes+28, board);
            write32(bytes + SAVE_HEADER_BYTES + length, checksum(bytes, SAVE_HEADER_BYTES + length));
            char name[13];
            slot_filename(name, slot, "lds");
            success = write_slot(name, bytes, SAVE_HEADER_BYTES + length + 4);
        }
    }
    free(bytes);
    free(state);
    return success;
}

static int read_slot(FILE *file, struct snapshot *state, ld_savegame_metadata *metadata = nullptr,
                     uint8_t *thumbnail = nullptr)
{
    uint8_t header[SAVE_HEADER_BYTES];
    size_t n = fread(header, 1, sizeof(header), file);
    if (ferror(file)) return reject("Cannot read save header");
    size_t prefix = n < sizeof(save_magic) ? n : sizeof(save_magic);
    if (memcmp(header, save_magic, prefix))
        return reject("Unrecognized save format; expected LDSAVE");
    if (n < sizeof(header))
        return reject("Truncated save header");
    uint32_t const version = read32(header+8);
    if (version != 2 && version != LD_SAVEGAME_VERSION)
        return bad_index("Unsupported native save version", version);
    if (read32(header+12) != LD_CON_SEMANTIC_VERSION)
        return bad_index("Unsupported save CON semantic version", read32(header+12));
    uint32_t length = read32(header+16);
    if (length > (version == 2 ? SAVE_STATE_LIMIT : SAVE_PAYLOAD_LIMIT))
        return reject("Save payload is oversized");

    auto *bytes = static_cast<uint8_t *>(malloc(sizeof(header) + length + 4));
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
            auto const hasThumbnail = version == 2 ? 0 : io_u8(&io, 0);
            auto const preview = hasThumbnail ? take(&io, LD_SAVE_THUMB_BYTES) : nullptr;
            if (hasThumbnail > 1) {
                reject("Invalid save thumbnail flag");
            } else if (io.failed) {
                if (!error_text[0]) reject("Truncated save state");
            } else if (io.left) {
                reject("Oversized save state");
            } else if (validate_snapshot(state)) {
                uint64_t board;
                if (board_identity(state->players, &board))
                    success = board == read64(header+28) ? 1 : reject("Save board content mismatch");
                if (success && metadata)
                {
                    metadata->hasThumbnail = hasThumbnail;
                    if (thumbnail && preview)
                        memcpy(thumbnail, preview, LD_SAVE_THUMB_BYTES);
                }
            }
        }
    }
    free(bytes);
    return success;
}

ld_savegame_slot_status ld_savegame_slot_metadata(unsigned slot, ld_savegame_metadata *metadata,
                                                  uint8_t *thumbnail)
{
    if (slot >= LD_SAVEGAME_SLOTS || !*CONFIG_UserDirectory())
        return LD_SLOT_INVALID;

    char name[13];
    slot_filename(name, slot, "lds");
    auto *file = fopen((std::string(CONFIG_UserDirectory()) + "/" + name).c_str(), "rb");
    if (!file)
        return errno == ENOENT ? LD_SLOT_EMPTY : LD_SLOT_INVALID;

    char previousError[sizeof(error_text)];
    memcpy(previousError, error_text, sizeof(error_text));
    auto *state = static_cast<snapshot *>(calloc(1, sizeof(snapshot)));
    bool const valid = state && read_slot(file, state, metadata, thumbnail);
    if (valid)
    {
        metadata->episode = state->players[0].volume;
        metadata->level = state->players[0].level;
        metadata->time[0] = 0;
        struct stat info;
        if (fstat(fileno(file), &info) == 0)
            if (auto const *time = localtime(&info.st_mtime))
                strftime(metadata->time, sizeof(metadata->time), "%Y-%m-%d %H:%M", time);
    }
    free(state);
    fclose(file);
    memcpy(error_text, previousError, sizeof(error_text));
    return valid ? LD_SLOT_VALID : LD_SLOT_INVALID;
}

int ld_savegame_read(unsigned slot)
{
    error_text[0] = 0;
    if (!*CONFIG_UserDirectory())
        return reject("Save slots require a user profile");
    if (slot >= LD_SAVEGAME_SLOTS)
        return reject("Invalid save slot number");
    if (!local_session())
        return reject("Load requires single-player mode");

    char name[13];
    slot_filename(name, slot, "lds");
    FILE *file = fopen((std::string(CONFIG_UserDirectory()) + "/" + name).c_str(), "rb");
    if (!file) {
        if (errno != ENOENT)
            return reject("Cannot open save slot");
        if (slot >= LD_SAVEGAME_MANUAL_SLOTS)
            return reject("Save slot is empty");
        snprintf(name, sizeof(name), "SAVE___%u.SAV", slot+1);
        file = fopen((std::string(CONFIG_UserDirectory()) + "/" + name).c_str(), "rb");
        if (!file)
            return reject("Save slot is empty");
        fclose(file);
        return reject("Legacy .SAV slot; DOS/raw save import is unsupported");
    }

    auto *state = static_cast<snapshot *>(calloc(1, sizeof(snapshot)));
    int success = state ? read_slot(file, state) : reject("Cannot allocate temporary load state");
    if (fclose(file) && success)
        success = reject("Cannot close save slot");
    if (success)
        install(state);
    free(state);
    return success;
}
} // namespace lameduke
