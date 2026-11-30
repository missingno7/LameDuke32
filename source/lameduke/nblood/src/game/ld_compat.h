#ifndef LD_COMPAT_H
#define LD_COMPAT_H

/* Call-site helpers for confirmed original compiler/layout behavior. */
int32_t ld_legacy_sprite_angle(short index);
int32_t ld_legacy_checkhitceiling(short sect);
uwallptr_t ld_legacy_wall(short index);
sectortype *ld_legacy_sector(short index);

#endif
