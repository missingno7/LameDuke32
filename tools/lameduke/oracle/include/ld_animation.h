#ifndef LAMEDUKE_LD_ANIMATION_H
#define LAMEDUKE_LD_ANIMATION_H
#include "ld_world_ref.h"
enum { LD_ANIMATION_CAPACITY=512 };
#ifdef __cplusplus
extern "C" {
#endif
extern int32_t animatecnt, animategoal[LD_ANIMATION_CAPACITY], animatevel[LD_ANIMATION_CAPACITY];
extern int16_t animatesect[LD_ANIMATION_CAPACITY];
void doanimations(int32_t tics);
int32_t getanimationgoal(ld_world_ref target);
int32_t setanimation(int16_t sector, ld_world_ref target, int32_t goal, int32_t velocity);
ld_world_ref ld_animation_target(unsigned index);
int ld_animation_validate(unsigned *bad_slot);
/* Original LDV0001 observable pointer words, including inactive slots. */
int ld_animation_legacy_words(uint32_t words[LD_ANIMATION_CAPACITY], unsigned *bad_slot);
#ifdef __cplusplus
}
#endif
#endif
