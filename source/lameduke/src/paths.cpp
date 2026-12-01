#include "content.h"
#include "engine_1994.h"

#ifndef _WIN32
# include <sys/stat.h>
#endif

#include "global.h"
#include "paths.h"

namespace lameduke
{
int g_headless;
static char data_root[4096], user_root[4096];

static int make_directories(const char *path)
{
#ifdef _WIN32
    char copy[4096]; size_t i;
    snprintf(copy, sizeof(copy), "%s", path);
    for (i = 3; copy[i]; ++i) {
        if (copy[i] == '/' || copy[i] == '\\') {
            char saved = copy[i]; copy[i] = 0;
            CreateDirectoryA(copy, NULL); copy[i] = saved;
        }
    }
    CreateDirectoryA(copy, NULL);
    return 0;
#else
    char copy[4096];
    snprintf(copy, sizeof(copy), "%s", path);
    for (size_t i = 1; copy[i]; ++i) {
        if (copy[i] == '/') {
            copy[i] = 0;
            mkdir(copy, 0755);
            copy[i] = '/';
        }
    }
    return mkdir(copy, 0755) == 0 || errno == EEXIST ? 0 : -1;
#endif
}

static bool absolute_path(const char *path)
{
#ifdef _WIN32
    return path[0] == '/' || path[0] == '\\' || (path[0] && path[1] == ':');
#else
    return path[0] == '/';
#endif
}

static bool within_directory(const char *path, const char *directory)
{
    size_t length = strlen(directory);
#ifdef _WIN32
    if (Bstrncasecmp(path, directory, length)) return 0;
    if (length && (directory[length-1] == '\\' || directory[length-1] == '/')) return 1;
    return path[length] == 0 || path[length] == '\\' || path[length] == '/';
#else
    if (strncmp(path, directory, length)) return false;
    return (length && directory[length-1] == '/') || !path[length] || path[length] == '/';
#endif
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
    char candidate[4096];
    if (!path || !path[0]) { errno = EINVAL; return -1; }
    if (absolute_path(path)) {
        if (strlen(path) >= sizeof(candidate)) { errno = ENAMETOOLONG; return -1; }
        strcpy(candidate, path);
    } else if (join_path(candidate, sizeof(candidate), writing ? user_root : data_root, path)) return -1;
    if (!absolutePath(candidate, result, size)) { errno = ENAMETOOLONG; return -1; }
    if (writing) {
        if (within_directory(result, data_root)) {
            errno = EACCES; return -1;
        }
        if (!absolute_path(path)) {
#ifdef _WIN32
            bool const is_root = !Bstrcasecmp(result, user_root);
#else
            bool const is_root = !strcmp(result, user_root);
#endif
            if (!within_directory(result, user_root) || is_root) {
                errno = EACCES; return -1;
            }
        }
    }
    return 0;
}

const char *findContentPath(const char *path)
{
    static char result[4096];
    char overlay[4096];
    if (!path || !path[0]) { errno = EINVAL; return NULL; }
    if (!absolute_path(path)) {
        if (join_path(overlay, sizeof(overlay), user_root, path)) return NULL;
        if (buildvfs_findcase(overlay, strlen(user_root) + 1)) {
            snprintf(result, sizeof(result), "%s", overlay); return result;
        }
    }
    if (resolve_path(result, sizeof(result), path, 0)) return NULL;
#ifndef _WIN32
    // Keep the installed root's spelling and apply the shared loose-file lookup.
    size_t const rootLength = strlen(data_root);
    size_t const nameOffset = !absolute_path(path) && strlen(result) > rootLength && within_directory(result, data_root)
        ? rootLength + (data_root[rootLength - 1] != '/')
        : size_t(strrchr(result, '/') + 1 - result);
    buildvfs_findcase(result, nameOffset);
#endif
    return result;
}

int openContent(const char *path, int flags, ...)
{
    char result[4096]; const char *readpath;
    int mode = BS_IREAD | BS_IWRITE;
    int writing = flags & (O_CREAT | O_TRUNC | O_APPEND | O_WRONLY);
    if (flags & O_CREAT) {
        va_list ap; va_start(ap, flags); mode = va_arg(ap, int); va_end(ap);
    }
    if (writing) {
        if (resolve_path(result, sizeof(result), path, 1)) return -1;
        return Bopen(result, flags | O_BINARY, mode);
    }
    readpath = findContentPath(path);
    if (!readpath) return -1;
    /* DOS source uses O_RDWR for read-only asset loads. */
    return Bopen(readpath, (flags & ~O_RDWR) | O_RDONLY | O_BINARY);
}

FILE *openContentFile(const char *path, const char *mode)
{
    char result[4096]; const char *readpath;
    if (strchr(mode, 'w') || strchr(mode, 'a') || strchr(mode, '+')) {
        if (resolve_path(result, sizeof(result), path, 1)) return NULL;
        return ::fopen(result, mode);
    }
    readpath = findContentPath(path);
    return readpath ? ::fopen(readpath, mode) : NULL;
}

int removeUserFile(const char *path)
{
    char result[4096];
    if (resolve_path(result, sizeof(result), path, 1)) return -1;
    return unlink(result);
}

uint32_t processId()
{
#ifdef _WIN32
    return GetCurrentProcessId();
#else
    return static_cast<uint32_t>(getpid());
#endif
}

bool publishFile(const char *source, const char *destination, bool replace)
{
#ifdef _WIN32
    return MoveFileExA(source, destination, replace ? MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH : 0);
#else
    if (replace)
        return rename(source, destination) == 0;
    // Publish a completed recording without overwriting an existing one.
    if (link(source, destination) != 0)
        return false;
    unlink(source);
    return true;
#endif
}

int G_InitPlatform(const char *data, const char *userdir, int headless)
{
    g_headless = headless;
    if (!absolutePath(data, data_root, sizeof(data_root)) ||
        !absolutePath(userdir, user_root, sizeof(user_root))) { errno = ENAMETOOLONG; return -1; }
    if (within_directory(user_root, data_root)) { errno = EINVAL; return -1; }
    return make_directories(user_root);
}

} // namespace lameduke
