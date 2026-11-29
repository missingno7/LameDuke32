/*
 * Native Windows audio bridge for the December 1994 game.
 *
 * The original program used the Apogee Sound System, which depended on DOS
 * device drivers. This module keeps the game's sound API and data flow while
 * submitting the original Creative VOC samples and MIDI bytes to WinMM.
 * It intentionally lives outside the recovered game and renderer sources.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "../game/records.h"

extern int ld_headless;
extern char option[6];
extern struct user_defs ud;
extern struct fx_device fx_device;
extern int sound_device_map[];
extern void loadsounds(void);
extern void TestCallBack(unsigned long number);
extern void ld_fatal(const char *message);
extern void ld_timer_set_bios_chain(int enabled);
int FX_SetupCard(int card, void *device);
int FX_Init(int card, int voices, int channels, int bits, unsigned rate);
int FX_SetCallBack(void (*function)(unsigned long));
void FX_SetVolume(int volume);
int FX_Shutdown(void);
char *FX_ErrorString(int error);
int MUSIC_Init(int card, int address);
int MUSIC_Shutdown(void);
char *MUSIC_ErrorString(int error);
void MUSIC_SetVolume(int volume);

typedef struct ld_voice {
    HWAVEOUT device;
    WAVEHDR header;
    unsigned char *pcm;
    unsigned long callback_value;
    volatile LONG active;
    int left;
    int right;
    volatile LONG completion_pending;
} ld_voice;

static ld_voice voices[16];
static int voice_count = 4;
static int voice_volume = 255;
static int voice_initialized;
static void (*voice_callback)(unsigned long);
static int audio_error;

static HMIDISTRM midi_stream;
static MIDIHDR *midi_headers;
static unsigned int midi_header_count;
static unsigned char *midi_events;
static int midi_initialized;
static int midi_paused;
static int midi_error;
static int midi_volume = 255;
static int midi_looping;
static int midi_bios_chain_active;
static volatile LONG midi_restart_pending;
static volatile LONG midi_headers_done;
static volatile LONG midi_headers_queued;
static int ld_audio_active;

void FX_StopAllSounds(void);
int FX_StopSound(int voice);
void ld_audio_poll(void);

static DWORD ld_wave_volume(int left, int right)
{
    left = left < 0 ? 0 : (left > 255 ? 255 : left);
    right = right < 0 ? 0 : (right > 255 ? 255 : right);
    return (DWORD)((left * voice_volume / 255) * 257u) |
           ((DWORD)((right * voice_volume / 255) * 257u) << 16);
}

static MMRESULT ld_voice_release(ld_voice *voice, int reset)
{
    unsigned int spins = 0;
    MMRESULT status;
    if (!voice->device) {
        free(voice->pcm); voice->pcm = NULL;
        voice->active = 0;
        return MMSYSERR_NOERROR;
    }
    if (reset) waveOutReset(voice->device);
    while (voice->header.dwFlags & WHDR_INQUEUE) {
        if (spins++ >= 5000) return MMSYSERR_ERROR;
        Sleep(1);
    }
    if (voice->header.dwFlags & WHDR_PREPARED) {
        status = waveOutUnprepareHeader(voice->device, &voice->header, sizeof(voice->header));
        if (status != MMSYSERR_NOERROR) return status;
    }
    status = waveOutClose(voice->device);
    if (status != MMSYSERR_NOERROR) return status;
    voice->device = NULL;
    free(voice->pcm); voice->pcm = NULL;
    voice->active = 0;
    InterlockedExchange(&voice->completion_pending, 0);
    return MMSYSERR_NOERROR;
}

void ld_audio_init(int enabled)
{
    int status;
    int device;
    if (ld_audio_active) return;
    if (!enabled || ld_headless) {
        option[1] = 0;
        option[2] = 0;
        return;
    }
    /* `--sound` is an explicit request for both effects and music. */
    option[1] = 1;
    option[2] = 1;
    device = sound_device_map[(unsigned char)option[1]];
    if (option[1]) {
        status = FX_SetupCard(device, &fx_device);
        if (status) { ld_fatal(FX_ErrorString(status)); return; }
        loadsounds();
        status = FX_Init(device, 4, 2, 16, 11000);
        if (status) { ld_fatal(FX_ErrorString(status)); return; }
        FX_SetCallBack(TestCallBack);
        FX_SetVolume(ud.sound_volume);
    }
    if (option[2]) {
        status = MUSIC_Init(device, 0);
        if (status) { ld_fatal(MUSIC_ErrorString(status)); return; }
        MUSIC_SetVolume(ud.music_volume);
    }
    ld_audio_active = 1;
}

