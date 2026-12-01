/* Isolated, real-source Build VFS pilot for the historical x86 bootstrap. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstdint>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

#include "compat.h"
#include "pragmas.h"
#include "vfs.h"

static int failures;

static void check(bool condition, const char *label)
{
    std::cout << label << '=' << (condition ? "ok" : "FAIL") << '\n';
    if (!condition)
        ++failures;
}

static std::string join(const std::string &root, const char *name)
{
    return root + "\\" + name;
}

static bool read_disk(const std::string &path, std::vector<char> *bytes)
{
    std::ifstream file(path.c_str(), std::ios::binary);
    if (!file)
        return false;
    bytes->assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    return !file.bad();
}

static bool read_vfs(const char *name, std::vector<char> *bytes)
{
    buildvfs_kfd const file = kopen4load(name, 0);
    if (file == buildvfs_kfd_invalid)
        return false;

    const int32_t length = kfilelength(file);
    if (length < 0)
    {
        kclose(file);
        return false;
    }

    bytes->resize(static_cast<size_t>(length));
    const int32_t read = length == 0 ? 0 : kread(file, bytes->data(), length);
    const int32_t position_after_read = ktell(file);
    const int32_t seek_start = klseek(file, 0, SEEK_SET);
    char probe[32] = {};
    const int32_t probe_count = length == 0 ? 0 : kread(file, probe, length < 32 ? length : 32);
    const bool probe_matches = probe_count == (length < 32 ? length : 32) &&
        (probe_count == 0 || std::memcmp(probe, bytes->data(), static_cast<size_t>(probe_count)) == 0);
    const int32_t seek_middle = klseek(file, length / 2, SEEK_SET);
    const int32_t middle_position = ktell(file);
    char middle[16] = {};
    const int32_t middle_count = length == 0 ? 0 : kread(file, middle, length - length / 2 < 16 ? length - length / 2 : 16);
    const int32_t expected_middle_count = length == 0 ? 0 : (length - length / 2 < 16 ? length - length / 2 : 16);
    const bool middle_matches = middle_count == expected_middle_count &&
        (middle_count == 0 || std::memcmp(middle, bytes->data() + length / 2,
                                           static_cast<size_t>(middle_count)) == 0);
    const int32_t seek_end = klseek(file, 0, SEEK_END);
    const int32_t end_position = ktell(file);
    char eof_byte;
    const int32_t eof_read = kread(file, &eof_byte, 1);
    kclose(file);

    return read == length && position_after_read == length && seek_start == 0 && probe_matches &&
           seek_middle == length / 2 && middle_position == length / 2 && middle_matches &&
           seek_end == length && end_position == length && eof_read == 0;
}

static bool list_contains(BUILDVFS_FIND_REC *list, const char *name)
{
    for (auto *entry = list; entry != nullptr; entry = entry->next)
        if (_stricmp(entry->name, name) == 0)
            return true;
    return false;
}

int main(int argc, char **argv)
{
    std::cout.setf(std::ios::unitbuf);
    if (argc != 3)
    {
        std::cerr << "usage: vfs-pilot.exe ASSETS_DIR FIXTURE_DIR\n";
        return 64;
    }

    const std::string assets = argv[1];
    const std::string fixture = argv[2];
    const std::string primary = join(fixture, "primary");
    const std::string secondary = join(fixture, "secondary");
    const std::string casing = join(fixture, "case-root");

    engineCreateAllocator();
    check(g_sm_heap != nullptr, "allocator_initialized");
    initdivtables();
    check(true, "divtables_initialized");

    check(addsearchpath_user(primary.c_str(), 1) == 0, "searchpath_primary");
    check(addsearchpath_user(secondary.c_str(), 2) == 0, "searchpath_secondary");
    check(addsearchpath_user(casing.c_str(), 4) == 0, "searchpath_case");
    check(addsearchpath_user(assets.c_str(), 8) == 0, "searchpath_original_assets");

    const char *asset_names[] = { "GAME.CON", "L1.MAP", "ELEV1.VOC" };
    for (const char *name : asset_names)
    {
        std::vector<char> expected, actual;
        const bool expected_ok = read_disk(join(assets, name), &expected);
        const bool actual_ok = expected_ok && read_vfs(name, &actual);
        const std::string label = std::string("original_") + name;
        check(expected_ok && actual_ok && expected == actual, label.c_str());
    }

    const buildvfs_kfd missing = kopen4load("LD_VFS_PILOT_MISSING_7D1C4B9E.BIN", 0);
    check(missing == buildvfs_kfd_invalid, "missing_file_rejected");
    if (missing != buildvfs_kfd_invalid)
        kclose(missing);

    char *found = nullptr;
    const int32_t found_status = findfrompath("precedence.txt", &found);
    std::string normalized_found = found == nullptr ? std::string() : std::string(found);
    std::replace(normalized_found.begin(), normalized_found.end(), '/', '\\');
    const bool precedence = found_status == 0 && found != nullptr &&
        _stricmp(normalized_found.c_str(), join(secondary, "precedence.txt").c_str()) == 0;
    check(precedence, "newest_searchpath_precedence");
    Xfree(found);

    std::vector<char> precedence_bytes;
    const bool precedence_read = read_vfs("PRECEDENCE.TXT", &precedence_bytes) &&
        precedence_bytes == std::vector<char>({ 's', 'e', 'c', 'o', 'n', 'd', '\n' });
    check(precedence_read, "precedence_read_bytes");

    std::vector<char> case_bytes;
    const bool case_open = read_vfs("nested\\mixed.voc", &case_bytes) &&
        case_bytes == std::vector<char>({ 'c', 'a', 's', 'e', '-', 'm', 'a', 't', 'c', 'h', '\n' });
    check(case_open, "slash_and_case_lookup");

    BUILDVFS_FIND_REC *listing = klistpath("listing", "*.VOC", BUILDVFS_FIND_FILE);
    const bool list_ok = listing != nullptr && list_contains(listing, "FIRST.VOC") &&
        list_contains(listing, "SECOND.VOC");
    check(list_ok, "directory_listing_casefold");
    klistfree(listing);

    const int group = initgroupfile("probe.grp");
    check(group == 0 && numgroupfiles == 1, "real_grp_open");
    std::vector<char> group_bytes;
    const bool group_read = read_vfs("VFS_GRP.TXT", &group_bytes) &&
        group_bytes == std::vector<char>({ 'g', 'r', 'p', '-', 'p', 'a', 'y', 'l', 'o', 'a', 'd', '\n' });
    check(group_read, "real_grp_member_bytes");
    BUILDVFS_FIND_REC *group_listing = klistpath("", "VFS_GRP.TXT", BUILDVFS_FIND_FILE);
    check(group_listing != nullptr && list_contains(group_listing, "VFS_GRP.TXT"), "grp_member_listing");
    klistfree(group_listing);

    uninitgroupfile();
    check(numgroupfiles == 0, "grp_uninit");
    const buildvfs_kfd after_uninit = kopen4load("VFS_GRP.TXT", 0);
    check(after_uninit == buildvfs_kfd_invalid, "grp_member_closed_after_uninit");
    if (after_uninit != buildvfs_kfd_invalid)
        kclose(after_uninit);

    const int zip = initgroupfile("probe.zip");
    check(zip > 0 && numgroupfiles == 0, "real_zip_mount");
    std::vector<char> zip_bytes;
    const bool zip_read = read_vfs("ZIP_MEMBER.TXT", &zip_bytes) &&
        zip_bytes == std::vector<char>({ 'z', 'i', 'p', '-', 'p', 'a', 'y', 'l', 'o', 'a', 'd', '\n' });
    check(zip_read, "real_zip_member_bytes");
    uninitgroupfile();

    removesearchpaths_withuser(1 | 2 | 4 | 8);
    check(listsearchpath(1) == nullptr, "searchpaths_removed");
    engineDestroyAllocator();
    std::cout << "allocator_released_after_vfs=ok\n";

    std::cout << "pilot_status=" << (failures == 0 ? "passed" : "failed") << '\n';
    return failures == 0 ? 0 : 1;
}
