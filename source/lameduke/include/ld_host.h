#ifndef LD_HOST_H
#define LD_HOST_H
/* Native C boundary only: no DOS ABI, compiler or libc-name macros. */
#include <stdint.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif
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

#ifdef __cplusplus
}
#endif
#endif
