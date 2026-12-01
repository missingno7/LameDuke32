#include "ld_validation.h"
#include "ld_actor_state.h"
#include "ld_animation.h"
#include "ld_con_ref.h"
#include "ld_render_effects.h"

#include <inttypes.h>
#include <stdio.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>

#include "ld_host.h"

#pragma pack(push)
#include "records.h"
#pragma pack(pop)

#define LDV_MAX_EXTENTS 128
#define LDV_PAGE 256u

/* Direct extents are packed records or arrays/scalars with the same byte
 * representation on the two supported Windows ABIs. */
#if __BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__
#error Validation requires little-endian state storage
#endif
typedef char ldv_scalar_widths[CHAR_BIT == 8 && sizeof(short) == 2 && sizeof(long) == 4 ? 1 : -1];

typedef struct {
    char name[64];
    const uint8_t *address;
    uintptr_t observation_address;
    uint32_t size;
    uint32_t offset;
} extent_t;
typedef struct {
    extent_t extents[LDV_MAX_EXTENTS];
    uint32_t extent_count, state_size;
    uint8_t *previous, *current;
    FILE *out;
} writer_t;
static writer_t raw_writer, canonical_writer, provenance_writer;
static uint32_t demo_count, cursor_next;
static FILE *demo;
extern struct player_struct ps[17];
extern unsigned char typemessage[80];
extern ld_quote_source user_quote_source;

/* Raw player rows keep the x86 DOS stride and pointer slot. */
typedef char ldv_player_size[sizeof(ps[0]) == 176 ? 1 : -1];
typedef char ldv_player_music_offset[offsetof(struct player_struct, music) == 134 ? 1 : -1];
static struct player_struct legacy_players[17];
static uint32_t legacy_quote_word;

/* Fixed-width wire layouts, including inactive animation slots and cells. */
typedef char ldc_animation_size[sizeof(ld_world_ref) == 12 ? 1 : -1];
typedef char ldc_tag_size[sizeof(ld_con_value) == 8 ? 1 : -1];
typedef char ldc_user_defs_size[sizeof(struct user_defs) == 21 ? 1 : -1];
static ld_world_ref animation_targets[LD_ANIMATION_CAPACITY];
static ld_con_value script_tags[LD_CON_SCRIPT_WORDS];
static ld_con_value hittype_tags[LD_ACTOR_ROWS][LD_ACTOR_CELLS];

static int validate_text_ids(void)
{
    for (unsigned i = 0; i < 17; ++i) {
        if (ps[i].music != LD_MUSIC_NONE && !ld_music_name(ps[i].music)) {
            fprintf(stderr, "invalid player %u music ID %u\n", i, (unsigned)ps[i].music);
            return 0;
        }
    }
    if (user_quote_source == LD_QUOTE_NONE || user_quote_source == LD_QUOTE_TYPED_MESSAGE)
        return 1;
    fprintf(stderr, "invalid user quote source %u\n", (unsigned)user_quote_source);
    return 0;
}

static int refresh_text_view(void)
{
    memcpy(legacy_players, ps, sizeof(legacy_players));
    for (unsigned i = 0; i < 17; ++i) {
        ld_music_id id = ps[i].music;
        const char *name = ld_music_name(id);
        if ((id != LD_MUSIC_NONE && !name) || (uintptr_t)name > UINT32_MAX) {
            fprintf(stderr, "cannot project player %u music ID %u\n", i, (unsigned)id);
            return 0;
        }
        legacy_players[i].music = name ? (uint32_t)(uintptr_t)name : 0;
    }
    switch (user_quote_source) {
    case LD_QUOTE_NONE:
        legacy_quote_word = 0;
        return 1;
    case LD_QUOTE_TYPED_MESSAGE:
        if ((uintptr_t)typemessage > UINT32_MAX)
            break;
        legacy_quote_word = (uint32_t)(uintptr_t)typemessage;
        return 1;
    }
    fprintf(stderr, "cannot project user quote source %u\n", (unsigned)user_quote_source);
    return 0;
}

/* Legacy observation only; no production animation target uses this buffer. */
static uint32_t animation_pointer_words[LD_ANIMATION_CAPACITY];
static uint32_t con_actor_words[LD_CON_ACTOR_TILES];
static uint32_t con_instruction_word, con_compiling_actor_word, con_emission_word;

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

