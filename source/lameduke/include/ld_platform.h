#ifndef LD_PLATFORM_H
#define LD_PLATFORM_H
/* Native boundary for the December 1994 game, deliberately independent of
 * modern Build's incompatible world ABI. The first bootstrap is Win32/x86. */
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <fcntl.h>
#include <io.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <limits.h>
#include <direct.h>
#include "ld_audio_legacy.h"

typedef char ld_long_must_be_32[sizeof(long) == 4 ? 1 : -1];
typedef char ld_pointer_must_be_32[sizeof(void *) == 4 ? 1 : -1];
typedef char ld_short_must_be_16[sizeof(short) == 2 ? 1 : -1];
#define __interrupt
#define __far
#define far
#define near
#define _disable() ((void)0)
#define _enable() ((void)0)
#define FP_OFF(p) ((long)(intptr_t)(p))
#ifndef O_BINARY
#define O_BINARY _O_BINARY
#endif
#ifndef S_IREAD
#define S_IREAD _S_IREAD
#define S_IWRITE _S_IWRITE
#endif
#define filelength _filelength
#define chsize _chsize

extern int ld_headless;
extern uint32_t ld_libc_rand_state;
int ld_platform_init(const char *data, const char *userdir, int headless);
void ld_platform_shutdown(void);
int ld_video_init(void);
void ld_video_present(const unsigned char *pixels);
void ld_video_set_size(unsigned width, unsigned height);
void ld_video_present_size(const unsigned char *pixels, unsigned width, unsigned height);
void ld_video_palette16(const unsigned char *dac16);
void ld_video_palette(const unsigned char *dac);
unsigned char *ld_framebuffer(void);
void ld_pump_events(void);
int ld_quit_requested(void);
void ld_timer_start(void);
void ld_timer_start_live(void);
void ld_timer_stop(void);
void ld_timer_tick(void);
void ld_timer_set_bios_chain(int enabled);
double ld_timer_hz(void);
void ld_mouse_read(short *dx, short *dy, short *buttons);
int ld_mouse_available(void);
void ld_sleep(unsigned milliseconds);
void ld_fatal(const char *message);
int ld_save_screenshot(const char *path);
int ld_open(const char *path, int flags, ...);
FILE *ld_fopen(const char *path, const char *mode);
int ld_unlink(const char *path);
const char *ld_read_path(const char *path);
int ld_rand(void);
void ld_srand(unsigned seed);
int ld_getch(void);
int ld_kbhit(void);
void ld_set_map_alias(const char *path, const char *legacy_name);

/* Kept only for compiling unreachable legacy startup/editor paths. Native
 * engine/game implementations replace all hardware operations. */
unsigned outp(unsigned port, unsigned value);
unsigned inp(unsigned port);
void (*_dos_getvect(unsigned vector))(void);
void _dos_setvect(unsigned vector, void (*handler)(void));

#ifndef LD_PLATFORM_IMPLEMENTATION
#define open ld_open
#define fopen ld_fopen
#define unlink ld_unlink
#define rand ld_rand
#define srand ld_srand
#define getch ld_getch
#define kbhit ld_kbhit
#endif
#endif
