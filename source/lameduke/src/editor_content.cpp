#include "content.h"
#include "editor_content.h"
#include "engine_1994.h"
#include "grpscan.h"
#include "vfs.h"

#include <string>

#include "global.h"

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

    v5UpdateHeightmapTiles(board);
    // These palettes are derived during rendering in the 1994 engine.
    for (int i = 0; i < numwalls; ++i)
        wall[i].pal = 0;
    for (int i = 0; i < MAXSPRITES; ++i)
        if (sprite[i].statnum != MAXSTATUS)
            sprite[i].pal = 0;
    return 0;
}

int32_t saveEditorBoard(const char *name, const vec3_t *where, int16_t angle, int16_t sect,
                        const v5board_t &board, char *error, size_t errorSize, int version)
{
    auto const writer = (version ? version : board.version) == 4 ? engineSaveBoardV4 : engineSaveBoardV5;
    char destination[BMAX_PATH], temp[BMAX_PATH];
#ifdef _WIN32
    char *filename;
    auto const length = GetFullPathNameA(name, sizeof(destination), destination, &filename);
    if (length == 0 || length >= sizeof(destination) || !filename)
    {
        Bsnprintf(error, errorSize, "Invalid map output path: %s.", name);
        return -1;
    }
    std::string const directory(destination, filename - destination);
    if (!GetTempFileNameA(directory.c_str(), "m32", 0, temp))
#else
    if (!absolutePath(name, destination, sizeof(destination)))
    {
        Bsnprintf(error, errorSize, "Invalid map output path: %s.", name);
        return -1;
    }
    int const tempLength = Bsnprintf(temp, sizeof(temp), "%s.XXXXXX", destination);
    int const fd = unsigned(tempLength) < sizeof(temp) ? mkstemp(temp) : -1;
    if (fd >= 0)
        close(fd);
    else
#endif
    {
        Bsnprintf(error, errorSize, "Could not create temporary map output for %s.", name);
        return -1;
    }

    int const result = writer(temp, where, angle, sect, board, error, errorSize);
    if (result == 0)
    {
#ifdef _WIN32
        if (MoveFileExA(temp, destination, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            return 0;
        Bsnprintf(error, errorSize, "Could not replace map %s (Windows error %lu).", name, GetLastError());
#else
        if (rename(temp, destination) == 0)
            return 0;
        Bsnprintf(error, errorSize, "Could not replace map %s: %s.", name, strerror(errno));
#endif
    }
#ifdef _WIN32
    DeleteFileA(temp);
#else
    unlink(temp);
#endif
    return -1;
}

static bool testSaveRejection(const char *path, const vec3_t *where, int16_t angle, int16_t sect,
                              const v5board_t &board)
{
    auto const rejects = [&](auto &field, int unsupported, char const *diagnostic) {
        char error[512];
        int const original = field;
        field = unsupported;
        int const result = saveEditorBoard(path, where, angle, sect, board, error, sizeof(error));
        bool const intact = field == unsupported;
        field = original;
        if (result == -1 && intact && Bstrstr(error, diagnostic))
            return true;
        LOG_F(ERROR, "Expected an unchanged board and a %s save error.", diagnostic);
        return false;
    };
    return rejects(sector[0].floorheinum, 128, "sector[0].floorheinum") &&
           rejects(wall[0].cstat, 512, "wall[0].cstat") &&
           rejects(sprite[0].blend, 1, "sprite[0].blend");
}

int runEditorRoundTrip(const char *const *paths, bool testGuards)
{
#ifndef _WIN32
    SDL_setenv("SDL_VIDEODRIVER", "dummy", 1);
#endif
    enginecompatibilitymode = ENGINE_19941230;
    if (enginePreInit())
        return 1;

    vec3_t where;
    int16_t angle, sect;
    v5board_t board;
    int const loaded = loadEditorBoard(paths[0], 0, &where, &angle, &sect, board);
    char error[512]{};
    int status = loaded == -2 ? 4 : 1;
    if (loaded == 0 && numwalls > 0 && wall[0].x < INT32_MAX &&
        (!testGuards || testEditorKeysAndVM()) &&
        saveEditorBoard(paths[1], &where, angle, sect, board, error, sizeof(error)) == 0)
    {
        if (testGuards && !testSaveRejection(paths[1], &where, angle, sect, board))
        {
            engineUnInit();
            return 1;
        }
        wall[0].x += 1;
        if (saveEditorBoard(paths[2], &where, angle, sect, board, error, sizeof(error)) == 0 &&
            loadEditorBoard(paths[2], 0, &where, &angle, &sect, board) == 0)
        {
            wall[0].x -= 1;
            status = saveEditorBoard(paths[3], &where, angle, sect, board, error, sizeof(error)) != 0;
        }
    }
    if (status && error[0])
        LOG_F(ERROR, "%s", error);
    engineUnInit();
    return status;
}
}
