#include "game_engine.h"

namespace lameduke
{
/* SOUNDS: the 'BootLeg CacheMaster' LIFO arena (also the Apogee Sound System USRHOOKS memory hooks), VOC loading, MIDI playback
   and positional effects through Jim Dose's ASS (FX_PlayVOC3D/FX_Pan3D). Fixed 39-name VOC table, at most 3 copies of a sound.
   Duke3D 1.5 SOUNDS.C (1996) keeps xyzsound/spritesound/stopsound/pan3dsound/TestCallBack/playmusic/USRHOOKS_*; cache names are invented. */

#include "sounds.h"
#include "ld_render_effects.h"
#include "ld_clock.h"

/* Explicit trailing NULs preserve the original literal alignment. */
char *sound_names[NUM_SOUNDS] = {
    "elev1.voc", "shooting.voc", "running.voc", "expl1.voc", "xoptor.voc",
    "glass.voc", "door1.voc", "knuckle.voc", "jump.voc", "land.voc",
    "scuba.voc", "waterfal.voc", "getweapn.voc", "bodyblop.voc\0\0\0", "bodybloa.voc",
    "bodyblor.voc", "onBoard.voc", "dripping.voc", "jetPakOn.voc", "jetPakI.voc",
    "fta_hm.voc", "fta_hf.voc", "fta_r.voc", "liteflck.voc", "biglite.voc",
    "switch.voc", "reactor.voc", "jetpakof.voc", "runningw.voc", "squish1.voc",
    "rebound.voc", "gun1.voc", "subway.voc", "clipin.voc", "clipout.voc",
    "elev3.voc", "elev2.voc", "door2.voc", "rpg.voc"
};

/* Shared storage in the game data region. */
extern struct sound_file sound_file_table[NUM_SOUNDS];
extern unsigned char music_buffer[40000];
extern char bootleg_cache[300000];

/* BootLeg CacheMaster bookkeeping owned by this module. */
int32_t cache_sizes[128], cache_depth, cache_remaining;
char *cache_cursor;

static uint32_t sound_duration[NUM_SOUNDS];
static struct ld_logical_voice active[LD_SOUND_VOICE_LIMIT];
static int device_handle[LD_SOUND_VOICE_LIMIT];
static int32_t last_handle;
static unsigned active_count;
static int sounds_loaded;
static int reference_silent;

static unsigned sound_priority(unsigned sound)
{
    return sound == 32 ? 255 : 0;
}

static uint32_t little16(const uint8_t *p)
{
    return p[0] | (uint32_t)p[1] << 8;
}

/* Measure the PCM blocks handled by MultiVoc. Accumulate in 32.32 tics and
 * round up once at the end. Continuations inherit the preceding format. */
static uint32_t voc_duration(const uint8_t *data, size_t length)
{
    if (length < 26 || memcmp(data, "Creative Voice File\x1a", 20))
        return 0;
    size_t offset = little16(data + 20);
    if (offset < 26 || offset >= length)
        return 0;

    uint64_t elapsed = 0, repeat_start = 0;
    unsigned rate = 0, frame_bytes = 0, repeats = 0, extended_rate = 0, channels = 0;
    int in_repeat = 0, infinite = 0;
    while (offset < length && data[offset]) {
        if (length - offset < 4)
            return 0;
        unsigned type = data[offset];
        size_t bytes = little16(data + offset + 1) | (size_t)data[offset + 3] << 16;
        offset += 4;
        if (bytes > length - offset || (extended_rate && type != 1))
            return 0;
        const uint8_t *block = data + offset;
        offset += bytes;
        switch (type) {
        case 1:
            if (bytes < 2 || (!extended_rate && block[1]))
                return 0;
            frame_bytes = extended_rate ? channels : 1;
            rate = extended_rate ? extended_rate : 1000000u / (256u - block[0]);
            extended_rate = 0;
            bytes -= 2;
            break;
        case 2:
            break;
        case 3: case 4: case 5:
            /* DOS and shared MultiVoc skip silence and metadata. */
            continue;
        case 6:
            if (bytes != 2 || in_repeat)
                return 0;
            in_repeat = 1;
            repeats = little16(block);
            repeat_start = elapsed;
            continue;
        case 7: {
            if (bytes || !in_repeat || elapsed == repeat_start)
                return 0;
            in_repeat = 0;
            if (repeats == UINT16_MAX) {
                infinite = 1;
                continue;
            }
            uint64_t span = elapsed - repeat_start;
            if (repeats && span > (UINT64_MAX - elapsed) / repeats)
                return 0;
            elapsed += span * repeats;
            continue;
        }
        case 8:
            if (bytes != 4 || block[2] || block[3] > 1)
                return 0;
            channels = block[3] + 1;
            extended_rate = 256000000u / (channels * (65536u - little16(block)));
            continue;
        case 9:
            if (bytes < 12 || block[5] < 1 || block[5] > 2 ||
                !((block[4] == 8 && little16(block + 6) == 0) ||
                  (block[4] == 16 && little16(block + 6) == 4)))
                return 0;
            rate = little16(block) | little16(block + 2) << 16;
            frame_bytes = (block[4] / 8) * block[5];
            bytes -= 12;
            break;
        default:
            return 0;
        }
        if (!rate || bytes % frame_bytes)
            return 0;
        uint64_t duration = (((uint64_t)(bytes / frame_bytes) * LD_CLOCK_HZ) << 32) / rate;
        if (duration > UINT64_MAX - elapsed)
            return 0;
        elapsed += duration;
    }
    if (in_repeat || extended_rate)
        return 0;
    uint64_t ticks = (elapsed >> 32) + ((uint32_t)elapsed != 0);
    return infinite ? LD_SOUND_LOOP : (ticks < LD_SOUND_LOOP ? (uint32_t)ticks : 0);
}

static void mirror_start(unsigned slot)
{
    const struct ld_logical_voice *voice = &active[slot];
    const struct sound_file *sample = &sound_file_table[voice->sound];
    int const handle = ld_fx_play_voc_3d(sample->ptr, (uint32_t)sample->length, 0,
                                         voice->angle, voice->distance,
                                         sound_priority(voice->sound), voice->sound);
    // AudioLib can reuse a finished voice's handle before its logical deadline.
    if (handle > 0)
        for (auto &previous : device_handle)
            if (previous == handle)
                previous = 0;
    device_handle[slot] = handle;
}

void ld_sound_refresh_device(void)
{
    ld_fx_stop_all_sounds();
    memset(device_handle, 0, sizeof(device_handle));
    if (ld_fx_device_active()) {
        for (unsigned slot = 0; slot < active_count; ++slot)
            mirror_start(slot);
        pan3dsound();
    }
}

static void finish_voice(unsigned slot)
{
    ld_render_effect_sound_finished(active[slot].sound);
    if (device_handle[slot] > 0)
        ld_fx_stop_sound(device_handle[slot]);
    --active_count;
    memmove(active + slot, active + slot + 1, (active_count - slot) * sizeof(*active));
    memmove(device_handle + slot, device_handle + slot + 1,
            (active_count - slot) * sizeof(*device_handle));
    active[active_count] = ld_logical_voice{};
    device_handle[active_count] = 0;
}

void ld_sound_advance(unsigned tics)
{
    for (unsigned slot = 0; slot < active_count;) {
        uint32_t remaining = active[slot].remaining;
        if (remaining != LD_SOUND_LOOP && remaining <= tics) {
            finish_voice(slot);
            continue;
        }
        if (remaining != LD_SOUND_LOOP)
            active[slot].remaining -= tics;
        ++slot;
    }
}

void ld_sound_stop_all(void)
{
    while (active_count)
        finish_voice(0);
}

void ld_sound_set_reference_silent(void)
{
    reference_silent = 1;
}

static int32_t allocate_handle(void)
{
    for (;;) {
        unsigned sound;
        unsigned slot;
        last_handle = last_handle == INT32_MAX ? 1 : last_handle + 1;
        for (sound = 0; sound < NUM_SOUNDS; ++sound)
            if (sound_voices[sound].voice == last_handle)
                break;
        for (slot = 0; slot < active_count; ++slot)
            if (active[slot].handle == last_handle)
                break;
        if (sound == NUM_SOUNDS && slot == active_count)
            return last_handle;
    }
}

static int32_t start_logical_voice(short sound, unsigned angle, unsigned distance)
{
    if (!sound_duration[sound])
        return 0;
    if (active_count == LD_SOUND_VOICE_LIMIT) {
        unsigned victim = 0;
        for (unsigned slot = 1; slot < active_count; ++slot)
            if (sound_priority(active[slot].sound) < sound_priority(active[victim].sound))
                victim = slot;
        if (sound_priority(sound) < sound_priority(active[victim].sound))
            return 0;
        finish_voice(victim);
    }
    unsigned slot = active_count++;
    active[slot] = (struct ld_logical_voice){allocate_handle(), sound_duration[sound],
                                            uint8_t(sound), uint8_t(angle), uint8_t(distance)};
    mirror_start(slot);
    return active[slot].handle;
}

void ld_sound_capture(struct ld_sound_snapshot *state)
{
    memcpy(state->latest, sound_voices, sizeof(state->latest));
    memcpy(state->active, active, sizeof(active));
    state->last_handle = last_handle;
    state->toggle = ud.SoundToggle;
}

int ld_sound_validate(const struct ld_sound_snapshot *state)
{
    unsigned copies[NUM_SOUNDS] = {0};
    int empty = 0;
    if (state->last_handle < 0 || state->toggle > 1)
        return 0;
    for (unsigned slot = 0; slot < LD_SOUND_VOICE_LIMIT; ++slot) {
        const struct ld_logical_voice *voice = &state->active[slot];
        if (!voice->handle) {
            if (voice->remaining || voice->sound || voice->angle || voice->distance)
                return 0;
            empty = 1;
            continue;
        }
        if (empty || voice->handle < 0 || !state->last_handle || voice->sound >= NUM_SOUNDS ||
            voice->angle >= 128 || !voice->remaining ||
            (voice->remaining == LD_SOUND_LOOP) != (sound_duration[voice->sound] == LD_SOUND_LOOP) ||
            voice->remaining > sound_duration[voice->sound])
            return 0;
        for (unsigned previous = 0; previous < slot; ++previous)
            if (state->active[previous].handle == voice->handle)
                return 0;
        for (unsigned sound = 0; sound < NUM_SOUNDS; ++sound)
            if (state->latest[sound].voice == voice->handle && sound != voice->sound)
                return 0;
        ++copies[voice->sound];
    }
    for (unsigned sound = 0; sound < NUM_SOUNDS; ++sound) {
        const struct sound_voice *latest = &state->latest[sound];
        if (latest->num > 3 || latest->num > copies[sound] || latest->voice < 0 ||
            (latest->num && !latest->voice) || (latest->voice && !state->last_handle) ||
            latest->i < 0 || latest->i >= LD_MAXSPRITES)
            return 0;
    }
    return 1;
}

void ld_sound_restore(const struct ld_sound_snapshot *state)
{
    memcpy(sound_voices, state->latest, sizeof(state->latest));
    memcpy(active, state->active, sizeof(active));
    last_handle = state->last_handle;
    ud.SoundToggle = state->toggle;
    active_count = 0;
    while (active_count < LD_SOUND_VOICE_LIMIT && active[active_count].handle)
        ++active_count;
    ld_sound_refresh_device();
}

/* BootLeg CacheMaster: allocate size bytes from the LIFO arena (exits on overflow). */
char *bootleg_cache_alloc(int32_t size)
{
    if (cache_depth > 127)
        gameexit("Clog Error.");

    cache_sizes[cache_depth] = size;
    cache_depth++;
    cache_cursor += size;
    cache_remaining -= size;
    if (cache_remaining <= 0)
        gameexit("Out of memory!\0");

    return cache_cursor - size;
}

/* Free the newest BootLeg cache block. */
void bootleg_cache_pop(void)
{
    if (cache_depth > 0) {
        cache_depth--;
        cache_cursor -= cache_sizes[cache_depth];
        cache_remaining += cache_sizes[cache_depth];
    }
}

/* Initialise the BootLeg CacheMaster arena (300000 bytes). */
void init_bootleg_cache(void)
{
    sounds_loaded = 0;
    reference_silent = 0;
    memset(sound_file_table, 0, sizeof(sound_file_table));
    memset(sound_duration, 0, sizeof(sound_duration));
    cache_cursor = bootleg_cache;
    cache_depth = 0;
    cache_remaining = sizeof(bootleg_cache);
}

/* Load every available VOC into the BootLeg cache. */
void loadsounds(void)
{
    int32_t i, l;
    int fp;
    char *data;

    if (sounds_loaded)
        return;
    sounds_loaded = 1;
    for (i = 0; i < NUM_SOUNDS; i++) {
        fp = ld_open(sound_names[i], O_RDONLY | O_BINARY, S_IREAD);
        if (fp != -1) {
            auto const length = buildvfs_length(fp);
            if (length <= 0 || length > INT32_MAX) gameexit("Invalid sound file length.");
            l = static_cast<int32_t>(length);
            data = bootleg_cache_alloc(l);
            if (read(fp, data, l) != l) gameexit("Cannot read complete sound file.");
            close(fp);
            sound_file_table[i].ptr = data;
            sound_file_table[i].length = l;
            sound_duration[i] = voc_duration((const uint8_t *)data, l);
        }
    }
}

/* Stop the sequencer before replacing the bytes it references. */
void playmusic(const char *name)
{
    if (!ld_music_device_active())
        return;

    ld_music_stop_song();
    FILE *file = name && *name ? ld_fopen(name, "rb") : nullptr;
    if (!file)
        return;

    size_t const length = fread(music_buffer, 1, sizeof(music_buffer), file);
    bool const complete = fgetc(file) == EOF && !ferror(file);
    fclose(file);
    if (!complete || !length || ld_music_play_song(music_buffer, uint32_t(length), 1) != 0)
        LOG_F(WARNING, "Cannot play MIDI %s", name);
    else if (!ud.MusicToggle)
        ld_music_pause();
}

void ld_restart_level_music()
{
    playmusic(ld_music_name(ps[screenpeek].music));
}

/* Play sound num at map position x,y (owner sprite i, -1 = player 0). */
void xyzsound(short num, short i, int32_t x, int32_t y, int32_t z)
{
    short sndang, ca;
    int32_t voice, dy, sndist, cy, cx;
    if (reference_silent)
        return;

    if ((unsigned)num >= NUM_SOUNDS || ud.SoundToggle == 0 || sound_voices[num].num > 2)
        return;

    if (ud.camerasprite == -1) {
        cx = ps[screenpeek].posx;
        cy = ps[screenpeek].posy;
        ca = ps[screenpeek].ang + ps[screenpeek].look_ang;
    } else {
        cx = sprite[ud.camerasprite].x;
        cy = sprite[ud.camerasprite].y;
        ca = sprite[ud.camerasprite].ang;
    }

    dy = cy - y;
    sndang = 2048 + ca - getangle(cx - x, dy);
    sndang &= 2047;
    sndist = klabs(cx - x) + klabs(dy);
    if (num == 17)
        sndist <<= 5;
    if ((sndist >> 6) > 255)
        return;

    voice = start_logical_voice(num, sndang >> 4, sndist >> 6);
    if (voice > 0)
        ld_render_effect_sound_started(num, i, voice, x, y, z);
}

/* Play sound num at sprite i (inline copy of xyzsound). */
/* The indices use the signed low words of the register arguments. */
void spritesound(short number, short source)
{
    xyzsound(number, source, sprite[source].x, sprite[source].y, sprite[source].z);
}

/* Stop sound num (its last voice). */
void stopsound(short num)
{
    if ((unsigned)num >= NUM_SOUNDS)
        return;
    for (unsigned slot = 0; slot < active_count; ++slot)
        if (active[slot].handle == sound_voices[num].voice) {
            finish_voice(slot);
            break;
        }
    /* Preserve the original decrement after the synchronous stop callback. */
    ld_render_effect_sound_finished(num);
}

/* Re-pan all playing sounds to their owners (call once per frame). */
void pan3dsound(void)
{
    int32_t cy, cx, dx, dy, sndist;
    short ca, sndang;
    int32_t j;

    if (!ld_fx_device_active())
        return;
    if (ud.camerasprite == -1) {
        cx = ps[screenpeek].posx;
        cy = ps[screenpeek].posy;
        ca = ps[screenpeek].ang + ps[screenpeek].look_ang;
    } else {
        cx = sprite[ud.camerasprite].x;
        cy = sprite[ud.camerasprite].y;
        ca = sprite[ud.camerasprite].ang;
    }

    for (j = 0; j < NUM_SOUNDS; j++) {
        if (sound_voices[j].num) {
            dx = sprite[sound_voices[j].i].x;
            dy = sprite[sound_voices[j].i].y;
            sndang = 2048 + ca - getangle(cx - dx, cy - dy);
            sndang &= 2047;
            sndist = klabs(cx - dx) + klabs(cy - dy);
            for (unsigned slot = 0; slot < active_count; ++slot)
                if (active[slot].handle == sound_voices[j].voice && device_handle[slot] > 0) {
                    ld_fx_pan_3d(device_handle[slot], sndang >> 4, sndist >> 6);
                    break;
                }
        }
    }
}

} // namespace lameduke