void ld_audio_shutdown(void)
{
    MUSIC_Shutdown();
    FX_Shutdown();
    ld_audio_active = 0;
}

static unsigned long rd24(const unsigned char *p)
{
    return (unsigned long)p[0] | ((unsigned long)p[1] << 8) | ((unsigned long)p[2] << 16);
}

static unsigned long rd32be(const unsigned char *p)
{
    return ((unsigned long)p[0] << 24) | ((unsigned long)p[1] << 16) |
           ((unsigned long)p[2] << 8) | (unsigned long)p[3];
}

static unsigned short rd16be(const unsigned char *p)
{
    return (unsigned short)(((unsigned)p[0] << 8) | p[1]);
}

static unsigned int rd16le(const unsigned char *p)
{
    return (unsigned int)p[0] | ((unsigned int)p[1] << 8);
}

static int voc_sample_count(const unsigned char *voc, unsigned long *rate, int *bits, int *channels)
{
    unsigned long offset = 26, count = 0;
    *rate = 11025;
    *bits = 8;
    *channels = 1;
    while (offset < 16u * 1024u * 1024u) {
        unsigned char type = voc[offset++];
        unsigned long length;
        if (type == 0) break;
        if (offset + 3 > 16u * 1024u * 1024u) break;
        length = rd24(voc + offset);
        offset += 3;
        if (!length) continue;
        if (type == 1 && length >= 2) {
            unsigned int tc = voc[offset];
            unsigned int codec = voc[offset + 1];
            if (codec != 0) return -1;
            *rate = 1000000u / (256u - tc);
            *bits = 8;
            *channels = 1;
            count += length - 2;
        } else if (type == 3 && length >= 3) {
            *rate = 1000000u / (256u - voc[offset + 2]);
            *bits = 8;
            *channels = 1;
            count += rd16le(voc + offset) + 1;
        } else if (type == 2) {
            count += length;
        } else if (type == 9 && length >= 12) {
            *rate = rd32be(voc + offset);
            *bits = voc[offset + 4];
            *channels = voc[offset + 5];
            if ((voc[offset + 6] | voc[offset + 7]) != 0 || *bits != 8 || *channels != 1) return -1;
            count += length - 12;
        }
        if (offset + length < offset) break;
        offset += length;
    }
    if (!count || *rate < 4000 || *rate > 192000) return -1;
    if (count > 128u * 1024u * 1024u) return -1;
    return (int)count;
}

static unsigned char *voc_decode(const unsigned char *voc, unsigned long *out_bytes,
                                 unsigned long *out_rate)
{
    unsigned long rate, offset = 26;
    int bits, channels, sample_count = voc_sample_count(voc, &rate, &bits, &channels);
    unsigned char *pcm;
    unsigned long dst = 0;
    if (sample_count < 0) return NULL;
    /* Keep samples in their source format; WinMM performs the device conversion. */
    pcm = (unsigned char *)malloc((size_t)sample_count + 16);
    if (!pcm) return NULL;
    while (offset < 16u * 1024u * 1024u) {
        unsigned char type = voc[offset++];
        unsigned long length;
        const unsigned char *src;
        unsigned long n;
        if (type == 0) break;
        if (offset + 3 > 16u * 1024u * 1024u) break;
        length = rd24(voc + offset); offset += 3;
        if (type == 1 && length >= 2) { src = voc + offset + 2; n = length - 2; }
        else if (type == 2) { src = voc + offset; n = length; }
        else if (type == 3 && length >= 3) {
            n = rd16le(voc + offset) + 1;
            if (dst + n > (unsigned long)sample_count) { free(pcm); return NULL; }
            memset(pcm + dst, 0x80, n);
            dst += n;
            offset += length;
            continue;
        }
        else if (type == 9 && length >= 12) { src = voc + offset + 12; n = length - 12; }
        else { offset += length; continue; }
        if (dst + n > (unsigned long)sample_count) { free(pcm); return NULL; }
        memcpy(pcm + dst, src, n);
        dst += n;
        offset += length;
    }
    if (!dst) { free(pcm); return NULL; }
    *out_bytes = dst;
    *out_rate = rate;
    return pcm;
}

