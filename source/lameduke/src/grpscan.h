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

#ifndef grpscan_h_
#define grpscan_h_

namespace lameduke
{
typedef struct grpfile_t {
    char *filename; // absolute directory containing the loose game files
    struct grpfile_t *next;
} grpfile_t;

extern grpfile_t *foundgrps;
extern grpfile_t const *g_selectedGrp;

grpfile_t const *AddGroup(const char *directory);
void ScanGroups(const char *requested, const char *configured);
void FreeGroups(void);
}

#endif
