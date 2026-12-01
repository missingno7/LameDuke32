#include "build.h"
#include "content.h"
#include "palette.h"
#include "vfs.h"

#ifndef _WIN32
# include <limits.h>
# include <string>
# include <unistd.h>
#endif

namespace lameduke
{
bool absolutePath(const char *path, char *result, size_t size)
{
#ifdef _WIN32
    auto const length = GetFullPathNameA(path, size, result, nullptr);
    return length && length < size;
#else
    std::string absolute = path;
    if (absolute.empty() || absolute[0] != '/')
    {
        char cwd[PATH_MAX];
        if (!getcwd(cwd, sizeof(cwd)))
            return false;
        absolute = std::string(cwd) + "/" + absolute;
    }
    // Resolve the longest existing ancestor, so a new profile or output path works too.
    for (size_t cut = absolute.size();;)
    {
        char resolved[PATH_MAX];
        if (realpath(absolute.substr(0, cut).c_str(), resolved))
        {
            std::string const canonical = resolved + absolute.substr(cut);
            if (canonical.size() >= size)
                return false;
            Bstrcpy(result, canonical.c_str());
            return true;
        }
        size_t const slash = cut ? absolute.rfind('/', cut - 1) : std::string::npos;
        if (slash == std::string::npos || slash == 0)
            return false;
        cut = slash;
    }
#endif
}

bool loadTables()
{
    auto const file = kopen4load("TABLES.DAT", 0);
    if (file == buildvfs_kfd_invalid)
        return false;

    constexpr int kTableBytes = 2 * 4096 + 320 * 2 + 3 * 1024;
    int16_t sine[2048], angles[320];
    bool const valid = kfilelength(file) == kTableBytes &&
                       !kread_and_test(file, sine, sizeof(sine)) &&
                       !klseek_and_test(file, 4096, SEEK_CUR) &&
                       !kread_and_test(file, angles, sizeof(angles));
    kclose(file);
    if (valid)
    {
        for (auto &value : sine)
            value = B_LITTLE16(value);
        for (auto &value : angles)
            value = B_LITTLE16(value);
        engineSet19941230Tables(sine, angles);
    }
    return valid;
}

bool loadLookups()
{
    auto const file = kopen4load("LOOKUP.DAT", 0);
    if (file == buildvfs_kfd_invalid)
        return false;

    uint8_t count;
    bool valid = !kread_and_test(file, &count, sizeof(count)) &&
                 kfilelength(file) == 1 + count * 257;
    for (int i = 0; valid && i < count; ++i)
    {
        uint8_t paletteIndex;
        char remap[256];
        valid = !kread_and_test(file, &paletteIndex, sizeof(paletteIndex)) &&
                paletteIndex > 0 &&
                !kread_and_test(file, remap, sizeof(remap));
        if (valid)
            paletteMakeLookupTable(paletteIndex, remap, 0, 0, 0, 0);
    }
    kclose(file);
    return valid;
}
}
