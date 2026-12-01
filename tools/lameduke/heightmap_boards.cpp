// Standalone fixture generator linked with the shared Build v5 writer.
#include "buildv5.h"

namespace
{
constexpr int hillTile = 1748, stepsTile = 1749, ridgeTile = 1750, surfaceTile = 1751;
sectortype fixtureSectors[4];
walltype fixtureWalls[16];
spritetype fixtureSprites[MAXSPRITES];

int room(int x0, int y0, int x1, int y1, int heightTile, v5board_t &board)
{
    int const index = numsectors++;
    auto &s = sector[index];
    s = {};
    s.wallptr = numwalls;
    s.wallnum = 4;
    s.ceilingz = -24576;
    s.ceilingpicnum = 0;
    s.floorpicnum = heightTile >= 0 ? surfaceTile : 183;
    s.extra = -1;
    board.sectors.push_back({ 0, int16_t(heightTile < 0 ? 0 : heightTile), 0,
                              uint8_t(heightTile >= 0 ? 2 : 0) });

    vec2_t const corners[] = { {x0,y0}, {x1,y0}, {x1,y1}, {x0,y1} };
    for (int i = 0; i < 4; ++i)
    {
        auto &w = wall[numwalls++];
        w = {};
        w.x = corners[i].x;
        w.y = corners[i].y;
        w.point2 = s.wallptr + (i + 1) % 4;
        w.picnum = 819;
        w.xrepeat = 8;
        w.yrepeat = 8;
        w.nextwall = w.nextsector = w.extra = -1;
        board.walls.emplace_back();
    }
    return index;
}

void portal(int left, int right)
{
    int const a = sector[left].wallptr + 1, b = sector[right].wallptr + 3;
    wall[a].nextwall = b;
    wall[a].nextsector = right;
    wall[b].nextwall = a;
    wall[b].nextsector = left;
}

void marker(int sect, int x, int y, int z)
{
    auto &s = sprite[Numsprites++];
    s = {};
    s.x = x;
    s.y = y;
    s.z = z;
    s.picnum = 173; // HANGLIGHT
    s.clipdist = 32;
    s.xrepeat = s.yrepeat = 8;
    s.owner = s.extra = -1;
    s.sectnum = sect;
}

int makeBoard(int number, const char *path)
{
    v5board_t board;
    numsectors = numwalls = Numsprites = 0;
    for (int i = 0; i < MAXSPRITES; ++i)
        sprite[i].statnum = MAXSTATUS;

    vec3_t const start = { 151, 509, -9728 };
    if (number == 2)
    {
        int const entrance = room(0, 0, 384, 1024, -1, board);
        int const hill = room(384, 0, 1024, 1024, hillTile, board);
        int const steps = room(1024, 0, 1728, 1024, stepsTile, board);
        int const exit = room(1728, 0, 2048, 1024, -1, board);
        portal(entrance, hill);
        portal(hill, steps);
        portal(steps, exit);
        sector[steps].floorpal = 1;
        sector[steps].floorshade = 6;
        // A nonzero v5 heinum without the flag still describes a flat floor.
        board.sectors[exit].floorheinum = 512;
        marker(entrance, 328, 585, 0);
        marker(hill, 600, 468, -6144);
        marker(hill, 793, 552, 0);
        marker(steps, 1216, 480, -8192);
        marker(exit, 1824, 540, 0);
    }
    else
        room(0, 0, number == 1 ? 1024 : 1536, 1024, number == 1 ? hillTile : ridgeTile, board);

    char error[512];
    int const result = engineSaveBoardV5(path, &start, 11, 0, board, error, sizeof(error));
    if (result)
        LOG_F(ERROR, "%s", error);
    return result;
}
}

extern "C" int __wrap_main(int argc, char **argv)
{
    if (argc != 4)
        return 2;
    enginecompatibilitymode = ENGINE_19941230;
    sector = fixtureSectors;
    wall = fixtureWalls;
    sprite = fixtureSprites;
    for (int i = 1; i < argc; ++i)
        if (makeBoard(i, argv[i]) != 0)
            return 1;
    return 0;
}
