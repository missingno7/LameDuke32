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

#include "ld_host.h"

/* Unreachable DOS startup/editor paths belong to the historical ABI, never
 * the native host interface (these names also collide with x64 intrinsics). */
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
