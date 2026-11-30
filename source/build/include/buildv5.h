// Data that has no equivalent in the current Build board records.
#pragma once

#include "build.h"

#include <vector>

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

    bool loaded = false;
    vec3_t start{};
    int16_t ang = 0, sect = -1;
    int16_t loadedAng = 0, loadedSect = -1;
};
