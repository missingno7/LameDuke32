#ifndef LAMEDUKE_LD_VALIDATION_H
#define LAMEDUKE_LD_VALIDATION_H

#include <stddef.h>
#include <stdint.h>

/* Sparse, lossless simulation snapshots. Register every state extent after game
 * initialization and before ldv_open. An extent's address must stay stable. */
int ldv_register_extent(const char *name, const void *address, uint32_t size);
/* Register bytes at their actual process address but write the declared
 * 32-bit observation address into LDV0001. */
int ldv_register_extent_at(const char *name, const void *address, uint32_t size,
                           uintptr_t observation_address);
int ldv_register_game_state(void);
int ldv_open(const char *output_path, const char *demo_path);
/* cursor is the zero-based input ordinal. input8 is syncvel, syncsvel,
 * syncangvel, synctics, then little-endian syncbits[0] with demo mask bits
 * 0x00180000 cleared, matching the DOS EXEV recorder. Call after one original
 * simulation update and its historically ordered render side effects. */
int ldv_step(uint32_t cursor, const uint8_t input8[8]);
int ldv_close(void);
uint32_t ldv_demo_count(void);

#endif
