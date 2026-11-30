#include "game_engine.h"

namespace lameduke
{
#include "ld_text_ref.h"

enum { LEVEL_MUSIC_COUNT = LD_MUSIC_EPISODES * LD_MUSIC_LEVELS };

ld_music_id ld_level_music(unsigned episode, unsigned level)
{
    if (episode >= LD_MUSIC_EPISODES || level >= LD_MUSIC_LEVELS)
        return LD_MUSIC_NONE;
    return 1 + episode * LD_MUSIC_LEVELS + level;
}

ld_music_id ld_environment_music(unsigned track)
{
    if (track >= LD_MUSIC_ENVIRONMENT)
        return LD_MUSIC_NONE;
    return 1 + LEVEL_MUSIC_COUNT + track;
}

const char *ld_music_name(ld_music_id id)
{
    if (id == LD_MUSIC_NONE)
        return NULL;
    unsigned index = id - 1;
    if (index < LEVEL_MUSIC_COUNT)
        return music_fn[index / LD_MUSIC_LEVELS][index % LD_MUSIC_LEVELS];
    index -= LEVEL_MUSIC_COUNT;
    return index < LD_MUSIC_ENVIRONMENT ? env_music_fn[index] : NULL;
}

} // namespace lameduke
