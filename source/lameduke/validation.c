#include "ld_validation.h"
#include "ld_actor_state.h"
#include "ld_animation.h"
#include "ld_con_ref.h"

#include <stdio.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#include "ld_platform.h"

#pragma pack(push)
#include "records.h"
#pragma pack(pop)

#define LDV_MAX_EXTENTS 128
#define LDV_PAGE 256u

typedef struct {
    char name[64];
    const uint8_t *address;
    uintptr_t observation_address;
    uint32_t size;
    uint32_t offset;
} extent_t;
static extent_t extents[LDV_MAX_EXTENTS];
static uint32_t extent_count, state_size, demo_count, cursor_next;
static uint8_t *previous, *current;
static FILE *out, *demo;
extern struct player_struct ps[17];
extern unsigned char typemessage[80];
extern ld_quote_source user_quote_source;

/* Raw player rows keep the x86 DOS stride and pointer slot. */
typedef char ldv_player_size[sizeof(ps[0]) == 176 ? 1 : -1];
typedef char ldv_player_music_offset[offsetof(struct player_struct, music) == 134 ? 1 : -1];
static struct player_struct legacy_players[17];
static uint32_t legacy_quote_word;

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

int ldv_register_game_state(void)
{
#define R(name, bytes) do { if (!ldv_register_extent(#name, &name, (bytes))) return 0; } while (0)
    if (!refresh_text_view() || !ldv_register_extent("ps", legacy_players, sizeof(legacy_players))) return 0;
    R(sprite,38u*4096u); R(sector,37u*1024u); R(wall,35u*8192u);
    R(hittype,20u*4096u);
    if (!refresh_con_view() ||
        !ldv_register_extent("actorscrptr", con_actor_words, sizeof(con_actor_words))) return 0;
    if (!ldv_register_extent_at("script", script, 4u*6144u,
                                 (uintptr_t)ld_con_reference_base())) return 0;
    if (!ldv_register_extent("scriptptr", &con_emission_word, sizeof(con_emission_word)) ||
        !ldv_register_extent("insptr", &con_instruction_word, sizeof(con_instruction_word)) ||
        !ldv_register_extent("parsing_actor", &con_compiling_actor_word, sizeof(con_compiling_actor_word))) return 0;
    R(killit_flag,1); R(animwall,6u*256u); R(numanimwalls,2);
    R(animatesect,2u*512u);
    if (!refresh_animation_view() || !ldv_register_extent("animateptr",animation_pointer_words,sizeof(animation_pointer_words))) return 0;
    R(animategoal,4u*512u); R(animatevel,4u*512u);
    R(animatecnt,4); R(msx,4u*1024u); R(msy,4u*1024u); R(tempwallptr,4); R(level_tick_state,1);
    R(randomseed,4); if (!ldv_register_extent("libc_rand_state",&ld_libc_rand_state,4)) return 0;
    R(randomstash,2); R(lockclock,4); R(totalclock,4); R(totalclocklock,4); R(ud,21);
    R(neartagsprite,2); R(neartagsector,2); R(neartagwall,2); R(neartaghitdist,4); R(camsprite,2);
    R(numwalls,2); R(numsectors,2); R(spritepal,4096); R(show2dwall,1024); R(show2dsprite,512);
    R(headspritesect,2050); R(headspritestat,2050); R(prevspritesect,8192); R(prevspritestat,8192);
    R(nextspritesect,8192); R(nextspritestat,8192);
    if (!ldv_register_extent("user_quote", &legacy_quote_word, sizeof(legacy_quote_word))) return 0;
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
    return 1;
}

static int put_u16(FILE *f, uint16_t v) { uint8_t b[2]={(uint8_t)v,(uint8_t)(v>>8)}; return fwrite(b,1,2,f)==2; }
static int put_u32(FILE *f, uint32_t v) { uint8_t b[4]={(uint8_t)v,(uint8_t)(v>>8),(uint8_t)(v>>16),(uint8_t)(v>>24)}; return fwrite(b,1,4,f)==4; }
static uint32_t get_u32(const uint8_t *p) { return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24); }

int ldv_register_extent(const char *name, const void *address, uint32_t size)
{
    return ldv_register_extent_at(name, address, size, (uintptr_t)address);
}

int ldv_register_extent_at(const char *name, const void *address, uint32_t size,
                           uintptr_t observation_address)
{
    size_t n;
    if (out || !name || !address || !size || extent_count==LDV_MAX_EXTENTS) return 0;
    n=strlen(name);
    if (!n || n>=sizeof(extents[0].name) || state_size>UINT32_MAX-size) return 0;
    for (uint32_t i=0;i<extent_count;i++) if (!strcmp(name,extents[i].name)) return 0;
    memcpy(extents[extent_count].name,name,n+1);
    extents[extent_count].address=(const uint8_t *)address;
    extents[extent_count].observation_address=observation_address;
    extents[extent_count].size=size;
    extents[extent_count].offset=state_size;
    state_size+=size;
    extent_count++;
    return 1;
}

