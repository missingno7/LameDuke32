#include "game_engine.h"

namespace lameduke
{
#define LDV_MAX_EXTENTS 128
#define LDV_PAGE 256u

/* Direct extents are packed records or arrays/scalars with the same byte
 * representation on the two supported Windows ABIs. */
#if __BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__
#error Validation requires little-endian state storage
#endif
typedef char ldv_scalar_widths[CHAR_BIT == 8 && sizeof(short) == 2 && sizeof(int32_t) == 4 ? 1 : -1];

typedef struct {
    char name[64];
    const uint8_t *address;
    uint32_t size;
    uint32_t offset;
} extent_t;
typedef struct {
    extent_t extents[LDV_MAX_EXTENTS];
    uint32_t extent_count, state_size;
    uint8_t *previous, *current;
    FILE *out;
} writer_t;

static writer_t canonicalWriter;
static uint32_t demo_count;
extern char parsing_state;
extern signed char brace_depth;
extern unsigned char checking_ifelse;
extern int32_t msx[1024];
extern int32_t msy[1024];
extern struct animwalltype animwall[256];
extern int16_t animatesect[LD_ANIMATION_CAPACITY];
extern int32_t animategoal[LD_ANIMATION_CAPACITY];
extern struct user_defs ud;
extern struct player_struct ps[17];
extern unsigned char typemessage[80];
extern short numanimwalls;
extern int32_t vel;
extern int32_t svel;
extern int32_t angvel;
extern int32_t lockclock;
extern short randomstash;
extern short neartagsprite;
extern short neartagsector;
extern short neartagwall;
extern int32_t neartaghitdist;
extern int32_t reccnt;
extern int32_t animatecnt;
extern uint32_t syncbits[17];
extern uint32_t osyncbits[17];
extern int32_t recstat;
extern int32_t current_menu;
extern short menu_drag;
extern short menu_x;
extern short menu_y;
extern int32_t animatevel[LD_ANIMATION_CAPACITY];
extern char playerreadyflag[16];
extern ld_quote_source user_quote_source;
extern short menu_mouse;
extern short menu_previous_buttons;
extern unsigned char typemessageleng;
extern short screenpeek;
extern short user_quote_time;
extern short hudpulse;
extern short menu_zoom;
extern unsigned char level_tick_state;
extern unsigned char synctics;
extern char music_fn[LD_MUSIC_EPISODES][LD_MUSIC_LEVELS][LD_MUSIC_NAME_BYTES];
extern int32_t labelcnt;
extern char env_music_fn[LD_MUSIC_ENVIRONMENT][LD_MUSIC_NAME_BYTES];
extern short camsprite;
extern signed char syncvel[17];
extern signed char osyncvel[17];
extern signed char syncsvel[17];
extern signed char osyncsvel[17];
extern signed char syncangvel[17];
extern signed char osyncangvel[17];
extern unsigned char warning;
extern unsigned char error;
extern char killit_flag;
extern int32_t high_scores[12];
extern short connectpoint2[16];
extern int32_t tempwallptr;
extern int16_t cached_cansee;
extern int16_t connecthead;
extern char fta_quotes[13][32];
extern int16_t hit_sprite;
extern int16_t myconnectindex;
extern int16_t numplayers;
extern char score_names[12][33];
namespace
{
static ld_world_ref animation_targets[LD_ANIMATION_CAPACITY];
static ld_con_value script_tags[LD_CON_SCRIPT_WORDS];
static ld_con_value hittype_tags[LD_ACTOR_ROWS][LD_ACTOR_CELLS];
static uint32_t con_actor_words[LD_CON_ACTOR_TILES];
static uint32_t con_instruction_word, con_compiling_actor_word, con_emission_word;
static uint8_t spriteWire[LD_MAXSPRITES * LD_V5_SPRITE_BYTES];
static uint8_t sectorWire[LD_MAXSECTORS * LD_V5_SECTOR_BYTES];
static uint8_t wallWire[LD_MAXWALLS * LD_V5_WALL_BYTES];
static int16_t sectorHeads[LD_MAXSECTORS + 1], statusHeads[LD_MAXSTATUS + 1];
static int16_t sectorPrev[LD_MAXSPRITES], sectorNext[LD_MAXSPRITES], statusNext[LD_MAXSPRITES];
static int project_con_ref(ld_con_ref ref, unsigned span, uint32_t *word)
{
    if (ref == LD_CON_NULL) {
        *word = 0;
        return 1;
    }
    if (!ld_con_ref_fits(ref, span))
        return 0;
    *word = ld_con_reference_bits(ref - 1);
    return 1;
}

static int refresh_con_view(void)
{
    for (unsigned tile = 0; tile < LD_CON_ACTOR_TILES; ++tile) {
        if (!project_con_ref(ld_con_actor_roots[tile], 4, &con_actor_words[tile])) {
            fprintf(stderr, "cannot project CON actor root for tile %u\n", tile);
            return 0;
        }
    }
    if (!project_con_ref(ld_con_emission, 0, &con_emission_word) ||
        !project_con_ref(ld_con_instruction, 0, &con_instruction_word) ||
        !project_con_ref(ld_con_compiling_actor, 4, &con_compiling_actor_word)) {
        fprintf(stderr, "cannot project CON cursors (emission %u, instruction %u, actor %u)\n",
                (unsigned)ld_con_emission, (unsigned)ld_con_instruction, (unsigned)ld_con_compiling_actor);
        return 0;
    }
    return 1;
}

static int refresh_canonical_animation(void)
{
    unsigned slot;
    if (!ld_animation_validate(&slot)) {
        fprintf(stderr, "invalid animation target at slot %u\n", slot);
        return 0;
    }
    for (slot = 0; slot < LD_ANIMATION_CAPACITY; ++slot)
        animation_targets[slot] = ld_animation_target(slot);
    return 1;
}

static int refresh_tags(void)
{
    const ld_con_metadata *metadata = ld_con_compiled_metadata();
    for (unsigned i = 0; i < LD_CON_SCRIPT_WORDS; ++i) {
        ld_con_value observation;
        ld_con_value tag = metadata->words[i];
        if (ld_con_observe(tag, (uint32_t)script[i], ld_con_reference_base(),
                           sizeof(script[i]), &observation) == LD_CON_OBSERVATION_INVALID) {
            fprintf(stderr, "invalid CON tag at word %u\n", i);
            return 0;
        }
        script_tags[i] = tag;
    }
    for (unsigned row = 0; row < LD_ACTOR_ROWS; ++row) {
        for (unsigned cell = 0; cell < LD_ACTOR_CELLS; ++cell) {
            ld_con_value observation;
            ld_con_value tag = *ld_actor_cell_type(row, cell);
            if (ld_actor_observe_value(tag, (uint32_t)hittype[row][cell],
                                       &observation) == LD_CON_OBSERVATION_INVALID) {
                fprintf(stderr, "invalid actor tag at row %u cell %u\n", row, cell);
                return 0;
            }
            hittype_tags[row][cell] = tag;
        }
    }
    return 1;
}

static int register_extent(writer_t *writer, const char *name, const void *address, uint32_t size)
{
    size_t n = strlen(name);
    if (!n || n >= sizeof(writer->extents[0].name) || writer->extent_count == LDV_MAX_EXTENTS ||
        !size || writer->state_size > UINT32_MAX - size) return 0;
    extent_t *extent = &writer->extents[writer->extent_count++];
    memcpy(extent->name, name, n + 1);
    extent->address = static_cast<const uint8_t *>(address);
    extent->size = size;
    extent->offset = writer->state_size;
    writer->state_size += size;
    return 1;
}

static int register_tags(writer_t *writer)
{
    return register_extent(writer, "script_tags", script_tags, sizeof(script_tags)) &&
           register_extent(writer, "hittype_tags", hittype_tags, sizeof(hittype_tags));
}

static int register_game_state(writer_t *writer)
{
#define REGISTER(label, address, bytes) do { if (!register_extent(writer, label, address, bytes)) return 0; } while (0)
#define R(name, bytes) REGISTER(#name, &name, (bytes))
    REGISTER("ps", ps, sizeof(ps));
    REGISTER("sprite", spriteWire, sizeof(spriteWire)); REGISTER("sector", sectorWire, sizeof(sectorWire)); REGISTER("wall", wallWire, sizeof(wallWire));
    R(hittype,20u*4096u);
    REGISTER("actorscrptr", con_actor_words, sizeof(con_actor_words));
    R(script, sizeof(script));
    REGISTER("scriptptr", &con_emission_word, sizeof(con_emission_word));
    REGISTER("insptr", &con_instruction_word, sizeof(con_instruction_word));
    REGISTER("parsing_actor", &con_compiling_actor_word, sizeof(con_compiling_actor_word));
    R(killit_flag,1); R(animwall,6u*256u); R(numanimwalls,2);
    R(animatesect,2u*512u);
        REGISTER("animateptr", animation_targets, sizeof(animation_targets));
    R(animategoal,4u*512u); R(animatevel,4u*512u);
    R(animatecnt,4); R(msx,4u*1024u); R(msy,4u*1024u); R(tempwallptr,4); R(level_tick_state,1);
    R(randomseed,4); REGISTER("libc_rand_state", &ld_libc_rand_state, 4);
    R(randomstash,2); R(lockclock,4); R(totalclock,4); R(totalclocklock,4); R(ud,21);
    R(neartagsprite,2); R(neartagsector,2); R(neartagwall,2); R(neartaghitdist,4); R(camsprite,2);
    R(numwalls,2); R(numsectors,2); R(spritepal,4096); R(show2dwall,1024); R(show2dsprite,512);
    REGISTER("headspritesect", sectorHeads, sizeof(sectorHeads)); REGISTER("headspritestat", statusHeads, sizeof(statusHeads));
    REGISTER("prevspritesect", sectorPrev, sizeof(sectorPrev)); R(prevspritestat,8192);
    REGISTER("nextspritesect", sectorNext, sizeof(sectorNext)); REGISTER("nextspritestat", statusNext, sizeof(statusNext));
    REGISTER("user_quote", &user_quote_source, sizeof(user_quote_source));
    R(user_quote_time,2); R(hudpulse,2);
    R(syncbits,68); R(syncvel,17); R(syncsvel,17); R(syncangvel,17); R(synctics,1); R(screenpeek,2);
    R(numplayers,2); R(connecthead,2); R(myconnectindex,2); R(reccnt,4); R(recstat,4); R(music_fn,520);
    R(env_music_fn,130); R(typemessage,80); R(typemessageleng,1); R(current_menu,4); R(extra,40960);
    R(numextras,2); R(vel,4); R(svel,4); R(angvel,4); R(connectpoint2,32); R(osyncbits,68);
    R(osyncvel,17); R(osyncsvel,17); R(osyncangvel,17); R(playerreadyflag,16); REGISTER("keystatus", const_cast<const unsigned char *>(keystatus), 256);
    R(labelcnt,4); R(warning,1); R(error,1); R(menu_x,2); R(menu_y,2); R(menu_zoom,2); R(menu_drag,2);
    R(menu_mouse,2); R(menu_previous_buttons,2); R(score_names,396); R(high_scores,48); R(parsing_state,1);
    R(brace_depth,1); R(checking_ifelse,1); R(cached_cansee,2); R(hit_sprite,2); R(fta_quotes,416);
#undef R
#undef REGISTER
    return register_tags(writer);
}

static int put_u16(FILE *f, uint16_t v) { uint8_t b[2]={(uint8_t)v,(uint8_t)(v>>8)}; return fwrite(b,1,2,f)==2; }
static int put_u32(FILE *f, uint32_t v) { uint8_t b[4]={(uint8_t)v,(uint8_t)(v>>8),(uint8_t)(v>>16),(uint8_t)(v>>24)}; return fwrite(b,1,4,f)==4; }

static int open_writer(writer_t *writer, const char *path, const char magic[8])
{
    writer->previous = static_cast<uint8_t *>(calloc(writer->state_size, 1));
    writer->current = static_cast<uint8_t *>(malloc(writer->state_size));
    if (!writer->previous || !writer->current) return 0;
    FILE *out = writer->out = fopen(path, "wb");
    if (!out || fwrite(magic, 1, 8, out) != 8 || !put_u32(out, writer->state_size) ||
        !put_u32(out, writer->extent_count) || !put_u32(out, demo_count)) return 0;
    for (uint32_t i = 0; i < writer->extent_count; ++i) {
        const extent_t *extent = &writer->extents[i];
        uint16_t n = (uint16_t)strlen(extent->name);
        if (!put_u16(out, n) || !put_u32(out, extent->size) ||
            fwrite(extent->name, 1, n, out) != n) return 0;
    }
    return 1;
}

static int write_step(writer_t *writer, uint32_t cursor, const uint8_t input8[8])
{
    FILE *out = writer->out;
    if (!out) return 1;
    for (uint32_t i = 0; i < writer->extent_count; ++i) {
        const extent_t *extent = &writer->extents[i];
        memcpy(writer->current + extent->offset, extent->address, extent->size);
    }
    if (!put_u32(out, cursor) || fwrite(input8, 1, 8, out) != 8) return 0;
    for (uint32_t page = 0; page < writer->state_size; page += LDV_PAGE) {
        uint32_t n = writer->state_size - page;
        if (n > LDV_PAGE) n = LDV_PAGE;
        if (!memcmp(writer->current + page, writer->previous + page, n)) continue;
        if (!put_u32(out, page) || !put_u16(out, (uint16_t)n) ||
            fwrite(writer->current + page, 1, n, out) != n) return 0;
        memcpy(writer->previous + page, writer->current + page, n);
    }
    return put_u32(out, UINT32_MAX);
}


} // namespace

bool canonicalOpen(const char *path, uint32_t count)
{
    demo_count = count;
    return register_game_state(&canonicalWriter) && open_writer(&canonicalWriter, path, "LDC0001");
}

bool canonicalStep(uint32_t cursor, const uint8_t input[8])
{
    if (!refresh_con_view() || !refresh_canonical_animation() || !refresh_tags())
        return false;
    encodeWorld(spriteWire, sectorWire, wallWire, sectorHeads, statusHeads, sectorPrev, sectorNext);
    for (int i = 0; i < LD_MAXSPRITES; ++i)
        statusNext[i] = nextspritestat[i] < LD_MAXSPRITES ? nextspritestat[i] : -1;
    return write_step(&canonicalWriter, cursor, input);
}

bool canonicalClose()
{
    bool const ok = !canonicalWriter.out || fclose(canonicalWriter.out) == 0;
    free(canonicalWriter.previous);
    free(canonicalWriter.current);
    canonicalWriter = {};
    return ok;
}
} // namespace lameduke
