#include "game_engine.h"
#include "clip.h"

namespace lameduke
{
extern struct user_defs ud;
extern int32_t lockclock;
extern short numplayers;
extern struct fx_device fx_device;

volatile unsigned char keystatus[256];
unsigned char keys[17], option[6], visibility = 13;
char spritepal[LD_MAXSPRITES], gotpic[LD_VIEW_TILE_BYTES];
int32_t totalclock, totalclocklock, randomseed, qsetmode = LD_LINEAR_MODE;
int16_t pskyoff[256], pskybits, moustat, numextras, numpalookups;
extratype extra[MAXEXTRAS];
int ld_sound_enabled;

namespace
{
constexpr int kDetachedSector = LD_MAXSECTORS;
int16_t radarAngles[320];
int32_t squareRoots[2048];
int16_t sectorHeights[LD_MAXSECTORS][2];
int16_t wallLinks[LD_MAXWALLS][2];
uint8_t sectorHeightFlags[LD_MAXSECTORS];
uint8_t legacySectorTail[LD_V5_SECTOR_BYTES];
walltype missingWall;
sectortype missingSector;
}

int prepareHeadlessReplayAssets()
{
    int fd = ld_open("TABLES.DAT", O_RDONLY | O_BINARY);
    if (fd < 0)
        return 0;
    uint8_t angles[sizeof radarAngles];
    bool valid = lseek(fd, 8192, SEEK_SET) == 8192 && read(fd, angles, sizeof angles) == sizeof angles;
    close(fd);
    if (!valid)
        return 0;
    for (unsigned i = 0; i < ARRAY_SIZE(radarAngles); ++i)
        radarAngles[i] = static_cast<int16_t>(ld_v5_read_u16(angles + 2*i));

    for (unsigned i = 0; i < ARRAY_SIZE(squareRoots); ++i)
    {
        int32_t root = 128, previous;
        do
        {
            previous = root;
            root = (root + (i << 20) / root) >> 1;
        } while (abs(previous - root) > 1);
        squareRoots[i] = root;
    }

    fd = ld_open("SETUP.DAT", O_RDONLY | O_BINARY);
    if (fd >= 0)
    {
        if (read(fd, option, sizeof option) != sizeof option || read(fd, keys, sizeof keys) != sizeof keys)
            valid = false;
        close(fd);
    }
    return valid;
}

int32_t ld_getangle(int32_t x, int32_t y)
{
    if ((x | y) == 0) return 0;
    if (x == 0) return 512 + ((y < 0) << 10);
    if (y == 0) return (x < 0) << 10;
    if (x == y) return 256 + ((x < 0) << 10);
    if (x == -y) return 768 + ((x > 0) << 10);
    if (klabs(x) > klabs(y))
        return (radarAngles[160 + int64_t(y)*160/x] + ((x < 0) << 10)) & 2047;
    return (radarAngles[160 - int64_t(x)*160/y] + 512 + ((y < 0) << 10)) & 2047;
}

int32_t ld_ksqrt(int32_t num)
{
    uint32_t value = num < 0 ? 0u - uint32_t(num) : uint32_t(num);
    if (!value) return 0;
    unsigned const bit = 31u - __builtin_clz(value);
    unsigned const shift = bit < 11 ? 0 : ((bit - 9u) & ~1u);
    return (uint32_t(squareRoots[value >> shift]) << (shift >> 1)) >> 10;
}

int32_t krand()
{
    return randomseed = (randomseed * 21 + 1) & 65535;
}

int32_t klabs(int32_t value) { return value < 0 ? -value : value; }
int32_t ksgn(int32_t value) { return (value > 0) - (value < 0); }

int32_t ld_insertsprite(int16_t sect, int16_t stat)
{
    if (headspritestat[MAXSTATUS] >= LD_MAXSPRITES || stat < 0 || stat >= LD_MAXSTATUS)
        return -1;
    return ::insertsprite(sect == -1 ? kDetachedSector : sect, stat);
}
int32_t ld_deletesprite(int16_t i) { return ::deletesprite(i); }
int32_t ld_changespritestat(int16_t i, int16_t stat)
{
    return sprite[i].statnum != stat ? ::changespritestat(i, stat) : -1;
}
int32_t ld_changespritesect(int16_t i, int16_t sect)
{
    return sprite[i].sectnum != sect ? ::changespritesect(i, sect) : -1;
}
void ld_updatesector(int32_t x, int32_t y, int16_t *sect) { ::updatesector(x, y, sect); }
int32_t setsprite(int16_t i, int32_t x, int32_t y, int32_t z)
{
    sprite[i].x = x;
    sprite[i].y = y;
    sprite[i].z = z;
    int16_t sect = sprite[i].sectnum;
    ld_updatesector(x, y, &sect);
    if (sect < 0)
        return -1;
    if (sect != sprite[i].sectnum)
        ld_changespritesect(i, sect);
    return 0;
}

static uint32_t clipMask(int type) { return (1u << 16) | (type == 1 ? 64u : 1u); }

int32_t clipmove(int32_t *x, int32_t *y, int32_t *z, int16_t *sect, int32_t dx, int32_t dy,
                 int32_t radius, int32_t ceil, int32_t floor, int32_t type)
{
    if (*sect == kDetachedSector)
        *sect = -1;
    return clipmove_old(x, y, z, sect, dx, dy, radius, ceil, floor, clipMask(type));
}
int32_t movesprite(int16_t i, int32_t dx, int32_t dy, int32_t dz, int32_t radius,
                   int32_t ceil, int32_t floor, int32_t type, int32_t tics)
{
    auto &spr = sprite[i];
    int16_t sect = spr.sectnum;
    int32_t x = spr.x, y = spr.y;
    int32_t z = spr.z - (tilesiz[spr.picnum].y * spr.yrepeat << 1);
    int16_t const hit = clipmove(&x, &y, &z, &sect, (dx*tics) << 11, (dy*tics) << 11,
                                radius, ceil, floor, type);
    spr.x = x; spr.y = y;
    if (sect >= 0 && sect != spr.sectnum)
        ld_changespritesect(i, sect);
    z = spr.z + ((dz*tics) >> 3);
    auto const *bounds = ld_legacy_sector(sect);
    if (z > bounds->ceilingz && z <= bounds->floorz)
        spr.z = z;
    else if (!hit)
        return 16384 + sect;
    return hit;
}

void hitscan(int32_t x, int32_t y, int32_t z, int16_t sect, int32_t dx, int32_t dy, int32_t dz,
             int16_t *hitsect, int16_t *hitwall, int16_t *hitsprite, int32_t *hitx, int32_t *hity, int32_t *hitz)
{
    vec3_t const from = {x, y, z};
    hitdata_t hit = {};
    hit.sect = hit.wall = hit.sprite = -1;
    if ((unsigned)sect < (unsigned)numsectors)
        ::hitscan(&from, sect, dx, dy, dz, &hit, clipMask(1));
    *hitsect = hit.sect;
    *hitwall = hit.wall;
    *hitsprite = hit.sprite;
    *hitx = hit.sect < 0 ? x : hit.x;
    *hity = hit.sect < 0 ? y : hit.y;
    *hitz = hit.sect < 0 ? z : hit.z;
}

void getzrange(int32_t x, int32_t y, int32_t z, int16_t sect, int32_t *cz, int32_t *ch,
               int32_t *fz, int32_t *fh, int32_t distance, int32_t type)
{
    if ((unsigned)sect >= (unsigned)numsectors)
    {
        *cz = *fz = 0;
        *ch = *fh = 16383;
        return;
    }
    getzrange_old(x, y, z, sect, cz, ch, fz, fh, distance, clipMask(type));
}

int32_t ld_cansee(int32_t x, int32_t y, int32_t z, int16_t sect, int32_t ex, int32_t ey, int32_t ez, int16_t end)
{
    if (x == ex && y == ey)
        return 1;
    if ((unsigned)sect >= (unsigned)numsectors || (unsigned)end >= (unsigned)numsectors)
        return (unsigned)sect >= (unsigned)numsectors && (unsigned)end >= (unsigned)numsectors;
    return ::cansee(x, y, z, sect, ex, ey, ez, end, 0);
}

void neartag(int32_t x, int32_t y, int32_t z, int16_t sect, int16_t ang, int16_t *ss,
             int16_t *ww, int16_t *sp, int32_t *distance, int32_t range)
{
    ::neartag(x, y, z, sect, ang, ss, ww, sp, distance, range, 3, nullptr);
}

int32_t ld_nextsectorneighborz(int16_t sect, int32_t z, int16_t plane, int16_t direction)
{
    return ::nextsectorneighborz(sect, z, plane, direction);
}
void ld_rotatepoint(int32_t px, int32_t py, int32_t x, int32_t y, int16_t angle, int32_t *ox, int32_t *oy)
{
    vec2_t point;
    ::rotatepoint({px, py}, {x, y}, angle, &point);
    *ox = point.x; *oy = point.y;
}
void ld_dragpoint(int16_t i, int32_t x, int32_t y) { ::dragpoint(i, x, y, 0); }
int32_t clipinsidebox(int32_t x, int32_t y, int16_t i, int32_t distance)
{
    return ::clipinsidebox({x, y}, i, distance) != 0;
}

int32_t ld_legacy_sprite_angle(short i) { return i == -1 ? extra[MAXEXTRAS-2].tag[0] : sprite[i].ang; }
walltype *ld_legacy_wall(short i)
{
    if (i != -1)
        return &wall[i];
    missingWall.x = legacyWallTailRead(LD_WORLD_X);
    missingWall.y = legacyWallTailRead(LD_WORLD_Y);
    return &missingWall;
}
sectortype *ld_legacy_sector(short i)
{
    return (unsigned)i >= (unsigned)numsectors ? &missingSector : &sector[i];
}
int32_t ld_legacy_checkhitceiling(short sect)
{
    if (checkhitceiling(sect))
        return 1;
    uint32_t word = uint32_t(sect) * LD_V5_SECTOR_BYTES;
    if (sector[sect].hitag)
        word = (word & 0xffff0000u) | uint16_t(sector[sect].ceilingpicnum);
    return int32_t(word & 0xffffff00u);
}

int32_t legacyWallTailRead(uint32_t field)
{
    return ld_v5_read_i32(legacySectorTail + (field == LD_WORLD_X ? 2 : 6));
}
void legacyWallTailWrite(uint32_t field, int32_t value)
{
    ld_v5_write_i32(legacySectorTail + (field == LD_WORLD_X ? 2 : 6), value);
}

static bool readV5Sidecars(const char *name)
{
    auto const file = kopen4load(name, 0);
    if (file == buildvfs_kfd_invalid)
        return false;
    bool ok = [&] {
        uint8_t header[22], wire[LD_V5_SPRITE_BYTES], count[2];
        if (kread_and_test(file, header, sizeof header) || ld_v5_read_i32(header) != 5 ||
            ld_v5_read_u16(header + 20) != numsectors)
            return false;
        for (int i = 0; i < numsectors; ++i)
        {
            if (kread_and_test(file, wire, LD_V5_SECTOR_BYTES))
                return false;
            v5_sectortype record;
            ld_v5_decode_sector(&record, wire);
            sectorHeights[i][0] = record.ceilingheinum;
            sectorHeights[i][1] = record.floorheinum;
            sectorHeightFlags[i] = (record.ceilingstat & 2) | ((record.floorstat & 2) << 1);
            // V5 surface bit 1 selects a height texture. Queries use base Z.
            sector[i].ceilingstat &= ~2u;
            sector[i].floorstat &= ~2u;
            sector[i].ceilingheinum = sector[i].floorheinum = 0;
        }
        if (kread_and_test(file, count, sizeof count) || ld_v5_read_u16(count) != numwalls)
            return false;
        for (int i = 0; i < numwalls; ++i)
        {
            if (kread_and_test(file, wire, LD_V5_WALL_BYTES))
                return false;
            v5_walltype record;
            ld_v5_decode_wall(&record, wire);
            wallLinks[i][0] = record.nextsector2;
            wallLinks[i][1] = record.nextwall2;
        }
        if (kread_and_test(file, count, sizeof count))
            return false;
        unsigned const spritesOnDisk = ld_v5_read_u16(count);
        if (spritesOnDisk > LD_MAXSPRITES || spritesOnDisk != (unsigned)Numsprites)
            return false;
        klseek(file, spritesOnDisk * LD_V5_SPRITE_BYTES, SEEK_CUR);
        if (kread_and_test(file, count, sizeof count) || ld_v5_read_u16(count) > MAXEXTRAS)
            return false;
        numextras = ld_v5_read_u16(count);
        for (int i = 0; i < numextras; ++i)
        {
            if (kread_and_test(file, wire, LD_V5_EXTRA_BYTES))
                return false;
            ld_v5_decode_extra(&extra[i], wire);
        }
        return true;
    }();
    kclose(file);
    return ok;
}

int loadboard(const char *name, int32_t *x, int32_t *y, int32_t *z, int16_t *ang, int16_t *sect)
{
    vec3_t pos{};
    int const result = engineLoadBoardV5V6(name, 0, &pos, ang, sect);
    if (result != 0 || numsectors > LD_MAXSECTORS || numwalls > LD_MAXWALLS || !readV5Sidecars(name))
        return -1;
#ifdef YAX_ENABLE
    // The v5/v6 loader does not initialize TROR links. Moving sectors call
    // shared dragpoint(), which follows those links even on flat boards.
    yax_update(1);
#endif
    *x = pos.x; *y = pos.y; *z = pos.z;
    return 0;
}

void encodeWorld(uint8_t *sprites, uint8_t *sectors, uint8_t *walls, int16_t *sectorHeads,
                 int16_t *statusHeads, int16_t *sectorPrev, int16_t *sectorNext)
{
    for (int i = 0; i < LD_MAXSECTORS; ++i)
    {
        v5_sectortype record{};
        if (i < numsectors)
        {
#define FIELD(type, name) record.name = sector[i].name;
            LD_V5_SECTOR_FIELDS(FIELD)
#undef FIELD
            record.ceilingheinum = sectorHeights[i][0];
            record.floorheinum = sectorHeights[i][1];
            record.ceilingstat |= sectorHeightFlags[i] & 2;
            record.floorstat |= (sectorHeightFlags[i] >> 1) & 2;
        }
        ld_v5_encode_sector(sectors + i*LD_V5_SECTOR_BYTES, &record);
    }
    if (numsectors < LD_MAXSECTORS)
        memcpy(sectors + (LD_MAXSECTORS-1)*LD_V5_SECTOR_BYTES, legacySectorTail, sizeof legacySectorTail);
    for (int i = 0; i < LD_MAXWALLS; ++i)
    {
        v5_walltype record{};
        if (i < numwalls)
        {
            auto const &w = wall[i];
            record = {w.x, w.y, w.point2, w.picnum, w.overpicnum, w.shade, int16_t(w.cstat),
                      w.xrepeat, w.yrepeat, w.xpanning, w.ypanning, w.nextsector, w.nextwall,
                      wallLinks[i][0], wallLinks[i][1], w.lotag, w.hitag, w.extra};
        }
        ld_v5_encode_wall(walls + i*LD_V5_WALL_BYTES, &record);
    }
    memcpy(sectorHeads, headspritesect, LD_MAXSECTORS*sizeof(*sectorHeads));
    memcpy(statusHeads, headspritestat, LD_MAXSTATUS*sizeof(*statusHeads));
    int16_t const firstFree = headspritestat[MAXSTATUS];
    sectorHeads[LD_MAXSECTORS] = statusHeads[LD_MAXSTATUS] = firstFree < LD_MAXSPRITES ? firstFree : -1;
    for (int i = 0; i < LD_MAXSPRITES; ++i)
    {
        v5_spritetype record{};
#define FIELD(type, name) record.name = sprite[i].name;
        LD_V5_SPRITE_FIELDS(FIELD)
#undef FIELD
        bool const free = sprite[i].statnum == MAXSTATUS;
        if (free)
        {
            record.sectnum = LD_MAXSECTORS;
            record.statnum = LD_MAXSTATUS;
        }
        else if (record.sectnum == kDetachedSector)
            record.sectnum = -1;
        ld_v5_encode_sprite(sprites + i*LD_V5_SPRITE_BYTES, &record);
        sectorPrev[i] = free ? prevspritestat[i] : prevspritesect[i];
        sectorNext[i] = free ? nextspritestat[i] : nextspritesect[i];
        if (sectorNext[i] >= LD_MAXSPRITES)
            sectorNext[i] = -1;
    }
}

void fill_dwords(void *dest, uint32_t value, uint32_t count)
{
    auto *bytes = static_cast<uint8_t *>(dest);
    for (uint32_t i = 0; i < count; ++i)
        memcpy(bytes + i*4, &value, sizeof value);
}
void clearbuf(intptr_t dest, int32_t count, int32_t value) { fill_dwords(reinterpret_cast<void *>(dest), value, count); }
void clearbufbyte(intptr_t dest, int32_t count, int32_t value) { memset(reinterpret_cast<void *>(dest), value, count); }
void copybufbyte(intptr_t source, intptr_t dest, int32_t count)
{
    memmove(reinterpret_cast<void *>(dest), reinterpret_cast<const void *>(source), count);
}
void copybuf(intptr_t source, intptr_t dest, int32_t count) { copybufbyte(source, dest, count*4); }

void ld_fatal(const char *message) { fprintf(stderr, "%s\n", message); exit(3); }
void ld_pump_events() {}
int ld_quit_requested() { return 0; }
void ld_timer_start() {}
void ld_timer_stop() {}
void ld_timer_tick() { timerhandler(); }
void ld_timer_set_bios_chain(int) {}
void getmousevalues(short *x, short *y, short *buttons) { *x = *y = *buttons = 0; }
int ld_getch() { return 0; }
int ld_kbhit() { return 0; }

void loadtile(int32_t tile) { if ((unsigned)tile < LD_MAXTILES) tileLoad(tile); }
void setbrightness(char) {}
void initengine() { option[0] = 1; }
void uninitengine() {}
void loadpics(const char *) {}
void setgamemode() { qsetmode = LD_LINEAR_MODE; }
void setvmode(int32_t) {}
void qsetmode640480() {}
void qsetmode640350() {}
void screencapture() {}

void precache()
{
    auto request = [](int16_t tile) {
        if ((unsigned)tile < LD_MAXTILES)
        {
            ld_render_mark_logical_art(tile);
            loadtile(tile);
        }
    };
    for (int i = 0; i < numsectors; ++i)
    {
        request(sector[i].ceilingpicnum);
        request(sector[i].floorpicnum);
    }
    for (int i = 0; i < numwalls; ++i)
        request(wall[i].picnum);
    for (int i = 0; i < LD_MAXSPRITES; ++i)
        if (sprite[i].statnum < LD_MAXSTATUS)
            request(sprite[i].picnum);
}
void makepalookup(int32_t index, char *remap, int8_t r, int8_t g, int8_t b)
{
    paletteMakeLookupTable(index, remap, r, g, b, 0);
}

void ld_audio_init(int)
{
    option[1] = 1;
    option[2] = 0;
    loadsounds();
}

int ld_fx_shutdown() { return 0; }
int ld_fx_device_active() { return 0; }
int ld_fx_set_callback(void (*)(uint32_t)) { return 0; }
void ld_fx_set_volume(int) {}
int ld_fx_play_voc_3d(char *, uint32_t, int, int, int, int, uint32_t) { return -1; }
int ld_fx_stop_sound(int) { return 0; }
void ld_fx_stop_all_sounds() {}
int ld_fx_pan_3d(int, int, int) { return 0; }
int ld_music_shutdown() { return 0; }
void ld_music_set_volume(int) {}
void ld_music_pause() {}
void ld_music_continue() {}
int ld_music_stop_song() { return 0; }
int ld_music_play_song(unsigned char *, uint32_t, int) { return -1; }
const char *ld_savegame_error() { return "Save games are unavailable in headless replay."; }
int ld_savegame_read(unsigned) { return 0; }
int ld_savegame_write(unsigned) { return 0; }
} // namespace lameduke
