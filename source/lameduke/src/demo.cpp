#include "game_engine.h"
#include "palette.h"
#include "../presentation_writer.h"
#include "lameduke.h"

#ifdef USE_OPENGL
#include "glbuild.h"
#endif

#include <vector>

namespace lameduke
{
#include "game.h"

extern int32_t lockclock;
extern user_defs ud;
bool canonicalOpen(const char *path, uint32_t count);
bool canonicalStep(uint32_t cursor, const uint8_t input[8]);
bool canonicalClose();

unsigned ld_load_attract_demo(unsigned slot)
{
    extern signed char recsyncvel[], recsyncsvel[], recsyncangvel[];
    extern unsigned char recsynctics[];
    extern uint32_t recsyncbits[];

    char name[16];
    Bsnprintf(name, sizeof(name), "MYDEMO_%u.DMO", slot);
    auto *file = ld_fopen(name, "rb");
    if (!file)
        return 0;

    uint8_t header[7];
    unsigned count = 0;
    if (fread(header, 1, sizeof(header), file) == sizeof(header))
        count = uint32_t(ld_v5_read_i32(header + 3));
    bool const valid = count >= 2 && count <= 16384 &&
        header[0] < 4 && header[1] < 9 && header[2] < 4 &&
        fread(recsyncvel, 1, count, file) == count &&
        fread(recsyncsvel, 1, count, file) == count &&
        fread(recsyncangvel, 1, count, file) == count &&
        fread(recsynctics, 1, count, file) == count &&
        fread(recsyncbits, sizeof(*recsyncbits), count, file) == count &&
        fgetc(file) == EOF && !ferror(file);
    fclose(file);
    if (!valid)
        return 0;

    for (unsigned i = 0; i < count; ++i)
        recsyncbits[i] = B_LITTLE32(recsyncbits[i]);
    ld_game_start_demo(header[0], header[1], header[2], count);
    return count;
}

static bool initializeHeadlessFrontend(const char *assets, const char *userdir, int width, int height, bool polymost)
{
    if (!polymost)
        SDL_SetHintWithPriority(SDL_HINT_VIDEODRIVER, "dummy", SDL_HINT_OVERRIDE);
    if (!initializeContent(assets, userdir))
        return false;
    int const upscale = !polymost && (width < 640 || height < 400) ? 2 : 1;
#ifdef USE_OPENGL
    if (polymost)
        glrendmode = REND_POLYMOST;
#endif
    if (videoSetGameMode(0, width * upscale, height * upscale, polymost ? 32 : 8, upscale) == 0
        && xdim == width && ydim == height
        && videoGetRenderMode() == (polymost ? REND_POLYMOST : REND_CLASSIC))
    {
#ifdef USE_OPENGL
        if (polymost)
            if (auto *window = SDL_GL_GetCurrentWindow())
                SDL_HideWindow(window);
#endif
        return true;
    }
    engineUnInit();
    return false;
}

static void discardPresentation(const int32_t *, size_t) {}

static bool captureFrame(const char *path)
{
    auto *file = fopen(path, "wb");
    if (!file)
        return false;
    std::vector<uint8_t> row(3 * xdim);
    fprintf(file, "P6\n%d %d\n255\n", xdim, ydim);
#ifdef USE_OPENGL
    if (videoGetRenderMode() == REND_POLYMOST)
    {
        std::vector<uint8_t> pixels(size_t(xdim) * ydim * 3);
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glReadPixels(0, 0, xdim, ydim, GL_RGB, GL_UNSIGNED_BYTE, pixels.data());
        glPixelStorei(GL_PACK_ALIGNMENT, 4);
        bool ok = true;
        for (int y = ydim - 1; ok && y >= 0; --y)
            ok = fwrite(pixels.data() + y * row.size(), 1, row.size(), file) == row.size();
        return fclose(file) == 0 && ok;
    }
#endif
    videoBeginDrawing();
    bool ok = frameplace != 0;
    for (int y = 0; ok && y < ydim; ++y)
    {
        auto const *pixels = reinterpret_cast<const uint8_t *>(frameplace + ylookup[y]);
        for (int x = 0; x < xdim; ++x)
        {
            auto const &color = curpalettefaded[pixels[x]];
            row[3*x] = color.r;
            row[3*x+1] = color.g;
            row[3*x+2] = color.b;
        }
        ok = fwrite(row.data(), 1, row.size(), file) == row.size();
    }
    videoEndDrawing();
    return fclose(file) == 0 && ok;
}

static bool captureIndexedFrame(FILE *output)
{
    uint8_t palette[256 * 3];
    for (unsigned i = 0; i < 256; ++i)
    {
        palette[3*i] = curpalettefaded[i].r;
        palette[3*i+1] = curpalettefaded[i].g;
        palette[3*i+2] = curpalettefaded[i].b;
    }

    videoBeginDrawing();
    bool ok = frameplace && bytesperline >= LD_CLASSIC_WIDTH && fputc(0, output) != EOF &&
              fwrite(palette, 1, sizeof(palette), output) == sizeof(palette);
    for (int y = 0; ok && y < LD_CLASSIC_HEIGHT; ++y)
    {
        auto const *row = reinterpret_cast<const uint8_t *>(frameplace + ylookup[y]);
        ok = fwrite(row, 1, LD_CLASSIC_WIDTH, output) == LD_CLASSIC_WIDTH;
    }
    videoEndDrawing();
    return ok;
}

int runHeadlessReplay(int argc, const char *const *argv)
{
    const char *assets = ".", *userdir = "obj/lameduke/gameport-user";
    const char *demoPath = nullptr, *canonical = nullptr, *schedulePath = nullptr;
    const char *capturePath = nullptr;
    const char *presentationPath = nullptr, *framebufferPath = nullptr;
    uint32_t limit = UINT32_MAX;
    uint32_t captureCursor = 0;
    int width = 0, height = 0, smoothratio = -1;
    bool debug = false, polymost = false;
    for (int i = 1; i < argc; ++i)
    {
        auto const *arg = argv[i];
        if (!strcmp(arg, "--headless") || !strcmp(arg, "--classic"))
            continue;
        if (!strcmp(arg, "--polymost"))
        {
            polymost = true;
            continue;
        }
        if (!strcmp(arg, "--original-water"))
        {
            waterreflectionoriginal_19941230 = true;
            continue;
        }
        if (!strcmp(arg, "--debug"))
        {
            debug = true;
            continue;
        }
        if (i + 1 == argc)
        {
            fprintf(stderr, "Missing value for %s\n", arg);
            return 2;
        }
        auto const *value = argv[++i];
        if (!strcmp(arg, "--assets") || !strcmp(arg, "--data"))
            assets = value;
        else if (!strcmp(arg, "--userdir"))
            userdir = value;
        else if (!strcmp(arg, "--demo"))
            demoPath = value;
        else if (!strcmp(arg, "--canonical-out"))
            canonical = value;
        else if (!strcmp(arg, "--schedule-out"))
            schedulePath = value;
        else if (!strcmp(arg, "--resolution"))
        {
            char extra;
            if (sscanf(value, "%dx%d%c", &width, &height, &extra) != 2 ||
                width < 320 || width > MAXXDIM || height < 200 || height > MAXYDIM)
                return 2;
        }
        else if (!strcmp(arg, "--screenshot-at"))
        {
            char *end;
            auto const index = strtoul(value, &end, 10);
            if (end == value || *end || index > 16384 || i + 1 == argc)
                return 2;
            captureCursor = index;
            capturePath = argv[++i];
        }
        else if (!strcmp(arg, "--presentation-out"))
            presentationPath = value;
        else if (!strcmp(arg, "--smoothratio"))
        {
            char *end;
            auto const ratio = strtol(value, &end, 10);
            if (end == value || *end || ratio < 0 || ratio > 65536)
                return 2;
            smoothratio = int(ratio);
        }
        else if (!strcmp(arg, "--framebuffer-out"))
            framebufferPath = value;
        else if (!strcmp(arg, "--steps"))
        {
            char *end;
            errno = 0;
            auto const steps = strtoull(value, &end, 10);
            if (*end || !steps || steps > UINT32_MAX || errno == ERANGE)
                return 2;
            limit = uint32_t(steps);
        }
        else
        {
            fprintf(stderr, "Unknown headless option %s\n", arg);
            return 2;
        }
    }
    if (!demoPath)
    {
        fprintf(stderr, "Use --headless --demo FILE [--assets DIR] [--userdir DIR] "
                        "[--canonical-out FILE] [--schedule-out FILE] [--presentation-out FILE] "
                        "[--steps COUNT] [--debug] [--smoothratio 0..65536] "
                        "[--polymost | --classic --framebuffer-out FILE]\n");
        return 2;
    }
    if (framebufferPath && (polymost || (width && (width != LD_CLASSIC_WIDTH || height != LD_CLASSIC_HEIGHT))))
    {
        fprintf(stderr, "--framebuffer-out requires a 320x200 classic replay.\n");
        return 2;
    }

    auto *demo = fopen(demoPath, "rb");
    if (!demo)
        ld_fatal("Cannot open demo");
    uint8_t header[7];
    if (fread(header, 1, sizeof header, demo) != sizeof header)
        ld_fatal("Invalid demo header");
    auto const count = uint32_t(ld_v5_read_i32(header + 3));
    if (count < 2 || count > 16384 || header[0] > 3 || header[1] > 9)
        ld_fatal("Invalid demo level or input count");
    std::vector<uint8_t> inputLanes(8*count);
    if (fread(inputLanes.data(), 1, inputLanes.size(), demo) != inputLanes.size() ||
        fgetc(demo) != EOF || ferror(demo) || fclose(demo))
        ld_fatal("Invalid demo input extent");

    if (ld_platform_init(assets, userdir, 1) || !readReplaySetup())
        ld_fatal("Cannot initialize replay assets");
    if (!width)
    {
        bool const indexed = !polymost && (presentationPath || framebufferPath);
        width = indexed ? LD_CLASSIC_WIDTH : 640;
        height = indexed ? LD_CLASSIC_HEIGHT : 480;
    }
    if (!initializeHeadlessFrontend(assets, userdir, width, height, polymost))
        ld_fatal("Cannot initialize headless Build frontend");
    if (ld_game_init())
        ld_fatal("Cannot initialize LameDuke");
    ld_sound_set_reference_silent();
    if (debug)
        ud.debug = 1;
    ld_game_start_demo(header[0], header[1], header[2], count);
    ld_game_set_demo_smoothratio(smoothratio);
    if (capturePath || framebufferPath || polymost)
        videoSetPalette(0, 0, 0);

    FILE *schedule = nullptr;
    if (schedulePath)
    {
        schedule = fopen(schedulePath, "wb");
        if (!schedule)
            ld_fatal("Cannot open schedule output");
        fputs("frame\tcursor\ttotalclock\tlockclock\tirq_requests\tirq_entries\n", schedule);
    }
    if (canonical && !canonicalOpen(canonical, count))
        ld_fatal("Cannot open canonical output");
    if (presentationPath && !presentation_open(presentationPath))
        ld_fatal("Cannot open presentation output");
    FILE *framebuffer = nullptr;
    if (framebufferPath)
    {
        framebuffer = fopen(framebufferPath, "wb");
        if (!framebuffer || fwrite("LDFB0002", 1, 8, framebuffer) != 8)
            ld_fatal("Cannot open framebuffer output");
    }

    uint32_t cursor = 0, frames = 0, ticks = 0;
    bool captured = false;
    while (cursor < count-1 && cursor < limit)
    {
        ld_game_demo_iteration();
        while (totalclock > lockclock && cursor < limit)
        {
            if (cursor >= count)
                ld_fatal("Demo drain exceeded stored inputs");
            uint8_t input[8];
            for (unsigned lane = 0; lane < 4; ++lane)
                input[lane] = inputLanes[lane*count + cursor];
            auto const bits = uint32_t(ld_v5_read_i32(inputLanes.data() + 4*count + 4*cursor)) & ~0x180000u;
            for (unsigned byte = 0; byte < 4; ++byte)
                input[4+byte] = uint8_t(bits >> (8*byte));
            ld_game_simulate_step(input);
            if (canonical && !canonicalStep(cursor, input))
                ld_fatal("Cannot write canonical state");
            ++cursor;
        }
        if (cursor >= limit)
            break;
        if (totalclock <= lockclock)
        {
            if (presentationPath)
                renderPresentationTap = presentation_write;
            else if (capturePath || framebuffer)
                renderPresentationTap = discardPresentation;
            RP_WRITE(renderPresentationTap, RP_FRAME, int32_t(frames + 1), int32_t(cursor), totalclock);
            ld_game_render_frame();
            RP_WRITE(renderPresentationTap, RP_PALETTE, curbasepal, curbrightness,
                     palfadergb.r, palfadergb.g, palfadergb.b, uint8_t(palfadedelta));
            RP_WRITE(renderPresentationTap, RP_END);
            renderPresentationTap = nullptr;
            if (framebuffer && !captureIndexedFrame(framebuffer))
                ld_fatal("Cannot write framebuffer output");
            ++frames;
            if (capturePath && cursor >= captureCursor)
            {
                captured = captureFrame(capturePath);
                break;
            }
            if (schedule && fprintf(schedule, "%u\t%u\t%d\t%d\t%u\t%u\n", frames, cursor,
                                    totalclock, lockclock, ticks, ticks) < 0)
                ld_fatal("Cannot write schedule row");
            do
            {
                ld_timer_tick();
                ++ticks;
            } while (totalclock <= lockclock);
        }
    }
    printf("Playback: %u simulation steps (outer limit %u), %u frames, clock %d/%d\n",
           cursor, count-1, frames, totalclock, lockclock);
    bool ok = canonicalClose();
    if (capturePath && !captured)
        ok = false;
    if (!presentation_close())
        ok = false;
    if (framebuffer && fclose(framebuffer))
        ok = false;
    if (schedule && fclose(schedule))
        ok = false;
    engineUnInit();
    return ok ? 0 : 3;
}
} // namespace lameduke
