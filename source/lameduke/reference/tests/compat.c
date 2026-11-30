/* Call-site compatibility contracts: original adjacent-array read and the
 * wide EAX observed by PLAYER after a narrow ceiling helper return. */
#include <stdio.h>
#include <stdlib.h>
#include <stddef.h>
#include "build.h"
#include "ld_compat.h"

struct sectortype sector[MAXSECTORS];
struct walltype wall[MAXWALLS];
struct spritetype sprite[MAXSPRITES];
struct extratype extra[MAXEXTRAS];
static int ceiling_calls;

static void check(const char *name, long actual, long expected)
{
    if (actual != expected) {
        fprintf(stderr, "%s: got 0x%08lx, expected 0x%08lx\n",
                name, (unsigned long)actual, (unsigned long)expected);
        exit(1);
    }
}

/* Match only the public return cases needed to exercise the adapter. The
 * actual game implementation remains in sector.c; this stub lets the small
 * boundary test isolate the adapter's register-width contract. */
char checkhitceiling(short sect)
{
    short pic = sector[sect].ceilingpicnum;
    ++ceiling_calls;
    if (sector[sect].hitag == 0)
        return 0;
    if (pic == 35) { sector[sect].ceilingpicnum = 664; return 1; }
    return pic == 35 || pic == 36 || pic == 26 || pic == 212;
}

int main(void)
{
    static const short zero_hitag_sectors[] = {0, 6, 7, 411};
    static const long expected[] = {0x00000000L, 0x00000000L,
                                    0x00000100L, 0x00003b00L};

    for (unsigned i = 0; i < sizeof(zero_hitag_sectors)/sizeof(zero_hitag_sectors[0]); ++i) {
        short sect = zero_hitag_sectors[i];
        sector[sect].hitag = 0;
        check("zero hitag wide return", ld_legacy_checkhitceiling(sect), expected[i]);
    }

    sector[20].hitag = 1;
    sector[20].ceilingpicnum = 180;
    check("unsupported picture below 256", ld_legacy_checkhitceiling(20), 0);
    sector[21].hitag = 1;
    sector[21].ceilingpicnum = 300;
    check("unsupported picture above 255", ld_legacy_checkhitceiling(21), 0x100);
    sector[21].ceilingpicnum = -1;
    check("MOV AX preserves picture word bits", ld_legacy_checkhitceiling(21), 0xff00);
    sector[22].hitag = 1;
    sector[22].ceilingpicnum = 35;
    check("supported ceiling remains nonzero", ld_legacy_checkhitceiling(22), 1);
    check("ceiling side effects remain observable", sector[22].ceilingpicnum, 664);
    check("callee runs once per adapter call", ceiling_calls, 8);

    extra[MAXEXTRAS - 2].tag[0] = 0x1234;
    sprite[0].ang = 321;
    check("camera -1 aliases prior extra", ld_legacy_sprite_angle(-1), 0x1234);
    extra[MAXEXTRAS - 2].tag[0] = -1234;
    check("camera alias preserves signed word", ld_legacy_sprite_angle(-1), -1234);
    check("valid camera sprite angle", ld_legacy_sprite_angle(0), 321);

    {
        struct walltype *prior = ld_legacy_wall(-1);
        unsigned char *expected = (unsigned char *)sector + sizeof(sector) - sizeof(struct walltype);
        unsigned char before[8], after[8];
        long value = 0x12345678;
        wall[4].x = 0x76543210;
        check("valid wall index preserves identity", (long)(uintptr_t)ld_legacy_wall(4),
              (long)(uintptr_t)&wall[4]);
        check("prior wall aliases sector tail", (long)(uintptr_t)prior, (long)(uintptr_t)expected);
        memset(expected - 2, 0x5a, sizeof(before));
        memcpy(before, expected - 2, sizeof(before));
        memcpy(&prior->x, &value, sizeof(value));
        memcpy(after, expected - 2, sizeof(after));
        check("wall[-1].x alias is the exact four-byte cell", (long)(uintptr_t)&prior->x,
              (long)(uintptr_t)expected);
        if (memcmp(before, after, 2) != 0 || memcmp(before + 6, after + 6, 2) != 0 ||
            memcmp(expected, &value, sizeof(value)) != 0) {
            fputs("wall[-1] tail alias touched neighboring bytes\n", stderr);
            return 1;
        }
    }

    {
        struct sectortype *prior = ld_legacy_sector(-1);
        unsigned char *expected = (unsigned char *)&sprite[MAXSPRITES - 1] + 1;
        unsigned char pattern[sizeof(struct sectortype)];

        memset(&sprite[MAXSPRITES - 1], 0, sizeof(sprite[MAXSPRITES - 1]));
        sprite[MAXSPRITES - 1].sectnum = MAXSECTORS;
        sprite[MAXSPRITES - 1].statnum = MAXSTATUS;
        check("valid sector index preserves identity", (long)(uintptr_t)ld_legacy_sector(0),
              (long)(uintptr_t)&sector[0]);
        check("prior sector aliases last sprite tail", (long)(uintptr_t)prior,
              (long)(uintptr_t)expected);
        check("prior sector wallptr reads sprite x bytes", prior->wallptr, 0);
        check("prior sector wallnum reads sprite x/y bytes", prior->wallnum, 0);
        check("prior sector ceiling z packed view", prior->ceilingz, 0);
        check("prior sector bytes retain MAXSECTORS sentinel",
              expected[offsetof(struct spritetype, sectnum)], 4);
        check("prior sector bytes retain MAXSTATUS sentinel",
              expected[offsetof(struct spritetype, statnum)], 4);

        for (unsigned i = 0; i < sizeof(pattern); ++i)
            pattern[i] = (unsigned char)(i * 37 + 11);
        memcpy(expected, pattern, sizeof(pattern));
        if (memcmp(prior, pattern, sizeof(pattern)) != 0) {
            fputs("sector[-1] does not alias the full 37-byte sprite tail\n", stderr);
            return 1;
        }
    }

    puts("LameDuke compatibility adapter checks passed");
    return 0;
}
