/* Compile/run unchanged with ILP32, LLP64 and LP64 and either plain-char sign. */
#include "ld_v5_io.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stddef.h>

static void check(int condition, const char *message)
{
    if (!condition) { fprintf(stderr, "v5 codec: %s\n", message); exit(1); }
}
static unsigned records;
static void roundtrip(unsigned kind, const uint8_t *wire)
{
    uint8_t encoded[LD_V5_SPRITE_BYTES+2];
    memset(encoded, 0xcd, sizeof(encoded));
    unsigned bytes;
    switch (kind) {
    case 0: { struct sectortype value; bytes=LD_V5_SECTOR_BYTES;
        ld_v5_decode_sector(&value, wire); ld_v5_encode_sector(encoded+1, &value); break; }
    case 1: { struct walltype value; bytes=LD_V5_WALL_BYTES;
        ld_v5_decode_wall(&value, wire); ld_v5_encode_wall(encoded+1, &value); break; }
    case 2: { struct spritetype value; bytes=LD_V5_SPRITE_BYTES;
        ld_v5_decode_sprite(&value, wire); ld_v5_encode_sprite(encoded+1, &value); break; }
    default: { struct extratype value; bytes=LD_V5_EXTRA_BYTES;
        ld_v5_decode_extra(&value, wire); ld_v5_encode_extra(encoded+1, &value); break; }
    }
    check(encoded[0]==0xcd && encoded[bytes+1]==0xcd, "write bounds");
    check(!memcmp(encoded+1, wire, bytes), "lossless complete record");
    ++records;
}
int main(int argc, char **argv)
{
    static const unsigned widths[] = {37,35,38,10};
    uint8_t wire[38];
    check(offsetof(struct sectortype, floorz)==16 && offsetof(struct walltype, nextsector2)==25 &&
          offsetof(struct spritetype, ang)==18, "historical field offsets");
    for (unsigned value=0; value<256; ++value) {
        for (unsigned i=0; i<sizeof(wire); ++i) wire[i]=(uint8_t)(value+i*17);
        for (unsigned kind=0; kind<4; ++kind) roundtrip(kind, wire);
    }
    memset(wire, 0, sizeof(wire));
    wire[15]=0x80; wire[16]=0xff; wire[17]=0xff; wire[18]=0xff; wire[19]=0x7f;
    wire[20]=0x80; wire[21]=0xff; wire[22]=0xfe; wire[23]=0xff;
    struct sectortype sector;
    ld_v5_decode_sector(&sector, wire);
    check(sector.ceilingz==INT32_MIN && sector.floorz==INT32_MAX &&
          sector.ceilingshade==-128 && sector.floorshade==-1 &&
          sector.ceilingxpanning==254 && sector.floorxpanning==255, "signed values and unsigned flag bytes");
    memset(wire, 0, sizeof(wire));
    wire[21]=0xff; wire[22]=0xff; wire[23]=0xfe; wire[24]=0xff;
    wire[25]=0x34; wire[26]=0x12; wire[27]=0x78; wire[28]=0x56;
    struct walltype wall;
    ld_v5_decode_wall(&wall, wire);
    check(wall.nextsector1==-1 && wall.nextwall1==-2 && wall.nextsector2==0x1234 &&
          wall.nextwall2==0x5678, "both distinct neighbor pairs");
    for (int arg=1; arg<argc; ++arg) {
        FILE *file=fopen(argv[arg], "rb");
        uint8_t header[20], count_bytes[2];
        check(file && fread(header,1,20,file)==20 && ld_v5_read_i32(header)==5, "v5 map header");
        for (unsigned kind=0; kind<4; ++kind) {
            check(fread(count_bytes,1,2,file)==2, "map count");
            unsigned count=ld_v5_read_u16(count_bytes);
            for (unsigned i=0; i<count; ++i) {
                check(fread(wire,1,widths[kind],file)==widths[kind], "map record");
                roundtrip(kind, wire);
            }
        }
        check(fgetc(file)==EOF && !ferror(file), "complete map consumption");
        fclose(file);
    }
    printf("v5 codec passed: %u records, %d maps, long=%u pointer=%u char_signed=%u\n",
           records,argc-1,(unsigned)sizeof(long),(unsigned)sizeof(void *),(char)-1<0);
    return 0;
}
