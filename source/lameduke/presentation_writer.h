#ifndef LD_PRESENTATION_WRITER_H
#define LD_PRESENTATION_WRITER_H

/* Included in the replay entry point of each executable. LDP0003 stores
 * signed little-endian 32-bit words. Each record starts with its type. */
#include "../build/include/render_presentation.h"
#include <stdio.h>

static FILE *presentation_file;
static int presentation_error;

static void presentation_write(const int32_t *record, size_t count)
{
    unsigned char bytes[17 * 4];
    if (count > sizeof(bytes) / 4) {
        presentation_error = 1;
        return;
    }
    for (size_t i = 0; i < count; ++i) {
        uint32_t value = (uint32_t)record[i];
        for (size_t byte = 0; byte < 4; ++byte) {
            bytes[i * 4 + byte] = (unsigned char)value;
            value >>= 8;
        }
    }
    if (fwrite(bytes, 4, count, presentation_file) != count)
        presentation_error = 1;
}

static int presentation_open(const char *path)
{
    presentation_file = fopen(path, "wb");
    if (!presentation_file)
        return 0;
    if (fwrite("LDP0003\0", 1, 8, presentation_file) != 8) {
        fclose(presentation_file);
        presentation_file = NULL;
        return 0;
    }
    return 1;
}

static int presentation_close(void)
{
    if (!presentation_file)
        return 1;
    int result = fclose(presentation_file);
    presentation_file = NULL;
    return !result && !presentation_error;
}

#endif
