#ifndef LD_RUNTIME_H
#define LD_RUNTIME_H

/* Application lifetime, independent of audio/video devices and game records. */
#ifdef __cplusplus
extern "C" {
#endif
void ld_runtime_init(void);
void ld_runtime_shutdown(void);
int ld_runtime_ready(void);
/* Native window belongs to the platform, not to the audio subsystem. */
void *ld_window_handle(void);
#ifdef __cplusplus
}
#endif
#endif
