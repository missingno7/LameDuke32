#pragma once

#include <cstdio>
#include <cstdint>

namespace lameduke
{
extern int ld_headless;
int ld_platform_init(const char *data, const char *userdir, int headless);
int ld_open(const char *path, int flags, ...);
FILE *ld_fopen(const char *path, const char *mode);
int ld_unlink(const char *path);
const char *ld_read_path(const char *path);

uint32_t processId();
bool publishFile(const char *source, const char *destination, bool replace);
} // namespace lameduke
