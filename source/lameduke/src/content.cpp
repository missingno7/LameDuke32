#include "build.h"
#include "content.h"
#include "palette.h"
#include "vfs.h"

#ifndef _WIN32
# include <filesystem>
#endif

namespace lameduke
{
bool absolutePath(const char *path, char *result, size_t size)
{
#ifdef _WIN32
    auto const length = GetFullPathNameA(path, size, result, nullptr);
    return length && length < size;
#else
    std::error_code error;
    auto const absolute = std::filesystem::absolute(path, error);
    if (error)
        return false;
    // Resolve existing ancestors even when the profile or output is new.
    auto const canonical = std::filesystem::weakly_canonical(absolute, error);
    if (error || canonical.native().size() >= size)
        return false;
    Bstrcpy(result, canonical.c_str());
    return true;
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
