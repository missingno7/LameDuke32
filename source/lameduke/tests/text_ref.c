#include "ld_text_ref.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void check(int ok, const char *message)
{
    if (!ok) {
        fprintf(stderr, "text references: %s\n", message);
        exit(1);
    }
}

static void check_music_rows(void)
{
    for (unsigned episode = 0; episode < LD_MUSIC_EPISODES; ++episode)
        for (unsigned level = 0; level < LD_MUSIC_LEVELS; ++level)
            check(ld_music_name(ld_level_music(episode, level)) == music_fn[episode][level],
                  "episode/level ID resolves its own row");
    for (unsigned track = 0; track < LD_MUSIC_ENVIRONMENT; ++track)
        check(ld_music_name(ld_environment_music(track)) == env_music_fn[track],
              "environment ID resolves its own row");
    check(!ld_music_name(LD_MUSIC_NONE) && !ld_music_name(UINT32_MAX), "null and invalid IDs");
    check(!ld_level_music(4, 0) && !ld_level_music(0, 10) && !ld_environment_music(10) &&
          !ld_environment_music((unsigned)-1), "invalid selections do not cross table rows");
}

#ifndef LD_TEXT_GAME_TEST
char music_fn[LD_MUSIC_EPISODES][LD_MUSIC_LEVELS][LD_MUSIC_NAME_BYTES];
char env_music_fn[LD_MUSIC_ENVIRONMENT][LD_MUSIC_NAME_BYTES];

int main(void)
{
    check_music_rows();
    puts("portable music table IDs passed");
    return 0;
}
#else
#include "actors.h"
#include "ld_host.h"

extern struct user_defs ud;
extern ld_quote_source user_quote_source;
extern short user_quote_time;
extern unsigned char typemessage[80];
extern void movefx(void);
extern void getpackets(void);
extern void operatefta(short player);
extern void saveplayer(char slot);
extern void loadplayer(char slot);

int ld_sound_enabled;
static const char *played;
static unsigned starts, volume_calls, glyphs;
static int packet_ready;

void __wrap_playmusic(const char *song)
{
    played = song;
    ++starts;
}

void __wrap_ld_music_set_volume(int volume)
{
    check(volume == ud.music_volume, "music volume after start");
    ++volume_calls;
}

short __wrap_getpacket(short *other, unsigned char *buffer)
{
    if (!packet_ready)
        return 0;
    packet_ready = 0;
    *other = 0;
    buffer[0] = 4;
    buffer[1] = 'A';
    return 2;
}

void __wrap_overwritesprite(long x, long y, long tile, long shade, long flags, long palette)
{
    (void)shade; (void)flags; (void)palette;
    check(x == 8 && y == 162 && tile == 'B' + 991, "draw from current chat buffer");
    ++glyphs;
}

/* Keep the actual save stream and overlay behavior, with board I/O isolated. */
int __wrap_saveboard(char *name, long *x, long *y, long *z, short *ang, short *sect)
{
    (void)name; (void)x; (void)y; (void)z; (void)ang; (void)sect;
    return 0;
}

int __wrap_loadboard(char *name, long *x, long *y, long *z, short *ang, short *sect)
{
    return __wrap_saveboard(name, x, y, z, ang, sect);
}

int main(int argc, char **argv)
{
    check(argc == 3 && ld_platform_init(argv[1], argv[2], 1) == 0, "writable test overlay");
    check_music_rows();
    strcpy(music_fn[1][2], "MATCH.MID");
    strcpy(env_music_fn[3], "MATCH.MID");
    ps[0].volume = 1;
    ps[0].level = 2;
    ud.music_volume = 127;
    headspritestat[STAT_FX] = 1;
    nextspritestat[1] = -1;
    sprite[1].lotag = 3;

    movefx();
    check(starts == 1 && volume_calls == 1 && played == music_fn[1][2], "level song selection");
    hittype[1][0] = 0;
    movefx();
    check(starts == 1 && volume_calls == 1, "same ID does not restart");
    hittype[1][0] = 2;
    movefx();
    check(starts == 2 && volume_calls == 2 && played == env_music_fn[3], "distinct rows with matching names restart");
    sprite[1].lotag = 10;
    hittype[1][0] = 2;
    movefx();
    check(starts == 2 && hittype[1][0] == 3 && ps[0].music == ld_environment_music(3),
          "invalid selection leaves current song and advances the effect");

    packet_ready = 1;
    getpackets();
    check(user_quote_source == LD_QUOTE_TYPED_MESSAGE && user_quote_time == 16 && !typemessage[0],
          "chat packet keeps its historical timer and initial buffer clear");
    typemessage[0] = 'B';
    operatefta(0);
    check(glyphs == 1 && user_quote_time == 15, "quote follows current buffer and decrements");

    saveplayer(0);
    check(ps[0].music == ld_environment_music(3), "save leaves the live selection intact");
    const char *save = "SAVE___1.SAV";
    FILE *fp = fopen(save, "rb");
    struct player_struct saved;
    check(fp && fread(&saved, sizeof(saved), 1, fp) == 1 && fclose(fp) == 0, "read saved player row");
    check(saved.music == LD_MUSIC_NONE && saved.volume == 1 && saved.level == 2, "save keeps the old layout with null music");
    /* A truncated old save reaches one byte into the music pointer slot. */
    saved.music = 3;
    fp = fopen(save, "wb");
    size_t bytes = offsetof(struct player_struct, music) + 1;
    check(fp && fwrite(&saved, 1, bytes, fp) == bytes && fclose(fp) == 0, "write partial old player row");
    ps[1].music = ld_level_music(1, 2);
    loadplayer(0);
    check(ps[0].music == LD_MUSIC_NONE && ps[1].music == ld_level_music(1, 2) && starts == 2,
          "restore clears only touched music slots and does not start playback");
    puts("real music selection, mutable chat, and transitional save boundaries passed");
    return 0;
}
#endif
