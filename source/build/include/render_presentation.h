#ifndef RENDER_PRESENTATION_H
#define RENDER_PRESENTATION_H

#include <stddef.h>
#include <stdint.h>

/* Optional semantic draw tap. Geometry is sampled before raster clipping. */
enum render_presentation_record
{
    RP_FRAME = 1, RP_END, RP_PASS, RP_SPRITE, RP_WALL, RP_MASK,
    RP_CEILING, RP_FLOOR, RP_OVERLAY, RP_PALETTE, RP_MAP
};
enum render_presentation_orientation
{
    RP_CENTERED = 1, RP_VIEWPORT = 2, RP_TRANSLUCENT = 4,
    RP_XFLIP = 8, RP_YFLIP = 16, RP_REVERSE_BLEND = 32
};

typedef void (*render_presentation_sink)(const int32_t *record, size_t count);
extern render_presentation_sink renderPresentationTap;

#define RP_WRITE(sink, ...) do { \
    if (sink) { \
        const int32_t record[] = { __VA_ARGS__ }; \
        sink(record, sizeof(record) / sizeof(record[0])); \
    } \
} while (0)

#endif
