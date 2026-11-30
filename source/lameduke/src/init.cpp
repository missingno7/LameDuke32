#include "lameduke.h"

#include "build.h"
#include "palette.h"
#include "vfs.h"

namespace lameduke
{
namespace
{
bool loadArt()
{
    constexpr char kArtPattern[] = "TILES%03i.ART";
    for (int i = 0; i < 8; ++i)
    {
        char name[16];
        Bsnprintf(name, sizeof(name), kArtPattern, i);
        auto const file = kopen4load(name, 0);
        if (file == buildvfs_kfd_invalid)
        {
            LOG_F(ERROR, "Missing %s", name);
            return false;
        }
        if (kfilelength(file) < 16)
        {
            kclose(file);
            LOG_F(ERROR, "Truncated ART header in %s", name);
            return false;
        }
        artheader_t header;
        if (artReadHeader(file, name, &header) != 0)
            return false;
        kclose(file);
    }
    return artLoadFiles(kArtPattern, 32 << 20) == 0;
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

} // namespace

bool initializeContent(const char *assets, const char *userdir)
{
    if (addsearchpath(assets) != 0 || (userdir && addsearchpath(userdir) != 0) || enginePreInit() != 0)
        return false;

    enginecompatibilitymode = ENGINE_19941230;
    if (!loadArt() || engineInit() != 0 || enginePostInit() != 0)
    {
        LOG_F(ERROR, "Could not initialize Build content: %s", engineerrstr);
        engineUnInit();
        return false;
    }
    if (!loadTables() || !loadLookups())
    {
        LOG_F(ERROR, "Missing or invalid TABLES.DAT or LOOKUP.DAT.");
        engineUnInit();
        return false;
    }
    palettePostLoadLookups();

    auto *sky = tileSetupSky(0);
    sky->lognumtiles = 3;
    sky->horizfrac = 65536;
    parallaxtype = 0;
    return true;
}
} // namespace lameduke
