#ifndef SOUNDS_H
#define SOUNDS_H

#include "records.h"

#define NUM_SOUNDS 39

#include "ld_audio.h"

#define LD_SOUND_LOOP UINT32_MAX

struct ld_logical_voice {
    int32_t handle;
    uint32_t remaining;
    uint8_t sound, angle, distance;
};

struct ld_sound_snapshot {
    struct sound_voice latest[NUM_SOUNDS];
    struct ld_logical_voice active[LD_SOUND_VOICE_LIMIT]; /* Oldest first, zero handles at the end. */
    int32_t last_handle;
    uint8_t toggle;
};


extern struct player_struct ps[];
extern short screenpeek;
extern struct user_defs ud;
extern struct sound_voice sound_voices[NUM_SOUNDS];

/* Build's original absolute-value intrinsic (Build PRAGMAS.H). */

#endif