static void CALLBACK wave_done(HWAVEOUT device, UINT message, DWORD_PTR instance,
                               DWORD_PTR param1, DWORD_PTR param2)
{
    ld_voice *v = (ld_voice *)instance;
    (void)device; (void)param2;
    if (message == WOM_DONE && v && (WAVEHDR *)param1 == &v->header) {
        InterlockedExchange(&v->completion_pending, 1);
    }
}

static int voc_start_voice(int index, char *data, int angle, int distance,
                           int priority, unsigned long callback)
{
    ld_voice *v = &voices[index];
    unsigned long bytes, rate;
    unsigned char *pcm;
    WAVEFORMATEX fmt;
    int pan = angle - 64;
    int attenuation;
    MMRESULT status;
    (void)priority;
    if (v->device) {
        int naturally_finished = InterlockedCompareExchange(&v->completion_pending, 0, 0) != 0;
        unsigned long old_callback = v->callback_value;
        if (ld_voice_release(v, !naturally_finished) != MMSYSERR_NOERROR) return -1;
        if (naturally_finished && voice_callback) voice_callback(old_callback);
    }
    InterlockedExchange(&v->completion_pending, 0);
    pcm = voc_decode((const unsigned char *)data, &bytes, &rate);
    if (!pcm) return -1;
    memset(&fmt, 0, sizeof(fmt));
    fmt.wFormatTag = WAVE_FORMAT_PCM;
    fmt.nChannels = 1;
    fmt.nSamplesPerSec = rate;
    fmt.wBitsPerSample = 8;
    /* The legacy samples used here are 8-bit Creative VOC. */
    fmt.nBlockAlign = 1;
    fmt.nAvgBytesPerSec = fmt.nSamplesPerSec;
    status = waveOutOpen(&v->device, WAVE_MAPPER, &fmt,
                         (DWORD_PTR)wave_done, (DWORD_PTR)v, CALLBACK_FUNCTION);
    if (status != MMSYSERR_NOERROR) { free(pcm); v->device = NULL; return -1; }
    v->pcm = pcm;
    memset(&v->header, 0, sizeof(v->header));
    v->header.lpData = (LPSTR)pcm;
    v->header.dwBufferLength = bytes;
    v->callback_value = callback;
    v->active = 1;
    if (waveOutPrepareHeader(v->device, &v->header, sizeof(v->header)) != MMSYSERR_NOERROR ||
        waveOutWrite(v->device, &v->header, sizeof(v->header)) != MMSYSERR_NOERROR) {
        waveOutReset(v->device);
        if (v->header.dwFlags & WHDR_PREPARED)
            waveOutUnprepareHeader(v->device, &v->header, sizeof(v->header));
        waveOutClose(v->device);
        v->device = NULL; v->pcm = NULL; v->active = 0; free(pcm); return -1;
    }
    attenuation = distance < 0 ? 255 : (distance > 255 ? 0 : 255 - distance);
    if (attenuation > 255) attenuation = 255;
    if (pan < -128) pan = -128;
    if (pan > 127) pan = 127;
    v->left = attenuation * (pan > 0 ? 127 - pan : 127) / 127;
    v->right = attenuation * (pan < 0 ? 127 + pan : 127) / 127;
    waveOutSetVolume(v->device, ld_wave_volume(v->left, v->right));
    return index + 1;
}

