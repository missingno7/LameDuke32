// Data that has no equivalent in the current Build board records.
#pragma once

#include "build.h"

#include <vector>

enum : int
{
    V4_MAXWALLS = 4096,
    V5_MAXSECTORS = 1024,
    V5_MAXWALLS = 8192,
    V5_MAXSPRITES = 4096,
    V5_MAXEXTRAS = 4096,
    V5_MAXTILES = 4096,
    V5_EXTRA_SIZE = 10,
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
        int16_t ceilingheinum = 0, floorheinum = 0;
        uint8_t ceilingheightmap = 0, floorheightmap = 0;
    };

    struct wall_t
    {
        int16_t nextsector = -1, nextwall = -1;
    };

    std::vector<sector_t> sectors;
    std::vector<wall_t> walls;
    // The full v5 extras block and trailer. V4 has an implicit zero count
    // here, followed by any bytes after its last sprite.
    std::vector<uint8_t> tail{0, 0};
    // Nonzero v4 DOS pointer words. In the editor, sprite.extra indexes this
    // table so the value follows the sprite through copies and undo.
    std::vector<uint32_t> v4SpriteExtras;

    bool loaded = false;
    int version = 5;
    vec3_t start{};
    int16_t ang = 0, sect = -1;
    int16_t loadedAng = 0, loadedSect = -1;
};

// Installed by the v5 editor. The game has its own historical board state.
extern v5board_t *editorV5Board;

inline v5board_t *editorV5Data()
{
    return engineUsesEarlyCompatibility() ? editorV5Board : nullptr;
}

void v5UpdateHeightmapTiles(const v5board_t &board);
void v5RemapWallLinks(v5board_t &board, int first, int count, const int16_t *oldToNew);
void v5PermuteWalls(v5board_t &board, int first, int count, const int16_t *oldToNew);
