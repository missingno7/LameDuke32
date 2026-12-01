#include "game_engine.h"
#include "config.h"
#include "demo.h"
#include "osd.h"
#include "palette.h"
#include "presentation_writer.h"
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
extern player_struct ps[];
extern int32_t reccnt, recstat;
extern uint32_t syncbits[], recsyncbits[];
extern signed char recsyncvel[], recsyncsvel[], recsyncangvel[];
extern unsigned char recsynctics[];
extern const char *userMapFile;
bool canonicalOpen(const char *path, uint32_t count);
bool canonicalStep(uint32_t cursor, const uint8_t input[8]);
bool canonicalClose();

namespace
{
char recordingName[BMAX_PATH];
bool recordOnEntry;
uint8_t recordingLevel[3];

bool chooseRecordingName()
{
    auto const *profile = CONFIG_UserDirectory();
    for (int i = 0; i < 10000; ++i)
    {
        char name[32], path[BMAX_PATH];
        if (i == 0)
            Bstrcpy(name, "recorded.dmo");
        else
            Bsnprintf(name, sizeof(name), "recorded-%03d.dmo", i);
        if (unsigned(Bsnprintf(path, sizeof(path), "%s/%s", profile, name)) >= sizeof(path))
            return false;
        struct Bstat status;
        if (Bstat(path, &status) == 0)
            continue;
        if (errno != ENOENT)
            return false;
        Bstrcpy(recordingName, name);
        return true;
    }
    return false;
}

int recordDemo(osdcmdptr_t command)
{
    if (command->numparms > 1)
        return OSDCMD_SHOWHELP;
    if (recstat == 1)
    {
        OSD_Printf("A demo is already recording. Use stopdemo first.\n");
        return OSDCMD_OK;
    }

    if (command->numparms)
    {
        auto const *name = command->parms[0];
        size_t const length = Bstrlen(name);
        if (length <= 4 || length >= sizeof(recordingName) - 5 ||
            Bstrcasecmp(name + length - 4, ".dmo") || strspn(name, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-.") != length ||
            !Bstrncasecmp(name, "mydemo_", 7))
            return OSDCMD_SHOWHELP;
        Bstrcpy(recordingName, name);
    }
    else if (!chooseRecordingName())
    {
        OSD_Printf("Could not find a free demo name in the user directory.\n");
        return OSDCMD_OK;
    }
    OSD_Printf("Demo recording armed as %s for the next new game on a shipped map.\n", recordingName);
    return OSDCMD_OK;
}

int stopDemo(osdcmdptr_t command)
{
    if (command->numparms)
        return OSDCMD_SHOWHELP;
    ld_demo_end_level();
    recordingName[0] = 0;
    recordOnEntry = false;
    return OSDCMD_OK;
}
}

void ld_demo_register_commands()
{
    OSD_RegisterFunction("recorddemo", "recorddemo [NAME.dmo]: record the next new game", recordDemo);
    OSD_RegisterFunction("stopdemo", "stopdemo: finish or cancel demo recording", stopDemo);
}

void ld_demo_new_game()
{
    recordOnEntry = recordingName[0] && !userMapFile;
}

void ld_demo_entered_level()
{
    if (!recordOnEntry)
        return;
    recordOnEntry = false;
    if (ud.debug)
    {
        OSD_Printf("Native demos require debug mode off. Recording remains armed.\n");
        return;
    }
    recordingLevel[0] = ps[0].volume;
    recordingLevel[1] = ps[0].level;
    recordingLevel[2] = ps[0].skill;
    reccnt = 0;
    recstat = 1;
    OSD_Printf("Recording %s. Use stopdemo to finish.\n", recordingName);
}

void ld_demo_before_tick()
{
    // Menus can advance wall, lava and HUD effects while the command clock is stopped.
    bool const opensMenu = (syncbits[0] & SB_ESCAPE) && ps[0].newowner == -1;
    if (recstat == 1 && (ud.debug || opensMenu || (syncbits[0] & (SB_PAUSE | SB_ENLARGE_VIEW | SB_SHRINK_VIEW))))
        ld_demo_end_level();
}

void ld_demo_after_tick()
{
    if (recstat == 1 && reccnt >= 16383)
        ld_demo_end_level();
}

/* Original closedemowrite uses the arrays populated by record(), in this wire
 * order. Keep the final sentinel row expected by both existing demo readers. */
void closedemowrite()
{
    if (!reccnt)
        return;

    char temporary[BMAX_PATH];
    Bsnprintf(temporary, sizeof(temporary), "%s.tmp", recordingName);
    int const fd = ld_open(temporary, O_WRONLY | O_CREAT | O_EXCL | O_BINARY, S_IREAD | S_IWRITE);
    if (fd < 0)
    {
        OSD_Printf("Could not create %s.\n", temporary);
        return;
    }
    auto *file = fdopen(fd, "wb");
    if (!file)
    {
        close(fd);
        ld_unlink(temporary);
        OSD_Printf("Could not open %s.\n", temporary);
        return;
    }

    int const count = reccnt + 1;
    recsyncvel[reccnt] = recsyncsvel[reccnt] = recsyncangvel[reccnt] = 0;
    recsynctics[reccnt] = 4;
    recsyncbits[reccnt] = 0;
    uint32_t const wireCount = B_LITTLE32(count);
    for (int i = 0; i < reccnt; ++i)
        recsyncbits[i] = B_LITTLE32(recsyncbits[i]);

    bool const written = fwrite(recordingLevel, 1, sizeof(recordingLevel), file) == sizeof(recordingLevel) &&
        fwrite(&wireCount, sizeof(wireCount), 1, file) == 1 &&
        fwrite(recsyncvel, 1, count, file) == size_t(count) &&
        fwrite(recsyncsvel, 1, count, file) == size_t(count) &&
        fwrite(recsyncangvel, 1, count, file) == size_t(count) &&
        fwrite(recsynctics, 1, count, file) == size_t(count) &&
        fwrite(recsyncbits, sizeof(*recsyncbits), count, file) == size_t(count);
    bool const closed = fclose(file) == 0;

    char source[BMAX_PATH];
    auto const *path = ld_read_path(temporary);
    if (path)
        Bstrncpyz(source, path, sizeof(source));
    auto const *profile = CONFIG_UserDirectory();
    char destination[BMAX_PATH];
    int const length = Bsnprintf(destination, sizeof(destination), "%s/%s", profile, recordingName);
    if (written && closed && path && unsigned(length) < sizeof(destination) && publishFile(source, destination, false))
        OSD_Printf("Recorded %d commands to %s.\n", reccnt, recordingName);
    else
    {
        ld_unlink(temporary);
        OSD_Printf("Could not write %s. Use a new demo name.\n", recordingName);
    }
}

void ld_demo_end_level()
{
    if (recstat != 1)
        return;
    closedemowrite();
    recstat = reccnt = 0;
    recordingName[0] = 0;
}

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
#ifdef SDL_HINT_VIDEODRIVER
        SDL_SetHintWithPriority(SDL_HINT_VIDEODRIVER, "dummy", SDL_HINT_OVERRIDE);
#else
        SDL_setenv("SDL_VIDEODRIVER", "dummy", 1);
#endif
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
    int debug = -1;
    bool polymost = false;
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
        if (!strcmp(arg, "--debug") || !strcmp(arg, "--no-debug"))
        {
            debug = !strcmp(arg, "--debug");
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
                        "[--steps COUNT] [--debug | --no-debug] [--smoothratio 0..65536] "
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
    if (debug >= 0)
        ud.debug = debug;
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
