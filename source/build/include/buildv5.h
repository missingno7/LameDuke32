// Data that has no equivalent in the current Build board records.
#pragma once

#include "build.h"

#include <vector>

enum : int
{
    V5_MAXSECTORS = 1024,
    V5_MAXWALLS = 8192,
    V5_MAXSPRITES = 4096,
    V5_MAXTILES = 4096,
    V5_SECTOR_STAT_MASK = 0x7d,  // bit 1 lives in the heightmap sidecar
    V5_WALL_CSTAT_MASK = 0x1ff,
    V5_SPRITE_CSTAT_MASK = 0x7f,
};

constexpr char V5_SLOPE_MESSAGE[] = "Slopes are not supported by v5 boards; use heightmap editing.";

inline bool v5SpriteCstatValid(int value)
{
    return (value & ~V5_SPRITE_CSTAT_MASK) == 0 &&
           (value & CSTAT_SPRITE_ALIGNMENT) != CSTAT_SPRITE_ALIGNMENT_SLOPE;
}

struct v5board_t
{
    struct sector_t
    {
        int16_t ceilingheinum, floorheinum;
        uint8_t ceilingheightmap, floorheightmap;
        int16_t wallptr, wallnum;
    };

    struct wall_t
    {
        int16_t nextsector, nextwall;
        int16_t point2;
    };

    std::vector<sector_t> sectors;
    std::vector<wall_t> walls;
    // The full LameDuke extras block, including its count and any following bytes.
    std::vector<uint8_t> tail{0, 0};

    bool hasIndexedData() const
    {
        for (auto const &s : sectors)
            if (s.ceilingheightmap || s.floorheightmap || s.ceilingheinum || s.floorheinum)
                return true;
        for (auto const &w : walls)
            if (w.nextsector != -1 || w.nextwall != -1)
                return true;
        return tail.size() > 2;
    }

    bool loaded = false;
    vec3_t start{};
    int16_t ang = 0, sect = -1;
    int16_t loadedAng = 0, loadedSect = -1;
};