static ld_voice *voice_for(int handle)
{
    if (handle <= 0 || handle > voice_count) return NULL;
    return &voices[handle - 1];
}

int FX_SetupCard(int card, void *device)
{
    int32_t *caps = (int32_t *)device;
    (void)card;
    if (caps) { caps[0] = 16; caps[1] = 16; caps[2] = 2; }
    return 0;
}

int FX_Init(int card, int count, int channels, int bits, unsigned rate)
{
    (void)card; (void)channels; (void)bits; (void)rate;
    voice_count = count < 1 ? 1 : (count > 16 ? 16 : count);
    audio_error = 0;
    voice_initialized = 1;
    return 0;
}

int FX_Shutdown(void)
{
    int i;
    for (i = 0; i < voice_count; ++i) {
        if (FX_StopSound(i + 1) != MMSYSERR_NOERROR) return MMSYSERR_ERROR;
        memset(&voices[i], 0, sizeof(voices[i]));
    }
    voice_initialized = 0;
    return 0;
}

char *FX_ErrorString(int error) { (void)error; return "Windows wave output error"; }
int FX_SetCallBack(void (*function)(unsigned long)) { voice_callback = function; return 0; }
void FX_SetVolume(int volume)
{
    int i;
    voice_volume = volume < 0 ? 0 : (volume > 255 ? 255 : volume);
    for (i = 0; i < voice_count; ++i) if (voices[i].active && voices[i].device)
        waveOutSetVolume(voices[i].device, ld_wave_volume(voices[i].left, voices[i].right));
}
int FX_PlayVOC3D(char *data, int pitch, int angle, int distance, int priority, unsigned long callback)
{
    int i;
    ld_audio_poll();
    (void)pitch;
    if (ld_headless || !voice_initialized) return -1;
    for (i = 0; i < voice_count; ++i) if (!voices[i].active)
        return voc_start_voice(i, data, angle, distance, priority, callback);
    return voc_start_voice(0, data, angle, distance, priority, callback);
}
int FX_Pan3D(int handle, int angle, int distance)
{
    ld_audio_poll();
    ld_voice *v = voice_for(handle);
    int pan = angle - 64, attenuation;
    if (!v || !v->active || !v->device) return -1;
    attenuation = distance < 0 ? 255 : (distance > 255 ? 0 : 255 - distance);
    if (pan < -128) pan = -128;
    if (pan > 127) pan = 127;
    v->left = attenuation * (pan > 0 ? 127 - pan : 127) / 127;
    v->right = attenuation * (pan < 0 ? 127 + pan : 127) / 127;
    return waveOutSetVolume(v->device, ld_wave_volume(v->left, v->right));
}
int FX_StopSound(int handle)
{
    ld_voice *v = voice_for(handle);
    if (!v) return 0;
    return ld_voice_release(v, 1);
}
void FX_StopAllSounds(void) { int i; for (i = 0; i < voice_count; ++i) FX_StopSound(i + 1); }
int FX_SoundActive(int handle)
{
    ld_voice *v;
    ld_audio_poll();
    v = voice_for(handle);
    return v && v->active;
}
int FX_VoiceAvailable(int priority)
{
    int i;
    (void)priority;
    ld_audio_poll();
    for (i = 0; i < voice_count; ++i) if (!voices[i].active) return 1;
    return 0;
}

/* MIDI parser: reads Standard MIDI files, joins format-1 tracks by tick, and
 * submits tempo and short-message events through WinMM midiStreamOut. */
