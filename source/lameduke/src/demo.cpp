#include "game_engine.h"
#include "lameduke.h"
#include "config.h"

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

static bool initializeHeadlessFrontend(const char *assets, const char *userdir, bool capture)
{
    SDL_SetHintWithPriority(SDL_HINT_VIDEODRIVER, "dummy", SDL_HINT_OVERRIDE);
    if (!initializeContent(assets, userdir))
        return false;
    // The shared frontend requires a 640x400 output. Its 2x software mode
    // renders into a native 320x200 indexed surface before scaling.
    if (videoSetGameMode(0, 640, capture ? 400 : 480, 8, capture ? 2 : 1) == 0 &&
        (!capture || (xdim == LD_CLASSIC_WIDTH && ydim == LD_CLASSIC_HEIGHT && videoGetRenderMode() == REND_CLASSIC)))
        return true;
    engineUnInit();
    return false;
}

static bool captureDemoFrame(FILE *output)
{
    // Let the existing view collect overlays and present to SDL's dummy driver.
    // Startup, input simulation, the replay timer and audio remain headless.
    ld_headless = 0;
    ld_game_render_frame();
    ld_headless = 1;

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
    auto const *pixels = reinterpret_cast<const uint8_t *>(frameplace);
    for (int y = 0; ok && y < LD_CLASSIC_HEIGHT; ++y)
        ok = fwrite(pixels + y * bytesperline, 1, LD_CLASSIC_WIDTH, output) == LD_CLASSIC_WIDTH;
    videoEndDrawing();
    return ok;
}

int runHeadlessReplay(int argc, const char *const *argv)
{
    const char *assets = ".", *userdir = "obj/lameduke/gameport-user";
    const char *demoPath = nullptr, *canonical = nullptr, *schedulePath = nullptr, *framebufferPath = nullptr;
    uint32_t limit = UINT32_MAX;
    bool debug = false;
    for (int i = 1; i < argc; ++i)
    {
        auto const *arg = argv[i];
        if (!strcmp(arg, "--headless") || !strcmp(arg, "--classic"))
            continue;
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
                        "[--canonical-out FILE] [--schedule-out FILE] [--steps COUNT] [--debug] "
                        "[--classic --framebuffer-out FILE]\n");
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
    if (!initializeHeadlessFrontend(assets, userdir, framebufferPath != nullptr))
        ld_fatal("Cannot initialize headless Build frontend");
    if (framebufferPath)
    {
        CONFIG_ImportLegacy(assets);
        videoSetPalette(gSetup.brightness, 0, 0);
    }
    if (ld_game_init())
        ld_fatal("Cannot initialize LameDuke");
    ld_sound_set_reference_silent();
    if (debug)
        ud.debug = 1;
    if (framebufferPath)
        ld_headless = 0;
    ld_game_start_demo(header[0], header[1], header[2], count);
    ld_headless = 1;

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
    FILE *framebuffer = nullptr;
    if (framebufferPath)
    {
        framebuffer = fopen(framebufferPath, "wb");
        if (!framebuffer || fwrite("LDFB0002", 1, 8, framebuffer) != 8)
            ld_fatal("Cannot open framebuffer output");
    }

    uint32_t cursor = 0, frames = 0, ticks = 0;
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
            if (framebuffer)
            {
                if (!captureDemoFrame(framebuffer))
                    ld_fatal("Cannot write framebuffer output");
            }
            else
                ld_game_render_frame();
            ++frames;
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
    if (framebuffer && fclose(framebuffer))
        ok = false;
    if (schedule && fclose(schedule))
        ok = false;
    engineUnInit();
    return ok ? 0 : 3;
}
} // namespace lameduke
