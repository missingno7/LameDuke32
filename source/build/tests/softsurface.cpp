// Output-only scaling must never read outside the source or overwrite pitch padding.
#include "softsurface.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

static void check(bool condition)
{
    if (!condition) { std::fputs("software surface contract failed\n", stderr); std::abort(); }
}

void test_softsurface()
{
    uint8_t palette[256][4];
    for (unsigned i = 0; i < 256; ++i)
    {
        palette[i][0] = i;
        palette[i][1] = 255-i;
        palette[i][2] = i^0x55;
        palette[i][3] = 0;
    }
    struct Format { unsigned bpp; uint32_t red, green, blue; unsigned rshift, gshift, rloss, gloss, bloss; };
    Format formats[] = {{15, 0x7c00, 0x3e0, 0x1f, 10, 5, 3, 3, 3},
                        {16, 0xf800, 0x7e0, 0x1f, 11, 5, 3, 2, 3},
                        {24, 0xff0000, 0xff00, 0xff, 16, 8, 0, 0, 0},
                        {32, 0xff, 0xff00, 0xff0000, 0, 8, 0, 0, 0}};
    vec2_t sizes[] = {{1, 1}, {3, 2}, {7, 5}, {2, 9}};
    for (auto source : sizes)
    {
        check(softsurface_initialize(source, source));
        uint8_t *indexed = softsurface_getBuffer();
        for (int i = 0; i < source.x*source.y; ++i) indexed[i] = (i*17+31)&255;
        for (auto target : sizes)
        {
            check(softsurface_setDestinationResolution(target));
            check(indexed == softsurface_getBuffer());
            for (auto format : formats)
            {
                softsurface_setPalette(palette, format.red, format.green, format.blue);
                unsigned bytes = (format.bpp+7)/8;
                size_t pitch = target.x*bytes+3;
                std::vector<uint8_t> actual(pitch*target.y+2, 0xcd), expected(actual);
                for (int y = 0; y < target.y; ++y)
                    for (int x = 0; x < target.x; ++x)
                    {
                        unsigned i = indexed[(y*source.y/target.y)*source.x+x*source.x/target.x];
                        unsigned bshift = format.bpp == 32 ? 16 : 0;
                        uint32_t value = ((palette[i][0] >> format.rloss) << format.rshift) |
                            ((palette[i][1] >> format.gloss) << format.gshift) |
                            ((palette[i][2] >> format.bloss) << bshift);
#if B_BIG_ENDIAN
                        std::memcpy(expected.data()+1+y*pitch+x*bytes, (uint8_t *)&value+4-bytes, bytes);
#else
                        std::memcpy(expected.data()+1+y*pitch+x*bytes, &value, bytes);
#endif
                    }
                check(softsurface_blitBufferPitch(actual.data()+1, format.bpp, pitch));
                check(actual == expected);
                check(!softsurface_blitBufferPitch(actual.data(), format.bpp, target.x*bytes-1));
            }
        }
    }
    check(!softsurface_initialize({0, 1}, {1, 1}));
    check(!softsurface_setDestinationResolution({1, -1}));
    check(!softsurface_setFormat(0, 0xff00, 0xff));
    check(!softsurface_setFormat(0x55, 0xff00, 0xff0000));
    check(!softsurface_setFormat(0xff, 0xff, 0xff0000));
    check(!softsurface_setFormat(0x1ff, 0xff00, 0xff0000));
    check(!softsurface_blitBufferPitch(nullptr, 32, 100));
    uint32_t pixel;
    check(!softsurface_blitBufferPitch(&pixel, 8, 100));
    check(!softsurface_blitBufferPitch(&pixel, 32, SIZE_MAX));
    softsurface_destroy();
    check(!softsurface_getBuffer());
    check(!softsurface_blitBufferPitch(&pixel, 32, 4));
    std::puts("shared software surface: 1:1, up/downscale, packed formats, pitch and bounds passed");
}