typedef struct midi_event { unsigned long tick, event, sequence; } midi_event;
static int midi_event_compare(const void *a, const void *b)
{
    const midi_event *x=(const midi_event *)a, *y=(const midi_event *)b;
    if (x->tick != y->tick) return x->tick < y->tick ? -1 : 1;
    if ((x->event & 0x01000000u) != (y->event & 0x01000000u))
        return (x->event & 0x01000000u) ? -1 : 1;
    return x->sequence < y->sequence ? -1 : x->sequence > y->sequence ? 1 : 0;
}
static unsigned long vlq(const unsigned char *p, unsigned long end, unsigned long *offset)
{
    unsigned long value=0; unsigned char c;
    do { if (*offset >= end) return value; c=p[(*offset)++]; value=(value<<7)|(c&127); } while(c&128);
    return value;
}
static void CALLBACK midi_stream_callback(HMIDIOUT stream, UINT message, DWORD_PTR instance,
                                          DWORD_PTR param1, DWORD_PTR param2)
{
    (void)stream; (void)instance; (void)param1; (void)param2;
    if (message == MOM_DONE &&
        InterlockedIncrement(&midi_headers_done) >= InterlockedCompareExchange(&midi_headers_queued, 0, 0) &&
        midi_looping) {
        InterlockedExchange(&midi_headers_done, 0);
        InterlockedExchange(&midi_headers_queued, 0);
        InterlockedExchange(&midi_restart_pending, 1);
    }
}
void ld_audio_poll(void)
{
    int i;
    for (i = 0; i < voice_count; ++i) {
        ld_voice *v = &voices[i];
        if (InterlockedCompareExchange(&v->completion_pending, 0, 0)) {
            unsigned long callback_value = v->callback_value;
            if (ld_voice_release(v, 0) != MMSYSERR_NOERROR) continue;
            if (voice_callback) voice_callback(callback_value);
        }
    }
    if (InterlockedExchange(&midi_restart_pending, 0) && midi_looping && midi_stream) {
        unsigned int h;
        InterlockedExchange(&midi_headers_done, 0);
        InterlockedExchange(&midi_headers_queued, midi_header_count);
        for (h = 0; h < midi_header_count; ++h)
            if (midiStreamOut(midi_stream, &midi_headers[h], sizeof(midi_headers[h])) != MMSYSERR_NOERROR) {
                InterlockedExchange(&midi_headers_queued, h);
                midi_error = (int)MMSYSERR_ERROR;
                return;
            }
        midi_error = (int)midiStreamRestart(midi_stream);
        if (midi_error != MMSYSERR_NOERROR) return;
    }
}
static int midi_collect(const unsigned char *data, unsigned long length, midi_event **out, int *out_count, unsigned short *division)
{
    unsigned long p; int tracks, ti, count=0, cap=256; midi_event *ev;
    if (length<14 || memcmp(data,"MThd",4) || rd32be(data+4)<6) return -1;
    if (rd32be(data+4) > length - 8) return -1;
    tracks=rd16be(data+10); *division=rd16be(data+12); p = 8 + rd32be(data+4);
    if (!tracks || !*division || (*division&0x8000)) return -1;
    ev=(midi_event *)malloc((size_t)cap*sizeof(*ev)); if(!ev) return -1;
    for(ti=0;ti<tracks;ti++) {
        unsigned long n, end, tick=0; unsigned char running=0;
        if(p+8>length || memcmp(data+p,"MTrk",4)) break;
        n=rd32be(data+p+4); p+=8; end=p+n; if(end>length) {free(ev);return -1;}
        while(p<end) {
            unsigned long delta=vlq(data,end,&p); unsigned char status;
            tick+=delta; if(p>=end) break;
            status=data[p++]; if(status<0x80) { if(!running) break; p--; status=running; }
            else if(status<0xF0) running=status;
            if(status==0xFF) {
                unsigned char meta; unsigned long ml;
                if(p>=end) break;
                meta=data[p++]; ml=vlq(data,end,&p);
                if(p+ml>end) break;
                if(meta==0x51 && ml==3) {
                    unsigned long tempo=((unsigned long)data[p]<<16)|((unsigned long)data[p+1]<<8)|data[p+2];
                    if(count==cap) {cap*=2;ev=(midi_event *)realloc(ev,(size_t)cap*sizeof(*ev));if(!ev)return -1;}
                    ev[count].tick=tick;ev[count].event=0x01000000u | (tempo&0xffffffu);ev[count].sequence=count;count++;
                }
                p+=ml; if(meta==0x2F) break; continue;
            }
            if(status==0xF0 || status==0xF7) { unsigned long sl=vlq(data,end,&p); p+=sl; continue; }
            { unsigned char d1,d2=0; unsigned long packed;
              if(p>=end) break;
              d1=data[p++]; if((status&0xe0)!=0xc0) {if(p>=end)break;d2=data[p++];}
              packed=(unsigned long)status|((unsigned long)d1<<8)|((unsigned long)d2<<16);
              if(count==cap) {cap*=2;ev=(midi_event *)realloc(ev,(size_t)cap*sizeof(*ev));if(!ev)return -1;}
              ev[count].tick=tick;ev[count].event=packed;ev[count].sequence=count;count++;
            }
        }
        p=end;
    }
    qsort(ev,(size_t)count,sizeof(*ev),midi_event_compare);
    *out=ev;*out_count=count;return count?0:-1;
}
int MUSIC_Init(int card, int address)
{
    UINT device=0; MMRESULT r; (void)card;(void)address;
    if (ld_headless) return 0;
    r=midiStreamOpen(&midi_stream,&device,1,(DWORD_PTR)midi_stream_callback,0,CALLBACK_FUNCTION);
    midi_initialized=(r==MMSYSERR_NOERROR); midi_error=(int)r;
    return midi_initialized?0:-1;
}
int MUSIC_StopSong(void);
int MUSIC_Shutdown(void)
{
    int status = MUSIC_StopSong();
    if (midi_bios_chain_active) {
        ld_timer_set_bios_chain(0);
        midi_bios_chain_active = 0;
    }
    if (status != 0) return MMSYSERR_ERROR;
    if (midi_stream) { midiStreamClose(midi_stream); midi_stream=NULL; }
    midi_initialized=0;
    return 0;
}
char *MUSIC_ErrorString(int error) { (void)error; return "Windows MIDI stream error"; }
void MUSIC_SetVolume(int volume) { midi_volume=volume<0?0:(volume>255?255:volume); if(midi_stream)midiOutSetVolume((HMIDIOUT)midi_stream,(DWORD)(midi_volume*257u | (midi_volume*257u<<16))); }
void MUSIC_Pause(void) { if(midi_stream){midiStreamPause(midi_stream);midi_paused=1;} }
void MUSIC_Continue(void) { if(midi_stream){midiStreamRestart(midi_stream);midi_paused=0;} }
int MUSIC_StopSong(void)
{
    unsigned int h;
    LONG target, spins = 0;
    midi_looping = 0;
    InterlockedExchange(&midi_restart_pending, 0);
    if(midi_stream) {
        midiStreamStop(midi_stream);
        target = InterlockedCompareExchange(&midi_headers_queued, 0, 0);
        while (InterlockedCompareExchange(&midi_headers_done, 0, 0) < target && spins++ < 5000)
            Sleep(1);
        if (InterlockedCompareExchange(&midi_headers_done, 0, 0) < target) {
            midi_error = (int)MMSYSERR_ERROR;
            return -1;
        }
    }
    for (h = 0; midi_stream && h < midi_header_count; ++h)
        if (midi_headers[h].dwFlags & MHDR_PREPARED)
            midiOutUnprepareHeader((HMIDIOUT)midi_stream,&midi_headers[h],sizeof(midi_headers[h]));
    free(midi_headers);midi_headers=NULL;midi_header_count=0;
    free(midi_events);midi_events=NULL;
    InterlockedExchange(&midi_headers_done, 0);
    InterlockedExchange(&midi_headers_queued, 0);
    return 0;
}
static unsigned long midi_file_length(const unsigned char *song, unsigned long capacity)
{
    unsigned long p, header, n;
    unsigned short tracks, i;
    if (capacity < 14 || memcmp(song, "MThd", 4)) return 0;
    header = rd32be(song + 4);
    if (header < 6 || header > capacity - 8) return 0;
    tracks = rd16be(song + 10);
    p = 8 + header;
    for (i = 0; i < tracks; ++i) {
        if (p + 8 > capacity || memcmp(song + p, "MTrk", 4)) return 0;
        n = rd32be(song + p + 4);
        if (n > capacity - (p + 8)) return 0;
        p += 8 + n;
    }
    return p;
}
int MUSIC_PlaySong(unsigned char *song, int loopflag)
{
    midi_event *src=NULL; int n=0,i; unsigned short division; unsigned long previous=0; unsigned char *dst; unsigned long out_count, length, bytes;
    unsigned int h, offset;
    if(ld_headless)return 0;
    if(!midi_stream && MUSIC_Init(0,0)!=0)return -1;
    if (MUSIC_StopSong() != 0) return -1;
    length = midi_file_length(song, 40000);
    if (!length || midi_collect(song, length, &src, &n, &division) != 0) { midi_error = -1; return -1; }
    out_count=(unsigned long)n+1;
    bytes=out_count*3*sizeof(DWORD);
    midi_events=(unsigned char *)calloc(1, bytes); if(!midi_events){free(src);return -1;}
    dst=midi_events;
    for(i=0;i<n;i++) {
        DWORD me[3];
        me[0] = src[i].tick-previous; previous=src[i].tick;
        me[1] = 0;
        if(src[i].event&0x01000000u)
            me[2] = ((DWORD)MEVT_TEMPO << 24) | (src[i].event & 0xffffffu);
        else
            me[2] = src[i].event & 0xffffffu;
        memcpy(dst+(i*sizeof(me)),me,sizeof(me));
    }
    { DWORD end_event[3] = {0, 0, (DWORD)MEVT_NOP << 24};
      memcpy(dst+n*3*sizeof(DWORD),end_event,sizeof(end_event)); }
    free(src);midi_looping=loopflag;
    /* Keep each buffer within the legacy WinMM driver's small buffer limit;
       4092 is the largest 4 KiB-minus-4 chunk divisible by the 12-byte event. */
    midi_header_count=(unsigned int)((bytes + 4091) / 4092);
    midi_headers=(MIDIHDR *)calloc(midi_header_count,sizeof(*midi_headers));
    if(!midi_headers) { MUSIC_StopSong(); return -1; }
    offset=0;
    for(h=0;h<midi_header_count;h++) {
        unsigned long chunk=bytes-offset;
        if(chunk>4092) chunk=4092;
        midi_headers[h].lpData=(LPSTR)(midi_events+offset);
        midi_headers[h].dwBufferLength=chunk;
        midi_headers[h].dwBytesRecorded=chunk;
        midi_error=(int)midiOutPrepareHeader((HMIDIOUT)midi_stream,&midi_headers[h],sizeof(midi_headers[h]));
        if(midi_error!=MMSYSERR_NOERROR) { MUSIC_StopSong(); return -1; }
        offset+=chunk;
    }
    { MIDIPROPTIMEDIV div; div.cbStruct = sizeof(div); div.dwTimeDiv = division;
      midi_error = (int)midiStreamProperty(midi_stream,(LPBYTE)&div,MIDIPROP_SET|MIDIPROP_TIMEDIV);
      if(midi_error!=MMSYSERR_NOERROR) { MUSIC_StopSong(); return -1; } }
    InterlockedExchange(&midi_headers_done,0);
    InterlockedExchange(&midi_headers_queued,midi_header_count);
    for(h=0;h<midi_header_count;h++) {
        midi_error=(int)midiStreamOut(midi_stream,&midi_headers[h],sizeof(midi_headers[h]));
        if(midi_error!=MMSYSERR_NOERROR) { InterlockedExchange(&midi_headers_queued,h); MUSIC_StopSong(); return -1; }
    }
    midi_error=(int)midiStreamRestart(midi_stream);
    if(midi_error!=MMSYSERR_NOERROR) { MUSIC_StopSong(); return -1; }
    midi_paused=0;
    if (!midi_bios_chain_active) {
        ld_timer_set_bios_chain(1);
        midi_bios_chain_active=1;
    }
    return 0;
}
