#ifndef LAMEDUKE_LD_VALIDATION_H
#define LAMEDUKE_LD_VALIDATION_H

#include <stddef.h>
#include <stdint.h>

/* Open sparse simulation snapshots after game initialization. NULL disables
 * an output. The provenance companion requires a raw LDV0001 output. */
int ldv_open(const char *raw_path, const char *canonical_path, const char *provenance_path,
             const char *demo_path);
/* cursor is the zero-based input ordinal. input8 is syncvel, syncsvel,
 * syncangvel, synctics, then little-endian syncbits[0] with demo mask bits
 * 0x00180000 cleared, matching the DOS EXEV recorder. Call after one original
 * simulation update and its historically ordered render side effects. */
int ldv_step(uint32_t cursor, const uint8_t input8[8]);
int ldv_close(void);

enum { LDV_RENDER_REPLAY = 1, LDV_RENDER_PURITY = 2, LDV_RENDER_VISIBILITY = 4 };
int ldv_render_proof_open(unsigned modes);
int ldv_render_proof_frame(void (*render)(void), uint32_t cursor);
void ldv_render_proof_close(void);

#endif