int ldv_open(const char *output_path, const char *demo_path)
{
    uint8_t header[7];
    long length;
    if (out || !extent_count || !state_size || !output_path || !demo_path) return 0;
    demo=fopen(demo_path,"rb");
    if (!demo) return 0;
    if (fseek(demo,0,SEEK_END) || (length=ftell(demo))<7 || fseek(demo,0,SEEK_SET) || fread(header,1,7,demo)!=7) goto fail;
    demo_count=get_u32(header+3);
    if (!demo_count || (uint64_t)length!=7ull+8ull*demo_count) goto fail;
    out=fopen(output_path,"wb");
    if (!out) goto fail;
    previous=(uint8_t *)calloc(state_size,1);
    current=(uint8_t *)malloc(state_size);
    if (!previous || !current) goto fail;
    if (fwrite("LDV0001\0",1,8,out)!=8 || !put_u32(out,state_size) || !put_u32(out,extent_count) || !put_u32(out,demo_count)) goto fail;
    for (uint32_t i=0;i<extent_count;i++) {
        uint16_t n=(uint16_t)strlen(extents[i].name);
        if (extents[i].observation_address>UINT32_MAX || !put_u16(out,n) ||
            !put_u32(out,extents[i].size) || !put_u32(out,(uint32_t)extents[i].observation_address) ||
            fwrite(extents[i].name,1,n,out)!=n) goto fail;
    }
    return 1;
fail:
    ldv_close();
    return 0;
}

int ldv_step(uint32_t cursor, const uint8_t input8[8])
{
    uint8_t expected[8];
    uint32_t bits;
    if (!out || !input8 || cursor!=cursor_next || cursor>=demo_count) return 0;
    for (uint32_t lane=0;lane<4;lane++) {
        if (fseek(demo,(long)(7+(uint64_t)lane*demo_count+cursor),SEEK_SET) || fread(expected+lane,1,1,demo)!=1) return 0;
    }
    if (fseek(demo,(long)(7+4ull*demo_count+4ull*cursor),SEEK_SET) || fread(&bits,1,4,demo)!=4) return 0;
    bits &= ~0x00180000u;
    memcpy(expected+4,&bits,4);
    if (memcmp(expected,input8,8)) return 0;
    if (!refresh_animation_view() || !refresh_text_view() || !refresh_con_view()) return 0;
    unsigned actor_cell;
    int actor_status = ld_actor_validate(&actor_cell);
    if (actor_status == LD_CON_OBSERVATION_INVALID) {
        fprintf(stderr, "actor reference metadata mismatch at row %u cell %u\n",
                actor_cell/LD_ACTOR_CELLS, actor_cell%LD_ACTOR_CELLS);
        return 0;
    }
    if (actor_status != LD_CON_OBSERVATION_OK)
        fprintf(stderr, "actor semantic observation unresolved at cursor %u row %u cell %u (kind %u)\n",
                cursor, actor_cell/LD_ACTOR_CELLS, actor_cell%LD_ACTOR_CELLS,
                ld_actor_cell_type(actor_cell/LD_ACTOR_CELLS, actor_cell%LD_ACTOR_CELLS)->kind);
    for (uint32_t i=0;i<extent_count;i++) memcpy(current+extents[i].offset,extents[i].address,extents[i].size);
    if (!put_u32(out,cursor) || fwrite(input8,1,8,out)!=8) return 0;
    for (uint32_t page=0;page<state_size;page+=LDV_PAGE) {
        uint32_t n=state_size-page; if (n>LDV_PAGE) n=LDV_PAGE;
        if (!memcmp(current+page,previous+page,n)) continue;
        if (!put_u32(out,page) || !put_u16(out,(uint16_t)n) || fwrite(current+page,1,n,out)!=n) return 0;
        memcpy(previous+page,current+page,n);
    }
    if (!put_u32(out,UINT32_MAX)) return 0;
    cursor_next++;
    return 1;
}

int ldv_close(void)
{
    int ok=1;
    if (out) { if (fflush(out) || fclose(out)) ok=0; out=NULL; }
    if (demo) { fclose(demo); demo=NULL; }
    free(previous); previous=NULL; free(current); current=NULL;
    return ok;
}

uint32_t ldv_demo_count(void) { return demo_count; }
