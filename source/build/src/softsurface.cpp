/*
 * softsurface.cpp
 *  An 8-bit rendering surface that can quickly upscale and blit 8-bit paletted buffers to an external 32-bit buffer.
 *
 * Copyright © 2018, Alex Dawson. All rights reserved.
 */

#include "softsurface.h"
#include <cstring>

static uint8_t *buffer;
static uint32_t *scanPosLookupTable;
static vec2_t bufferRes{}, destBufferRes{};
static uint8_t rgbaPalette[256][4];
static uint32_t pPal[256];

bool softsurface_setDestinationResolution(vec2_t resolution)
{
    if (resolution.x <= 0 || resolution.y <= 0 || bufferRes.x <= 0) return false;
    if (resolution.x != destBufferRes.x || !scanPosLookupTable)
    {
        if (size_t(resolution.x) > SIZE_MAX / sizeof(*scanPosLookupTable)) return false;
        scanPosLookupTable = (uint32_t *)Xrealloc(scanPosLookupTable, size_t(resolution.x)*sizeof(*scanPosLookupTable));
        for (int32_t x = 0; x < resolution.x; ++x)
            scanPosLookupTable[x] = uint64_t(x)*uint32_t(bufferRes.x)/uint32_t(resolution.x);
    }
    destBufferRes = resolution;
    return true;
}

bool softsurface_initialize(vec2_t source, vec2_t destination)
{
    if (source.x <= 0 || source.y <= 0 || destination.x <= 0 || destination.y <= 0 ||
        size_t(source.x) > SIZE_MAX/size_t(source.y)) return false;
    softsurface_destroy();
    buffer = (uint8_t *)Xmalloc(size_t(source.x)*size_t(source.y));
    bufferRes = source;
    if (!softsurface_setDestinationResolution(destination)) { softsurface_destroy(); return false; }
    return true;
}

void softsurface_destroy()
{
    Xfree(buffer);
    Xfree(scanPosLookupTable);
    buffer = nullptr;
    scanPosLookupTable = nullptr;
    bufferRes = destBufferRes = {0, 0};
}

bool softsurface_setFormat(uint32_t red, uint32_t green, uint32_t blue)
{
    if (!red || !green || !blue || (red & green) || (red & blue) || (green & blue)) return false;
    uint32_t masks[] = { red, green, blue };
    unsigned shifts[3], losses[3];
    for (unsigned c = 0; c < 3; ++c)
    {
        uint32_t mask = masks[c];
        unsigned shift = 0, bits = 0;
        while (!(mask & 1)) { ++shift; mask >>= 1; }
        while (mask & 1) { ++bits; mask >>= 1; }
        if (mask || bits > 8) return false;
        shifts[c] = shift;
        losses[c] = 8-bits;
    }
    for (unsigned i = 0; i < 256; ++i)
    {
        uint32_t pixel = 0;
        for (unsigned c = 0; c < 3; ++c)
            pixel |= ((uint32_t(rgbaPalette[i][c]) >> losses[c]) << shifts[c]) & masks[c];
        pPal[i] = pixel;
    }
    return true;
}

void softsurface_setPalette(void *palette, uint32_t red, uint32_t green, uint32_t blue)
{
    if (!palette) return;
    std::memcpy(rgbaPalette, palette, sizeof(rgbaPalette));
    softsurface_setFormat(red, green, blue);
}

uint8_t *softsurface_getBuffer() { return buffer; }
vec2_t softsurface_getBufferResolution() { return bufferRes; }
vec2_t softsurface_getDestinationBufferResolution() { return destBufferRes; }

template<unsigned bytes> static void blit(uint8_t *dst, size_t pitch)
{
    uint32_t previousY = UINT32_MAX;
    size_t rowBytes = size_t(destBufferRes.x)*bytes;
    for (int32_t y = 0; y < destBufferRes.y; ++y)
    {
        uint32_t sourceY = uint64_t(y)*uint32_t(bufferRes.y)/uint32_t(destBufferRes.y);
        if (sourceY == previousY)
            std::memcpy(dst, dst-pitch, rowBytes);
        else
        {
            uint8_t const *source = buffer + size_t(sourceY)*size_t(bufferRes.x);
            for (int32_t x = 0; x < destBufferRes.x; ++x)
            {
                uint32_t pixel = pPal[source[scanPosLookupTable[x]]];
#if B_BIG_ENDIAN
                uint8_t const *value = (uint8_t const *)&pixel + (4-bytes);
#else
                uint8_t const *value = (uint8_t const *)&pixel;
#endif
                std::memcpy(dst+size_t(x)*bytes, value, bytes);
            }
        }
        previousY = sourceY;
        dst += pitch;
    }
}

bool softsurface_blitBufferPitch(void *destination, uint32_t bpp, size_t pitch)
{
    unsigned bytes = bpp == 15 ? 2 : bpp/8;
    if (!buffer || !destination || (bpp != 15 && bpp != 16 && bpp != 24 && bpp != 32) ||
        pitch < size_t(destBufferRes.x)*bytes ||
        pitch > SIZE_MAX/size_t(destBufferRes.y)) return false;
    auto dst = (uint8_t *)destination;
    if (bytes == 2) blit<2>(dst, pitch);
    else if (bytes == 3) blit<3>(dst, pitch);
    else blit<4>(dst, pitch);
    return true;
}

void softsurface_blitBuffer(uint32_t *destination, uint32_t bpp)
{
    unsigned bytes = bpp == 15 ? 2 : bpp/8;
    softsurface_blitBufferPitch(destination, bpp, size_t(destBufferRes.x)*bytes);
}
