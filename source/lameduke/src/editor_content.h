#pragma once

#include "buildv5.h"

namespace lameduke
{
extern char editorDataPath[BMAX_PATH];
bool findEditorContent(const char *requested);
int32_t loadEditorBoard(const char *name, char fromwhere, vec3_t *where, int16_t *angle, int16_t *sect,
                        v5board_t &board);
int32_t saveEditorBoard(const char *name, const vec3_t *where, int16_t angle, int16_t sect,
                        const v5board_t &board, char *error, size_t errorSize);
int runEditorRoundTrip(const char *const *paths, bool testGuards);
bool testEditorKeysAndVM(const v5board_t &board);
}
