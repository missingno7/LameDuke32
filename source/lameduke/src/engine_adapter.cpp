#include "game_engine.h"
#include "buildv5.h"
#include "clip.h"

namespace lameduke
{
extern struct user_defs ud;
extern int32_t lockclock;
extern short numplayers;
extern player_struct ps[];
extern struct fx_device fx_device;

volatile unsigned char keystatus[256];
unsigned char keys[17], option[6], visibility = 13;
char spritepal[LD_MAXSPRITES], gotpic[LD_VIEW_TILE_BYTES];
int32_t totalclock, totalclocklock, qsetmode = LD_LINEAR_MODE;
int16_t moustat, numextras, numpalookups;
extratype extra[MAXEXTRAS];
int ld_sound_enabled;

namespace
{
constexpr int kHistoricalDetachedTail = 128;
bool detachedTailTouched;
int16_t detachedTailRealPrev;

int16_t sectorHeights[LD_MAXSECTORS][2];
int16_t wallLinks[LD_MAXWALLS][2];
uint8_t sectorHeightFlags[LD_MAXSECTORS];
uint8_t legacySectorTail[LD_V5_SECTOR_BYTES];
uwalltype missingWall;
sectortype missingSector;

void publishHeightmaps()
{
    if (enginecompatibilitymode != ENGINE_19941230)
        return;
    std::fill_n(sectorheightmaptile, MAXSECTORS, -1);
    for (int i = 0; i < numsectors; ++i)
        if ((sectorHeightFlags[i] & 4) && (unsigned)sectorHeights[i][1] < LD_MAXTILES)
            sectorheightmaptile[i] = sectorHeights[i][1];
}
}

bool readReplaySetup()
{
    int const fd = ld_open("SETUP.DAT", O_RDONLY | O_BINARY);
    if (fd < 0)
        return true;
    bool const valid = read(fd, option, sizeof option) == sizeof option &&
                       read(fd, keys, sizeof keys) == sizeof keys;
    close(fd);
    return valid;
}

int32_t setsprite(int16_t i, int32_t x, int32_t y, int32_t z)
{
    vec3_t const pos = {x, y, z};
    return ::setsprite(i, &pos);
}

int32_t clipmove(int32_t *x, int32_t *y, int32_t *z, int16_t *sect, int32_t dx, int32_t dy,
                 int32_t radius, int32_t ceil, int32_t floor, int32_t type)
{
    if (sect == &ps[0].cursectnum && ld_cheat_noclip())
    {
        int32_t const nextX = *x + (dx >> 14), nextY = *y + (dy >> 14);
        int16_t nextSector = *sect;
        updatesector(nextX, nextY, &nextSector);
        // The prototype requires the player to stay inside the board.
        if (nextSector >= 0)
        {
            *x = nextX;
            *y = nextY;
            *sect = nextSector;
        }
        return 0;
    }
    vec3_t pos = {*x, *y, *z};
    int32_t const hit = ::clipmove(&pos, sect, dx, dy, radius, ceil, floor, ClipType19941230(type));
    *x = pos.x; *y = pos.y;
    return hit;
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
        changespritesect(i, sect);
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
    hitdata_t hit;
    if (hitsect == hitsprite)
        hitscanAliased19941230(&from, sect, dx, dy, dz, &hit);
    else
        ::hitscan(&from, sect, dx, dy, dz, &hit, (1u << 16) | 64u);
    *hitsect = hit.sect;
    *hitwall = hit.wall;
    *hitsprite = hit.sprite;
    *hitx = hit.x;
    *hity = hit.y;
    *hitz = hit.z;
}

void getzrange(int32_t x, int32_t y, int32_t z, int16_t sect, int32_t *cz, int32_t *ch,
               int32_t *fz, int32_t *fh, int32_t distance, int32_t type)
{
    vec3_t const pos = {x, y, z};
    ::getzrange(&pos, sect, cz, ch, fz, fh, distance, ClipType19941230(type));
}

void neartag(int32_t x, int32_t y, int32_t z, int16_t sect, int16_t ang, int16_t *ss,
             int16_t *ww, int16_t *sp, int32_t *distance, int32_t range)
{
    ::neartag(x, y, z, sect, ang, ss, ww, sp, distance, range, 3, nullptr);
}

void ld_rotatepoint(int32_t px, int32_t py, int32_t x, int32_t y, int16_t angle, int32_t *ox, int32_t *oy)
{
    vec2_t point;
    ::rotatepoint({px, py}, {x, y}, angle, &point);
    *ox = point.x; *oy = point.y;
}
int32_t ld_legacy_sprite_angle(short i) { return i == -1 ? extra[MAXEXTRAS-2].tag[0] : sprite[i].ang; }
uwallptr_t ld_legacy_wall(short i)
{
    if (i != -1)
        return reinterpret_cast<uwallptr_t>(&wall[i]);

    // This alias lives in the canonical v5 sector tail. Keep its snapshot
    // outside the live wall tracker and retain the original point2 value.
    v5_walltype record;
    ld_v5_decode_wall(&record, legacySectorTail + LD_V5_SECTOR_BYTES - LD_V5_WALL_BYTES);
    missingWall.x = record.x;
    missingWall.y = record.y;
    missingWall.point2 = record.point2;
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

static bool readV5Sidecars(const char *name, bool renderOnly = false)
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
        if (renderOnly)
            return true;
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
    if (ok)
        publishHeightmaps();
    return ok;
}

static void installV4Sidecars(v5board_t const &board)
{
    for (int i = 0; i < numsectors; ++i)
    {
        auto const &s = board.sectors[i];
        sectorHeights[i][0] = s.ceilingheinum;
        sectorHeights[i][1] = s.floorheinum;
        sectorHeightFlags[i] = s.ceilingheightmap | (s.floorheightmap << 1);

        auto &sec = sector[i];
        if (sec.lotag == 6)
        {
            // Ken's v4 tag 6 checks the sector planes for the door state.
            // December's tag 20 represents that state with the high bit.
            sec.lotag = 20;
            if (sec.ceilingz != sec.floorz)
                sec.lotag |= 0x8000;
        }
    }
    for (int i = 0; i < numwalls; ++i)
    {
        wallLinks[i][0] = board.walls[i].nextsector;
        wallLinks[i][1] = board.walls[i].nextwall;
    }
    // The game uses v5 extras indices. V4's pointer words have no runtime
    // meaning and there is no extras block.
    for (int i = 0; i < Numsprites; ++i)
        sprite[i].extra = -1;
    numextras = 0;
}

int loadMapForView(const char *name, vec3_t *pos, int16_t *angle, int16_t *sect)
{
    int const result = engineLoadBoardV5V6(name, 0, pos, angle, sect);
    if (result < 0 || enginecompatibilitymode != ENGINE_19941230 || g_loadedMapVersion == 4)
        return result;
    std::fill_n(sectorheightmaptile, MAXSECTORS, -1);
    if (g_loadedMapVersion == 5 && (numsectors > LD_MAXSECTORS || !readV5Sidecars(name, true)))
        return -1;
    return result;
}

extern const char *userMapFile;

int loadboard(const char *name, int32_t *x, int32_t *y, int32_t *z, int16_t *ang, int16_t *sect)
{
    auto const previousSearchMode = pathsearchmode;
    bool const useUserMap = userMapFile && !Bstrcmp(name, "L1.MAP");
    if (useUserMap)
    {
        name = userMapFile;
        pathsearchmode = 1;
    }
    vec3_t pos{};
    v5board_t v4Board;
    int const result = engineLoadBoardV5V6(name, 0, &pos, ang, sect, &v4Board, true);
    bool const v4 = v4Board.loaded && v4Board.version == 4;
    bool const loaded = result == 0 && numsectors <= LD_MAXSECTORS && numwalls <= LD_MAXWALLS
                        && (v4 ? (unsigned)*sect < (unsigned)numsectors : readV5Sidecars(name));
    pathsearchmode = previousSearchMode;
    if (!loaded)
        return -1;
    if (v4)
        installV4Sidecars(v4Board);
    if (useUserMap)
        LOG_F(INFO, "Loaded user map %s", name);
#ifdef YAX_ENABLE
    // Without a sidecar, the v5 loader does not initialize TROR links. Moving sectors call
    // shared dragpoint(), which follows those links even on flat boards.
    if (!v4)
        yax_update(1);
#endif
    detachedTailTouched = false;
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
    sectorHeads[LD_MAXSECTORS] = headspritesect[MAXSECTORS];
    statusHeads[LD_MAXSTATUS] = headspritestat[MAXSTATUS];
    for (int i = 0; i < LD_MAXSPRITES; ++i)
    {
        v5_spritetype record{};
#define FIELD(type, name) record.name = sprite[i].name;
        LD_V5_SPRITE_FIELDS(FIELD)
#undef FIELD
        if (record.sectnum == MAXSECTORS)
            record.sectnum = LD_MAXSECTORS;
        if (record.statnum == MAXSTATUS)
            record.statnum = LD_MAXSTATUS;
        ld_v5_encode_sprite(sprites + i*LD_V5_SPRITE_BYTES, &record);
        sectorPrev[i] = prevspritesect[i];
        sectorNext[i] = nextspritesect[i];
        if (sectorNext[i] >= LD_MAXSPRITES)
            sectorNext[i] = -1;
    }

    // The native trace encodes the detached list as if its tail linked to
    // slot 128. Preserve the runtime's independent list and project only
    // the historical links in the canonical v5 view.
    int16_t tail = -1;
    for (int16_t i = headspritesect_19941230(-1); i >= 0; i = nextspritesect[i])
        tail = i;

    int16_t const realPrev = sectorPrev[kHistoricalDetachedTail];
    if (tail >= 0)
    {
        sectorNext[tail] = kHistoricalDetachedTail;
        detachedTailTouched = true;
    }
    else if (realPrev != detachedTailRealPrev)
        detachedTailTouched = false;
    if (detachedTailTouched)
        sectorPrev[kHistoricalDetachedTail] = tail;
    detachedTailRealPrev = realPrev;
}

void restoreV5Sidecars(const v5_sectortype *sectors, const v5_walltype *walls)
{
    // The shared list reset and allocation use Build's neutral clip distance.
    for (int i = 0; i < LD_MAXSPRITES; ++i)
        sprite[i].clipdist = 32;

    memset(sectorHeights, 0, sizeof(sectorHeights));
    memset(sectorHeightFlags, 0, sizeof(sectorHeightFlags));
    memset(wallLinks, 0, sizeof(wallLinks));
    for (int i = 0; i < numsectors; ++i)
    {
        auto const &record = sectors[i];
        sectorHeights[i][0] = record.ceilingheinum;
        sectorHeights[i][1] = record.floorheinum;
        sectorHeightFlags[i] = (record.ceilingstat & 2) | ((record.floorstat & 2) << 1);
    }
    for (int i = 0; i < numwalls; ++i)
    {
        wallLinks[i][0] = walls[i].nextsector2;
        wallLinks[i][1] = walls[i].nextwall2;
    }
    publishHeightmaps();
    if (numsectors < LD_MAXSECTORS)
        ld_v5_encode_sector(legacySectorTail, &sectors[LD_MAXSECTORS - 1]);
    else
        memset(legacySectorTail, 0, sizeof(legacySectorTail));
    detachedTailTouched = headspritesect_19941230(-1) >= 0;
    detachedTailRealPrev = prevspritesect[kHistoricalDetachedTail];
}

void fill_dwords(void *dest, uint32_t value, uint32_t count)
{
    auto *bytes = static_cast<uint8_t *>(dest);
    for (uint32_t i = 0; i < count; ++i)
        memcpy(bytes + i*4, &value, sizeof value);
}
void clearbufbyte(intptr_t dest, int32_t count, int32_t value) { memset(reinterpret_cast<void *>(dest), value, count); }
void copybufbyte(intptr_t source, intptr_t dest, int32_t count)
{
    memmove(reinterpret_cast<void *>(dest), reinterpret_cast<const void *>(source), count);
}
void ld_copybuf(intptr_t source, intptr_t dest, int32_t count) { copybufbyte(source, dest, count*4); }

void ld_fatal(const char *message) { fprintf(stderr, "%s\n", message); exit(3); }

void ld_check_world_extensions()
{
    static char const *const enabled = Bgetenv("LD_CHECK_WORLD_EXTENSIONS");
    if (!enabled || *enabled != '1' || enginecompatibilitymode != ENGINE_19941230)
        return;

    static unsigned tic = 0;
    ++tic;
    auto const check = [](const char *kind, int slot, const char *field, int value, int expected)
    {
        if (value == expected)
            return;
        LOG_F(ERROR, "1994 world invariant: tic %u, %s[%d].%s = %d (expected %d)",
              tic, kind, slot, field, value, expected);
        exit(3);
    };

    for (int i = 0; i < MAXSPRITES; ++i)
    {
        auto const &s = sprite[i];
        check("sprite", i, "pal", s.pal, 0);
        check("sprite", i, "blend", s.blend, 0);
        check("sprite", i, "xoffset", s.xoffset, 0);
        check("sprite", i, "yoffset", s.yoffset, 0);
        check("sprite", i, "clipdist", s.clipdist, 32);
        check("sprite", i, "cstat & 0xff00", s.cstat & 0xff00, 0);
    }
    for (int i = 0; i < numsectors; ++i)
    {
        auto const &s = sector[i];
        check("sector", i, "fogpal", s.fogpal, 0);
        check("sector", i, "ceilingstat & 0xff00", s.ceilingstat & 0xff00, 0);
        check("sector", i, "floorstat & 0xff00", s.floorstat & 0xff00, 0);
    }
    for (int i = 0; i < numwalls; ++i)
        check("wall", i, "pal", wall[i].pal, 0);

    if (tic == 1)
        LOG_F(INFO, "1994 world invariant enabled");
}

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

} // namespace lameduke
