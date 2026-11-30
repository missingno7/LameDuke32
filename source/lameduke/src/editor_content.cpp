#include "content.h"
#include "editor_content.h"
#include "game_engine.h"
#include "grpscan.h"
#include "vfs.h"

#include <string>

namespace lameduke
{
char editorDataPath[BMAX_PATH];

bool findEditorContent(const char *requested)
{
    ScanGroups(requested, ".");
    if (g_selectedGrp)
        Bstrncpyz(editorDataPath, g_selectedGrp->filename, sizeof(editorDataPath));
    FreeGroups();
    return editorDataPath[0] && addsearchpath(editorDataPath) == 0;
}

int32_t loadEditorBoard(const char *name, char fromwhere, vec3_t *where, int16_t *angle, int16_t *sect,
                        v5board_t &board)
{
    int const result = engineLoadBoardV5V6(name, fromwhere, where, angle, sect, &board);
    if (result != 0)
        return result < 0 ? result : -1;
    auto const &tail = board.tail;
    if (tail.size() < 2)
        return -1;
    unsigned const extraCount = tail[0] | (tail[1] << 8);
    if (extraCount > MAXEXTRAS || tail.size() < 2 + extraCount * LD_V5_EXTRA_BYTES ||
        numsectors > LD_MAXSECTORS || numwalls > LD_MAXWALLS || Numsprites > LD_MAXSPRITES)
        return -1;

    std::fill_n(sectorheightmaptile, MAXSECTORS, -1);
    for (int i = 0; i < numsectors; ++i)
        if (board.sectors[i].floorheightmap && (unsigned)board.sectors[i].floorheinum < LD_MAXTILES)
            sectorheightmaptile[i] = board.sectors[i].floorheinum;
    return 0;
}

int32_t saveEditorBoard(const char *name, const vec3_t *where, int16_t angle, int16_t sect,
                        const v5board_t &board)
{
    if (numsectors > LD_MAXSECTORS || numwalls > LD_MAXWALLS || Numsprites > LD_MAXSPRITES || numyaxbunches)
    {
        LOG_F(ERROR, "Cannot save: board exceeds LameDuke v5 format limits.");
        return -1;
    }

    char destination[BMAX_PATH], temp[BMAX_PATH];
    char *filename;
    auto const length = GetFullPathNameA(name, sizeof(destination), destination, &filename);
    if (length == 0 || length >= sizeof(destination) || !filename)
        return -1;
    std::string const directory(destination, filename - destination);
    if (!GetTempFileNameA(directory.c_str(), "m32", 0, temp))
        return -1;
    if (engineSaveBoardV5(temp, where, angle, sect, board) == 0 &&
        MoveFileExA(temp, destination, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        return 0;
    LOG_F(ERROR, "Could not replace v5 map %s.", destination);
    DeleteFileA(temp);
    return -1;
}

int runEditorRoundTrip(const char *const *paths)
{
    enginecompatibilitymode = ENGINE_19941230;
    if (enginePreInit())
        return 1;

    vec3_t where;
    int16_t angle, sect;
    v5board_t board;
    int const loaded = loadEditorBoard(paths[0], 0, &where, &angle, &sect, board);
    int status = loaded == -2 ? 4 : 1;
    if (loaded == 0 && numwalls > 0 && wall[0].x < INT32_MAX &&
        saveEditorBoard(paths[1], &where, angle, sect, board) == 0)
    {
        wall[0].x += 1;
        if (saveEditorBoard(paths[2], &where, angle, sect, board) == 0 &&
            loadEditorBoard(paths[2], 0, &where, &angle, &sect, board) == 0)
        {
            wall[0].x -= 1;
            status = saveEditorBoard(paths[3], &where, angle, sect, board) != 0;
        }
    }
    engineUnInit();
    return status;
}
}
