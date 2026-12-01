//-------------------------------------------------------------------------
/*
Copyright (C) 2010 EDuke32 developers and contributors

This file is part of EDuke32.

EDuke32 is free software; you can redistribute it and/or
modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.

See the GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, write to the Free Software
Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.
*/
//-------------------------------------------------------------------------

#include "baselayer.h"
#include "compat.h"
#include "content.h"
#include "grpscan.h"
#include "vfs.h"

namespace lameduke
{
grpfile_t *foundgrps = NULL;
grpfile_t const *g_selectedGrp = NULL;

grpfile_t const *AddGroup(const char *directory)
{
    char path[BMAX_PATH];
    if (!absolutePath(directory, path, sizeof(path)))
        return NULL;

#ifdef _WIN32
    // GetFullPathName preserves the trailing slash on directory arguments.
    size_t end = Bstrlen(path);
    while (end > 3 && path[end-1] == '\\')
        path[--end] = 0;
#endif

    grpfile_t **link = &foundgrps;
    for (; *link; link = &(*link)->next)
#ifdef _WIN32
        if (!Bstrcasecmp((*link)->filename, path))
#else
        if (!Bstrcmp((*link)->filename, path))
#endif
            return *link;

    // Test all signatures in the same directory, independently of the VFS
    // search paths. An installation can never be assembled from several roots.
    static char const * const files[] = { "GAME.CON", "TILES000.ART", "L1.MAP" };
    for (auto file : files)
    {
        char name[BMAX_PATH + 16];
        int const length = Bsnprintf(name, sizeof(name), "%s/%s", path, file);
        struct Bstat st;
        if (unsigned(length) >= sizeof(name) || !buildvfs_findcase(name, strlen(path) + 1) ||
            Bstat(name, &st) || (st.st_mode & S_IFMT) != S_IFREG)
            return NULL;
    }

    auto fg = (grpfile_t *)Xcalloc(1, sizeof(grpfile_t));
    fg->filename = Xstrdup(path);
    *link = fg;
    LOG_F(INFO, "Found LameDuke game data in %s", path);
    return fg;
}

static void ScanDirectory(const char *directory)
{
    AddGroup(directory);

    if (auto dirs = Bopendir(directory))
    {
        while (auto entry = Breaddir(dirs))
        {
            if ((entry->mode & S_IFMT) != S_IFDIR || !Bstrcmp(entry->name, ".") || !Bstrcmp(entry->name, ".."))
                continue;

            char path[BMAX_PATH];
            if (Bsnprintf(path, sizeof(path), "%s/%s", directory, entry->name) < (int)sizeof(path))
                AddGroup(path);
        }
        Bclosedir(dirs);
    }
}

void ScanGroups(const char *requested, const char *configured)
{
    LOG_F(INFO, "Searching for game data...");

    if (requested)
        g_selectedGrp = AddGroup(requested);
    else
    {
        AddGroup(configured);
        ScanDirectory(".");
        if (auto appdir = Bgetappdir())
        {
            ScanDirectory(appdir);
            Xfree(appdir);
        }
        g_selectedGrp = foundgrps;
    }

    if (!g_selectedGrp)
        LOG_F(WARNING, "Found no recognized LameDuke game data.");
}

void FreeGroups(void)
{
    while (foundgrps)
    {
        Xfree(foundgrps->filename);
        grpfile_t * const fg = foundgrps->next;
        Xfree(foundgrps);
        foundgrps = fg;
    }
    g_selectedGrp = NULL;
}
}
