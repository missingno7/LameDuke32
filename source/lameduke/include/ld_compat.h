#ifndef LD_COMPAT_H
#define LD_COMPAT_H

/* Call-site helpers for confirmed original compiler/layout behavior. */
long ld_legacy_sprite_angle(short index);
long ld_legacy_checkhitceiling(short sect);
struct walltype *ld_legacy_wall(short index);
struct sectortype *ld_legacy_sector(short index);
short ld_legacy_sector_head(short index);
void ld_legacy_set_sector_head(short index, short value);

#endif
