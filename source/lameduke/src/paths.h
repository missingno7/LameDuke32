#pragma once

#include <cstdio>
#include <cstdint>

namespace lameduke
{
extern int g_headless;
int G_InitPlatform(const char *data, const char *userdir, int headless);
int openContent(const char *path, int flags, ...);
FILE *openContentFile(const char *path, const char *mode);
int removeUserFile(const char *path);
const char *findContentPath(const char *path);

uint32_t processId();
bool publishFile(const char *source, const char *destination, bool replace);
} // namespace lameduke