static int refresh_animation_view(void)
{
    unsigned slot=0;
    if (ld_animation_legacy_words(animation_pointer_words,&slot)) return 1;
    fprintf(stderr,"cannot project animation legacy observation at slot %u\n",slot);
    return 0;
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

/* Linker-visible state symbols are intentionally declared as byte arrays here:
 * this translation unit only takes their addresses, and keeps the audited DOS
 * extents independent of the individual source declarations. */
#define LDV_EXTERN(name) extern uint8_t name[]
LDV_EXTERN(sprite); LDV_EXTERN(sector); LDV_EXTERN(wall);
LDV_EXTERN(killit_flag); LDV_EXTERN(animwall);
LDV_EXTERN(numanimwalls);
LDV_EXTERN(msx); LDV_EXTERN(msy);
LDV_EXTERN(tempwallptr); LDV_EXTERN(level_tick_state); LDV_EXTERN(randomseed); LDV_EXTERN(randomstash);
LDV_EXTERN(lockclock); LDV_EXTERN(totalclock); LDV_EXTERN(totalclocklock); LDV_EXTERN(ud);
LDV_EXTERN(neartagsprite); LDV_EXTERN(neartagsector); LDV_EXTERN(neartagwall); LDV_EXTERN(neartaghitdist);
LDV_EXTERN(camsprite); LDV_EXTERN(numwalls); LDV_EXTERN(numsectors); LDV_EXTERN(spritepal);
LDV_EXTERN(show2dwall); LDV_EXTERN(show2dsprite); LDV_EXTERN(headspritesect); LDV_EXTERN(headspritestat);
LDV_EXTERN(prevspritesect); LDV_EXTERN(prevspritestat); LDV_EXTERN(nextspritesect); LDV_EXTERN(nextspritestat);
LDV_EXTERN(user_quote_time); LDV_EXTERN(hudpulse); LDV_EXTERN(syncbits);
LDV_EXTERN(syncvel); LDV_EXTERN(syncsvel); LDV_EXTERN(syncangvel); LDV_EXTERN(synctics);
LDV_EXTERN(screenpeek); LDV_EXTERN(numplayers); LDV_EXTERN(connecthead); LDV_EXTERN(myconnectindex);
LDV_EXTERN(reccnt); LDV_EXTERN(recstat);
LDV_EXTERN(typemessageleng); LDV_EXTERN(current_menu); LDV_EXTERN(extra);
LDV_EXTERN(numextras); LDV_EXTERN(vel); LDV_EXTERN(svel); LDV_EXTERN(angvel); LDV_EXTERN(connectpoint2);
LDV_EXTERN(osyncbits); LDV_EXTERN(osyncvel); LDV_EXTERN(osyncsvel); LDV_EXTERN(osyncangvel);
LDV_EXTERN(playerreadyflag); LDV_EXTERN(keystatus); LDV_EXTERN(labelcnt); LDV_EXTERN(warning);
LDV_EXTERN(error); LDV_EXTERN(menu_x); LDV_EXTERN(menu_y); LDV_EXTERN(menu_zoom); LDV_EXTERN(menu_drag);
LDV_EXTERN(menu_mouse); LDV_EXTERN(menu_previous_buttons); LDV_EXTERN(score_names); LDV_EXTERN(high_scores);
LDV_EXTERN(parsing_state); LDV_EXTERN(brace_depth); LDV_EXTERN(checking_ifelse); LDV_EXTERN(cached_cansee);
LDV_EXTERN(hit_sprite); LDV_EXTERN(fta_quotes);
#undef LDV_EXTERN

static int register_extent(writer_t *writer, const char *name, const void *address, uint32_t size)
{
    size_t n = strlen(name);
    if (!n || n >= sizeof(writer->extents[0].name) || writer->extent_count == LDV_MAX_EXTENTS ||
        !size || writer->state_size > UINT32_MAX - size) return 0;
    extent_t *extent = &writer->extents[writer->extent_count++];
    memcpy(extent->name, name, n + 1);
    extent->address = address;
    extent->observation_address = (uintptr_t)address;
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

static int register_game_state(writer_t *writer, int canonical)
{
#define REGISTER(label, address, bytes) do { if (!register_extent(writer, label, address, bytes)) return 0; } while (0)
#define R(name, bytes) REGISTER(#name, &name, (bytes))
    REGISTER("ps", canonical ? ps : legacy_players, sizeof(ps));
    R(sprite,38u*4096u); R(sector,37u*1024u); R(wall,35u*8192u);
    R(hittype,20u*4096u);
    REGISTER("actorscrptr", con_actor_words, sizeof(con_actor_words));
    R(script, sizeof(script));
    if (!canonical)
        writer->extents[writer->extent_count - 1].observation_address = ld_con_reference_base();
    REGISTER("scriptptr", &con_emission_word, sizeof(con_emission_word));
    REGISTER("insptr", &con_instruction_word, sizeof(con_instruction_word));
    REGISTER("parsing_actor", &con_compiling_actor_word, sizeof(con_compiling_actor_word));
    R(killit_flag,1); R(animwall,6u*256u); R(numanimwalls,2);
    R(animatesect,2u*512u);
    if (canonical) {
        REGISTER("animateptr", animation_targets, sizeof(animation_targets));
    } else {
        REGISTER("animateptr", animation_pointer_words, sizeof(animation_pointer_words));
    }
    R(animategoal,4u*512u); R(animatevel,4u*512u);
    R(animatecnt,4); R(msx,4u*1024u); R(msy,4u*1024u); R(tempwallptr,4); R(level_tick_state,1);
    R(randomseed,4); REGISTER("libc_rand_state", &ld_libc_rand_state, 4);
    R(randomstash,2); R(lockclock,4); R(totalclock,4); R(totalclocklock,4); R(ud,21);
    R(neartagsprite,2); R(neartagsector,2); R(neartagwall,2); R(neartaghitdist,4); R(camsprite,2);
    R(numwalls,2); R(numsectors,2); R(spritepal,4096); R(show2dwall,1024); R(show2dsprite,512);
    R(headspritesect,2050); R(headspritestat,2050); R(prevspritesect,8192); R(prevspritestat,8192);
    R(nextspritesect,8192); R(nextspritestat,8192);
    REGISTER("user_quote", canonical ? &user_quote_source : &legacy_quote_word, sizeof(legacy_quote_word));
    R(user_quote_time,2); R(hudpulse,2);
    R(syncbits,68); R(syncvel,17); R(syncsvel,17); R(syncangvel,17); R(synctics,1); R(screenpeek,2);
    R(numplayers,2); R(connecthead,2); R(myconnectindex,2); R(reccnt,4); R(recstat,4); R(music_fn,520);
    R(env_music_fn,130); R(typemessage,80); R(typemessageleng,1); R(current_menu,4); R(extra,40960);
    R(numextras,2); R(vel,4); R(svel,4); R(angvel,4); R(connectpoint2,32); R(osyncbits,68);
    R(osyncvel,17); R(osyncsvel,17); R(osyncangvel,17); R(playerreadyflag,16); R(keystatus,256);
    R(labelcnt,4); R(warning,1); R(error,1); R(menu_x,2); R(menu_y,2); R(menu_zoom,2); R(menu_drag,2);
    R(menu_mouse,2); R(menu_previous_buttons,2); R(score_names,396); R(high_scores,48); R(parsing_state,1);
    R(brace_depth,1); R(checking_ifelse,1); R(cached_cansee,2); R(hit_sprite,2); R(fta_quotes,416);
#undef R
#undef REGISTER
    return !canonical || register_tags(writer);
}

extern char gotpic[LD_VIEW_TILE_BYTES], visibility;
extern long lavanumdrops, lavanumframes, lavadropx[16], lavadropy[16], lavadropsiz[16];
extern unsigned char lavabakpic[130 * 130];
extern struct sound_voice sound_voices[39];

static writer_t render_state;
static unsigned render_modes;
static uint32_t proof_frames, replay_frames, purity_passes;
static ld_render_effect_counts proof_counts;

int ldv_render_proof_open(unsigned modes)
{
    render_modes = modes;
    ld_view_verify_visibility((modes & LDV_RENDER_VISIBILITY) != 0);
    if (!(modes & (LDV_RENDER_REPLAY | LDV_RENDER_PURITY)))
        return 1;
    if (!register_game_state(&render_state, 1))
        return 0;

    /* Observe the live semantic referents, including stored provenance.
     * Raw rules and semantic IDs are bijective within this process. */
    for (unsigned i = 0; i < render_state.extent_count; ++i) {
        extent_t *extent = &render_state.extents[i];
        const void *address = extent->address;
        if (address == con_actor_words)
            address = ld_con_actor_roots;
        else if (address == &con_emission_word)
            address = &ld_con_emission;
        else if (address == &con_instruction_word)
            address = &ld_con_instruction;
        else if (address == &con_compiling_actor_word)
            address = &ld_con_compiling_actor;
        else if (address == script_tags)
            address = ld_con_compiled_metadata()->words;
        else if (address == hittype_tags)
            address = ld_actor_cell_type(0, 0);
        extent->address = address;
    }

#define PROOF_EXTENT(name) \
    if (!register_extent(&render_state, #name, &name, sizeof(name))) return 0
    PROOF_EXTENT(gotpic);
    PROOF_EXTENT(visibility);
    PROOF_EXTENT(lavanumdrops);
    PROOF_EXTENT(lavanumframes);
    PROOF_EXTENT(lavadropx);
    PROOF_EXTENT(lavadropy);
    PROOF_EXTENT(lavadropsiz);
    PROOF_EXTENT(lavabakpic);
    PROOF_EXTENT(ld_logical_art);
    PROOF_EXTENT(ld_lava_evolved);
    PROOF_EXTENT(sound_voices);
#undef PROOF_EXTENT
    render_state.previous = malloc(render_state.state_size);
    render_state.current = malloc(render_state.state_size);
    return render_state.previous && render_state.current;
}

static void observe_render_animation_targets(void)
{
    for (unsigned i = 0; i < LD_ANIMATION_CAPACITY; ++i)
        animation_targets[i] = ld_animation_target(i);
}

static void snapshot_render_state(uint8_t *snapshot)
{
    observe_render_animation_targets();
    for (unsigned i = 0; i < render_state.extent_count; ++i) {
        const extent_t *extent = &render_state.extents[i];
        memcpy(snapshot + extent->offset, extent->address, extent->size);
    }
}

static int restore_render_state(const uint8_t *snapshot)
{
    for (unsigned i = 0; i < render_state.extent_count; ++i) {
        const extent_t *extent = &render_state.extents[i];
        const uint8_t *bytes = snapshot + extent->offset;
        if (!memcmp(bytes, extent->address, extent->size))
            continue;
        if (extent->address == animation_targets ||
            extent->address == ld_con_compiled_metadata()->words) {
            fprintf(stderr, "render frame changed %s\n", extent->name);
            return 0;
        }
        if (extent->address == (const uint8_t *)ld_actor_cell_type(0, 0)) {
            for (unsigned row = 0; row < LD_ACTOR_ROWS; ++row)
                for (unsigned col = 0; col < LD_ACTOR_CELLS; ++col) {
                    ld_con_value type;
                    memcpy(&type, bytes, sizeof(type));
                    if (memcmp(&type, ld_actor_cell_type(row, col), sizeof(type)) &&
                        !ld_actor_import_cell(row, col, type, hittype[row][col]))
                        return 0;
                    bytes += sizeof(type);
                }
        } else {
            memcpy((void *)extent->address, bytes, extent->size);
        }
    }
    return 1;
}

static int check_render_state(const uint8_t *expected, uint32_t cursor, const char *proof)
{
    observe_render_animation_targets();
    for (unsigned i = 0; i < render_state.extent_count; ++i) {
        const extent_t *extent = &render_state.extents[i];
        const uint8_t *bytes = expected + extent->offset;
        if (memcmp(bytes, extent->address, extent->size)) {
            size_t offset = 0;
            while (bytes[offset] == extent->address[offset])
                ++offset;
            fprintf(stderr, "Render %s frame %u cursor %u: %s[%zu] expected %02x, got %02x\n",
                    proof, proof_frames, cursor, extent->name, offset,
                    bytes[offset], extent->address[offset]);
            return 0;
        }
    }
    return 1;
}

int ldv_render_proof_frame(void (*render)(void), uint32_t cursor)
{
    ++proof_frames;
    if (!(render_modes & (LDV_RENDER_REPLAY | LDV_RENDER_PURITY))) {
        render();
        return 1;
    }
    snapshot_render_state(render_state.previous);
    ld_render_effect_record();
    render();
    ld_render_effect_counts frame = ld_render_effect_record_end();
    proof_counts.events += frame.events;
    proof_counts.rng_calls += frame.rng_calls;
    proof_counts.sprite_visits += frame.sprite_visits;
    proof_counts.sound_requests += frame.sound_requests;
    snapshot_render_state(render_state.current);

    if (render_modes & LDV_RENDER_REPLAY) {
        if (!restore_render_state(render_state.previous))
            return 0;
        if (!ld_render_effect_replay()) {
            fprintf(stderr, "Render replay frame %u cursor %u: lava pixels or RNG call count differ\n",
                    proof_frames, cursor);
            return 0;
        }
        if (!check_render_state(render_state.current, cursor, "replay"))
            return 0;
        ++replay_frames;
    }
    if (render_modes & LDV_RENDER_PURITY) {
        short view;
        memcpy(&view, screenpeek, sizeof(view));
        ld_render_probe_begin();
        for (unsigned pass = 0; pass < 2; ++pass) {
            ld_view_present(view);
            if (!check_render_state(render_state.current, cursor, "purity"))
                return 0;
            if (!ld_render_probe_lava_unchanged()) {
                fprintf(stderr, "Render purity frame %u cursor %u: resident lava pixels changed\n",
                        proof_frames, cursor);
                return 0;
            }
            ++purity_passes;
            ld_render_probe_reset();
        }
        ld_render_probe_end();
    }
    return 1;
}

void ldv_render_proof_close(void)
{
    if (render_modes & LDV_RENDER_VISIBILITY)
        printf("Visibility proof: frames=%u views=%u\n", proof_frames, ld_view_verified_passes());
    if (render_modes & (LDV_RENDER_REPLAY | LDV_RENDER_PURITY))
        printf("Render effects proof: frames=%u replay=%u purity_passes=%u events=%" PRIu64
           " rng_calls=%" PRIu64 " sprite_visits=%" PRIu64 " sound_requests=%" PRIu64 "\n",
           proof_frames, replay_frames, purity_passes, proof_counts.events,
           proof_counts.rng_calls, proof_counts.sprite_visits, proof_counts.sound_requests);
    free(render_state.previous);
    free(render_state.current);
}

static int put_u16(FILE *f, uint16_t v) { uint8_t b[2]={(uint8_t)v,(uint8_t)(v>>8)}; return fwrite(b,1,2,f)==2; }
static int put_u32(FILE *f, uint32_t v) { uint8_t b[4]={(uint8_t)v,(uint8_t)(v>>8),(uint8_t)(v>>16),(uint8_t)(v>>24)}; return fwrite(b,1,4,f)==4; }
static uint32_t get_u32(const uint8_t *p) { return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24); }

static int open_writer(writer_t *writer, const char *path, const char magic[8])
{
    int raw = writer == &raw_writer;
    if (raw) {
        for (uint32_t i = 0; i < writer->extent_count; ++i) {
            if (writer->extents[i].observation_address > UINT32_MAX) {
                fprintf(stderr, "cannot write LDV0001 address for %s\n", writer->extents[i].name);
                return 0;
            }
        }
    }
    writer->previous = calloc(writer->state_size, 1);
    writer->current = malloc(writer->state_size);
    if (!writer->previous || !writer->current) return 0;
    FILE *out = writer->out = ld_fopen(path, "wb");
    if (!out || fwrite(magic, 1, 8, out) != 8 || !put_u32(out, writer->state_size) ||
        !put_u32(out, writer->extent_count) || !put_u32(out, demo_count)) return 0;
    for (uint32_t i = 0; i < writer->extent_count; ++i) {
        const extent_t *extent = &writer->extents[i];
        uint16_t n = (uint16_t)strlen(extent->name);
        if (!put_u16(out, n) || !put_u32(out, extent->size) ||
            (raw && !put_u32(out, (uint32_t)extent->observation_address)) ||
            fwrite(extent->name, 1, n, out) != n) return 0;
    }
    return 1;
}

int ldv_open(const char *raw_path, const char *canonical_path, const char *provenance_path,
             const char *demo_path)
{
    uint8_t header[7];
    long length;
    if (demo || (!raw_path && !canonical_path) || (provenance_path && !raw_path) || !demo_path) return 0;
    demo=ld_fopen(demo_path,"rb");
    if (!demo) return 0;
    if (fseek(demo,0,SEEK_END) || (length=ftell(demo))<7 || fseek(demo,0,SEEK_SET) || fread(header,1,7,demo)!=7) goto fail;
    demo_count=get_u32(header+3);
    if (!demo_count || (uint64_t)length!=7ull+8ull*demo_count) goto fail;
    if (!refresh_con_view() ||
        (canonical_path && (!validate_text_ids() || !refresh_canonical_animation())) ||
        ((canonical_path || provenance_path) && !refresh_tags()) ||
        (raw_path && (!refresh_text_view() || !refresh_animation_view()))) goto fail;
    if (raw_path && (!register_game_state(&raw_writer, 0) ||
                     !open_writer(&raw_writer, raw_path, "LDV0001"))) goto fail;
    if (canonical_path && (!register_game_state(&canonical_writer, 1) ||
                           !open_writer(&canonical_writer, canonical_path, "LDC0001"))) goto fail;
    if (provenance_path && (!register_tags(&provenance_writer) ||
                            !open_writer(&provenance_writer, provenance_path, "LDT0001"))) goto fail;
    return 1;
fail:
    ldv_close();
    return 0;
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

int ldv_step(uint32_t cursor, const uint8_t input8[8])
{
    uint8_t expected[8];
    uint32_t bits;
    if (!demo || !input8 || cursor!=cursor_next || cursor>=demo_count) return 0;
    for (uint32_t lane=0;lane<4;lane++) {
        if (fseek(demo,(long)(7+(uint64_t)lane*demo_count+cursor),SEEK_SET) || fread(expected+lane,1,1,demo)!=1) return 0;
    }
    if (fseek(demo,(long)(7+4ull*demo_count+4ull*cursor),SEEK_SET) || fread(&bits,1,4,demo)!=4) return 0;
    bits &= ~0x00180000u;
    memcpy(expected+4,&bits,4);
    if (memcmp(expected,input8,8)) return 0;
    if (!refresh_con_view() ||
        (canonical_writer.out && (!validate_text_ids() || !refresh_canonical_animation())) ||
        ((canonical_writer.out || provenance_writer.out) && !refresh_tags()) ||
        (raw_writer.out && (!refresh_animation_view() || !refresh_text_view()))) return 0;
    unsigned actor_cell;
    int actor_status = raw_writer.out ? ld_actor_validate(&actor_cell) : LD_CON_OBSERVATION_OK;
    if (actor_status == LD_CON_OBSERVATION_INVALID) {
        fprintf(stderr, "actor reference metadata mismatch at row %u cell %u\n",
                actor_cell/LD_ACTOR_CELLS, actor_cell%LD_ACTOR_CELLS);
        return 0;
    }
    if (actor_status != LD_CON_OBSERVATION_OK)
        fprintf(stderr, "actor semantic observation unresolved at cursor %u row %u cell %u (kind %u)\n",
                cursor, actor_cell/LD_ACTOR_CELLS, actor_cell%LD_ACTOR_CELLS,
                ld_actor_cell_type(actor_cell/LD_ACTOR_CELLS, actor_cell%LD_ACTOR_CELLS)->kind);
    if (!write_step(&raw_writer, cursor, input8) ||
        !write_step(&canonical_writer, cursor, input8) ||
        !write_step(&provenance_writer, cursor, input8)) return 0;
    cursor_next++;
    return 1;
}

static int close_writer(writer_t *writer)
{
    int ok = !writer->out || fclose(writer->out) == 0;
    free(writer->previous);
    free(writer->current);
    memset(writer, 0, sizeof(*writer));
    return ok;
}

int ldv_close(void)
{
    int ok = close_writer(&raw_writer);
    if (!close_writer(&canonical_writer)) ok = 0;
    if (!close_writer(&provenance_writer)) ok = 0;
    if (demo) { fclose(demo); demo=NULL; }
    cursor_next = 0;
    return ok;
}
