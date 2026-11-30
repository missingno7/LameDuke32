#ifndef SOUNDS_H
#define SOUNDS_H

#include "records.h"

#define NUM_SOUNDS 39

#ifdef LAMEDUKE_NATIVE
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

void ld_sound_capture(struct ld_sound_snapshot *state);
int ld_sound_validate(const struct ld_sound_snapshot *state);
void ld_sound_restore(const struct ld_sound_snapshot *state);
#endif

extern struct spritetype sprite[];
extern struct player_struct ps[];
extern short screenpeek;
extern struct user_defs ud;
extern struct sound_voice sound_voices[NUM_SOUNDS];

void xyzsound(short num, short i, long x, long y, long z);
void spritesound(short number, short source);
void stopsound(short num);
void pan3dsound(void);
void TestCallBack(long num);

extern void gameexit(char *message);
extern int getangle(long x, long y);
extern int MUSIC_PlaySong(unsigned char *song, int loopflag);
extern int FX_PlayVOC3D(char *data, int pitch, int angle, int distance,
                       int priority, unsigned long callback);
extern int FX_StopSound(int voice);
extern int FX_Pan3D(int voice, int angle, int distance);

/* Build's original absolute-value intrinsic (Build PRAGMAS.H). */
extern long klabs(long value);
#pragma aux klabs = \
    "test eax, eax" \
    "jns skipnegate" \
    "neg eax" \
    "skipnegate:" \
    parm nomemory [eax]

#endif
