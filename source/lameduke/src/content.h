#pragma once

#include "compat.h"

namespace lameduke
{
bool absolutePath(const char *path, char *result, size_t size);
bool loadTables();
bool loadLookups();
}
