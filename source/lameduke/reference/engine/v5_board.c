/* Historical v5 board order and sprite-list insertion, with explicit wire I/O.
 * VFS/content integration will replace the descriptor operations, not the v5
 * record codec or world semantics. No alternate raw-struct reader is retained. */
#include "ld_platform.h"
#include "build.h"
#include "ld_v5_io.h"

extern long mapversion;
extern int initspritelists(void);
extern int insertsprite(short sectnum, short statnum);
extern void updatesector(long x, long y, short *sectnum);

static int read_count(int file, short *value, unsigned maximum)
{
    uint8_t wire[2];
    if (read(file, wire, 2) != 2) return 0;
    uint16_t count = ld_v5_read_u16(wire);
    if (count > maximum) return 0;
    *value = (short)count;
    return 1;
}
static int read_position(int file, int32_t *value)
{
    uint8_t wire[4];
    if (read(file, wire, 4) != 4) return 0;
    *value = ld_v5_read_i32(wire);
    return 1;
}
static int read_short(int file, short *value)
{
    uint8_t wire[2];
    if (read(file, wire, 2) != 2) return 0;
    uint16_t raw = ld_v5_read_u16(wire);
    *value = raw <= INT16_MAX ? (short)raw : (short)(-1-(int32_t)(UINT16_MAX-raw));
    return 1;
}

int loadboard(char *filename, int32_t *x, int32_t *y, int32_t *z, short *angle, short *sect)
{
    uint8_t wire[LD_V5_SPRITE_BYTES];
    int32_t version;
    short numsprites, i;
    int file = open(filename, O_BINARY|O_RDWR, S_IREAD);
    if (file == -1) { mapversion = 5; return -1; }
    if (!read_position(file, &version)) goto fail;
    mapversion = version;
    if (mapversion != 5) goto fail;

    initspritelists();
    memset(show2dsprite, 0, sizeof(show2dsprite));
    memset(show2dwall, 0, sizeof(show2dwall));
    if (!read_position(file, x) || !read_position(file, y) || !read_position(file, z) ||
        !read_short(file, angle) || !read_short(file, sect)) goto fail;

    if (!read_count(file, &numsectors, MAXSECTORS)) goto fail;
    for (i=0; i<numsectors; ++i) {
        if (read(file, wire, LD_V5_SECTOR_BYTES) != LD_V5_SECTOR_BYTES) goto fail;
        ld_v5_decode_sector(&sector[i], wire);
    }
    if (!read_count(file, &numwalls, MAXWALLS)) goto fail;
    for (i=0; i<numwalls; ++i) {
        if (read(file, wire, LD_V5_WALL_BYTES) != LD_V5_WALL_BYTES) goto fail;
        ld_v5_decode_wall(&wall[i], wire);
    }
    if (!read_count(file, &numsprites, MAXSPRITES)) goto fail;
    for (i=0; i<numsprites; ++i) {
        if (read(file, wire, LD_V5_SPRITE_BYTES) != LD_V5_SPRITE_BYTES) goto fail;
        ld_v5_decode_sprite(&sprite[i], wire);
        /* Sector -1 has an explicit historical compatibility backing. Other
         * out-of-array list heads are not a portable board-file contract. */
        if (sprite[i].sectnum < -1 || sprite[i].sectnum >= MAXSECTORS ||
            sprite[i].statnum < 0 || sprite[i].statnum >= MAXSTATUS ||
            insertsprite(sprite[i].sectnum, sprite[i].statnum) < 0) goto fail;
    }
    if (!read_count(file, &numextras, MAXEXTRAS)) goto fail;
    for (i=0; i<numextras; ++i) {
        if (read(file, wire, LD_V5_EXTRA_BYTES) != LD_V5_EXTRA_BYTES) goto fail;
        ld_v5_decode_extra(&extra[i], wire);
    }
    /* Historical ordering: update the start sector after every world record. */
    updatesector(*x, *y, sect);
    return close(file) == 0 ? 0 : -1;
fail:
    close(file);
    return -1;
}

static int write_short(int file, short value)
{
    uint8_t wire[2]; ld_v5_write_u16(wire, (uint16_t)value);
    return write(file, wire, 2) == 2;
}
static int write_position(int file, long value)
{
    uint8_t wire[4]; ld_v5_write_i32(wire, (int32_t)value);
    return write(file, wire, 4) == 4;
}

int saveboard(char *filename, long *x, long *y, long *z, short *angle, short *sect)
{
    uint8_t wire[LD_V5_SPRITE_BYTES];
    short numsprites = 0, i, status;
    if (numsectors<0 || numsectors>MAXSECTORS || numwalls<0 || numwalls>MAXWALLS ||
        numextras<0 || numextras>MAXEXTRAS) return -1;
    int file = open(filename, O_BINARY|O_TRUNC|O_CREAT|O_WRONLY, S_IWRITE);
    if (file == -1) return -1;
    if (!write_position(file, mapversion) || !write_position(file, *x) ||
        !write_position(file, *y) || !write_position(file, *z) ||
        !write_short(file, *angle) || !write_short(file, *sect) ||
        !write_short(file, numsectors)) goto fail;
    for (i=0; i<numsectors; ++i) {
        ld_v5_encode_sector(wire, &sector[i]);
        if (write(file, wire, LD_V5_SECTOR_BYTES) != LD_V5_SECTOR_BYTES) goto fail;
    }
    if (!write_short(file, numwalls)) goto fail;
    for (i=0; i<numwalls; ++i) {
        ld_v5_encode_wall(wire, &wall[i]);
        if (write(file, wire, LD_V5_WALL_BYTES) != LD_V5_WALL_BYTES) goto fail;
    }
    for (status=0; status<MAXSTATUS; ++status)
        for (i=headspritestat[status]; i!=-1; i=nextspritestat[i]) {
            if (i<0 || i>=MAXSPRITES || numsprites==MAXSPRITES) goto fail;
            ++numsprites;
        }
    if (!write_short(file, numsprites)) goto fail;
    for (status=0; status<MAXSTATUS; ++status)
        for (i=headspritestat[status]; i!=-1; i=nextspritestat[i]) {
            ld_v5_encode_sprite(wire, &sprite[i]);
            if (write(file, wire, LD_V5_SPRITE_BYTES) != LD_V5_SPRITE_BYTES) goto fail;
        }
    if (!write_short(file, numextras)) goto fail;
    for (i=0; i<numextras; ++i) {
        ld_v5_encode_extra(wire, &extra[i]);
        if (write(file, wire, LD_V5_EXTRA_BYTES) != LD_V5_EXTRA_BYTES) goto fail;
    }
    return close(file) == 0 ? 0 : -1;
fail:
    close(file);
    return -1;
}
