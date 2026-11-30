#include "game_engine.h"

namespace lameduke
{
/* Bootstrap path policy pending the shared VFS/content cutover. No window,
 * presentation, input or timing implementation belongs in this file. */
#define LD_PLATFORM_IMPLEMENTATION
#define WIN32_LEAN_AND_MEAN

int ld_headless;
static char data_root[4096], user_root[4096], map_alias[4096];
static char map_alias_name[16];

static void make_directories(const char *path)
{
    char copy[4096]; size_t i;
    snprintf(copy, sizeof(copy), "%s", path);
    for (i = 3; copy[i]; ++i) {
        if (copy[i] == '/' || copy[i] == '\\') {
            char saved = copy[i]; copy[i] = 0;
            CreateDirectoryA(copy, NULL); copy[i] = saved;
        }
    }
    CreateDirectoryA(copy, NULL);
}

static int absolute_path(const char *path)
{
    return path[0] == '/' || path[0] == '\\' || (path[0] && path[1] == ':');
}

static int within_directory(const char *path, const char *directory)
{
    size_t length = strlen(directory);
    if (_strnicmp(path, directory, length)) return 0;
    if (length && (directory[length-1] == '\\' || directory[length-1] == '/')) return 1;
    return path[length] == 0 || path[length] == '\\' || path[length] == '/';
}

static int join_path(char *output, size_t size, const char *directory, const char *path)
{
    size_t root_length = strlen(directory), path_length = strlen(path);
    if (path_length >= size || root_length >= size-path_length-1) {
        errno = ENAMETOOLONG; return -1;
    }
    memcpy(output, directory, root_length);
    output[root_length] = '/';
    memcpy(output+root_length+1, path, path_length+1);
    return 0;
}

static int resolve_path(char *result, size_t size, const char *path, int writing)
{
    char candidate[4096], full[4096];
    DWORD resolved;
    if (!path || !path[0]) { errno = EINVAL; return -1; }
    if (absolute_path(path)) {
        if (strlen(path) >= sizeof(candidate)) { errno = ENAMETOOLONG; return -1; }
        strcpy(candidate, path);
    } else if (join_path(candidate, sizeof(candidate), writing ? user_root : data_root, path)) return -1;
    resolved = GetFullPathNameA(candidate, sizeof(full), full, NULL);
    if (!resolved || resolved >= sizeof(full)) { errno = ENAMETOOLONG; return -1; }
    if (writing) {
        if (within_directory(full, data_root)) {
            errno = EACCES; return -1;
        }
        if (!absolute_path(path)) {
            if (!within_directory(full, user_root) || !_stricmp(full, user_root)) {
                errno = EACCES; return -1;
            }
        }
    }
    if (strlen(full) >= size) { errno = ENAMETOOLONG; return -1; }
    strcpy(result, full); return 0;
}

const char *ld_read_path(const char *path)
{
    static char result[4096];
    char overlay[4096];
    if (map_alias[0] && !_stricmp(path, map_alias_name)) path = map_alias;
    if (!absolute_path(path)) {
        if (join_path(overlay, sizeof(overlay), user_root, path)) return NULL;
        if (GetFileAttributesA(overlay) != INVALID_FILE_ATTRIBUTES) {
            snprintf(result, sizeof(result), "%s", overlay); return result;
        }
    }
    if (resolve_path(result, sizeof(result), path, 0)) return NULL;
    return result;
}

int ld_open(const char *path, int flags, ...)
{
    char result[4096]; const char *readpath;
    int mode = _S_IREAD | _S_IWRITE;
    int writing = flags & (O_CREAT | O_TRUNC | O_APPEND | O_WRONLY);
    if (flags & O_CREAT) {
        va_list ap; va_start(ap, flags); mode = va_arg(ap, int); va_end(ap);
    }
    if (writing) {
        if (resolve_path(result, sizeof(result), path, 1)) return -1;
        return _open(result, flags | O_BINARY, mode);
    }
    readpath = ld_read_path(path);
    if (!readpath) return -1;
    /* DOS source uses O_RDWR for read-only asset loads. */
    return _open(readpath, (flags & ~O_RDWR) | O_RDONLY | O_BINARY);
}

FILE *ld_fopen(const char *path, const char *mode)
{
    char result[4096]; const char *readpath;
    if (strchr(mode, 'w') || strchr(mode, 'a') || strchr(mode, '+')) {
        if (resolve_path(result, sizeof(result), path, 1)) return NULL;
        return ::fopen(result, mode);
    }
    readpath = ld_read_path(path);
    return readpath ? ::fopen(readpath, mode) : NULL;
}

int ld_unlink(const char *path)
{
    char result[4096];
    if (resolve_path(result, sizeof(result), path, 1)) return -1;
    return _unlink(result);
}

void ld_set_map_alias(const char *path, const char *legacy_name)
{
    if (!path) { map_alias[0] = map_alias_name[0] = 0; return; }
    if (!legacy_name || strlen(path) >= sizeof(map_alias) ||
        strlen(legacy_name) >= sizeof(map_alias_name)) ld_fatal("selected map path is too long");
    strcpy(map_alias, path); strcpy(map_alias_name, legacy_name);
}

int ld_platform_init(const char *data, const char *userdir, int headless)
{
    DWORD data_length, user_length;
    ld_headless = headless;
    data_length = GetFullPathNameA(data, sizeof(data_root), data_root, NULL);
    user_length = GetFullPathNameA(userdir, sizeof(user_root), user_root, NULL);
    if (!data_length || data_length >= sizeof(data_root) ||
        !user_length || user_length >= sizeof(user_root)) { errno = ENAMETOOLONG; return -1; }
    if (within_directory(user_root, data_root)) { errno = EINVAL; return -1; }
    make_directories(user_root);
    return 0;
}

} // namespace lameduke
