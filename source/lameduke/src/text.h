#pragma once

#include <stdint.h>

namespace lameduke
{
enum { LD_MUSIC_EPISODES = 4, LD_MUSIC_LEVELS = 10, LD_MUSIC_ENVIRONMENT = 10,
       LD_MUSIC_NAME_BYTES = 13 };

/* Zero is null. IDs 1–40 identify episode/level rows, and 41–50 identify
 * environment rows. Equal filenames can have different identities. */
typedef uint32_t MusicId;
enum { LD_MUSIC_NONE = 0 };

typedef uint32_t QuoteSource;
enum { LD_QUOTE_NONE = 0, LD_QUOTE_TYPED_MESSAGE = 1 };

extern char music_fn[LD_MUSIC_EPISODES][LD_MUSIC_LEVELS][LD_MUSIC_NAME_BYTES];
extern char env_music_fn[LD_MUSIC_ENVIRONMENT][LD_MUSIC_NAME_BYTES];

MusicId S_LevelMusicId(unsigned episode, unsigned level);
MusicId S_EnvironmentMusicId(unsigned track);
const char *S_MusicName(MusicId id);
} // namespace lameduke
