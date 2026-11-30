/* Bootstrap CLI: the simulation and rasterizer stay in their historical units. */
#include "ld_platform.h"
#include "ld_audio.h"
#include "ld_game.h"
#include "ld_render_effects.h"
#include "ld_validation.h"
#include "ld_runtime.h"
#include "timer_counter.h"
#include "records.h"
#include "../../presentation_writer.h"
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <inttypes.h>
#include <errno.h>
#include <math.h>

int ld_sound_enabled;
static uint32_t diagnostic_cursor;
extern long totalclock, lockclock, reccnt, recstat;
extern short numsectors, numwalls, numextras;
extern struct player_struct ps[17];
extern struct user_defs ud;
extern void ld_audio_shutdown(void);
extern void write_userdefs(void);
extern void ld_reference_export_palette(void);

static void shutdown_application(void)
{
    if (ld_runtime_ready()) ld_audio_shutdown();
    ld_platform_shutdown();
    ld_runtime_shutdown();
}

static uint32_t read_u32(const unsigned char *p)
{ return (uint32_t)p[0] | (uint32_t)p[1]<<8 | (uint32_t)p[2]<<16 | (uint32_t)p[3]<<24; }

static void pace_demo(uint64_t origin, uint64_t frequency, uint32_t ticks)
{
    do {
        uint64_t now = timerGetPerformanceCounter();
        if ((double)(now-origin)*ld_timer_hz() >=
            (double)ticks*frequency) break;
        ld_sleep(1);
    } while (!ld_quit_requested());
}

static LONG WINAPI crash_report(EXCEPTION_POINTERS *exception)
{
    fprintf(stderr, "LameDuke32 native fault 0x%08lx at %p (cursor %u clocks %ld/%ld)\n",
            exception->ExceptionRecord->ExceptionCode,
            exception->ExceptionRecord->ExceptionAddress, diagnostic_cursor, totalclock, lockclock);
    {
        const unsigned char *image = (const unsigned char *)GetModuleHandleA(NULL);
        const IMAGE_DOS_HEADER *dos = (const IMAGE_DOS_HEADER *)image;
        const IMAGE_NT_HEADERS *nt = (const IMAGE_NT_HEADERS *)(image + dos->e_lfanew);
        uintptr_t rva = (uintptr_t)exception->ExceptionRecord->ExceptionAddress - (uintptr_t)image;
        fprintf(stderr, "Image-relative address 0x%" PRIxPTR " (addr2line address 0x%" PRIxPTR ")\n",
                rva, rva + (uintptr_t)nt->OptionalHeader.ImageBase);
    }
    if (exception->ExceptionRecord->NumberParameters >= 2)
        fprintf(stderr, "Access %s at %p\n",
            exception->ExceptionRecord->ExceptionInformation[0] ? "write" : "read",
            (void *)exception->ExceptionRecord->ExceptionInformation[1]);
    /* Keep completed state/schedule records available for a failing replay. */
    fflush(NULL);
    return EXCEPTION_EXECUTE_HANDLER;
}

static int parse_present_count(const char *text, unsigned *count)
{
    char *end;
    errno = 0;
    unsigned long value = strtoul(text, &end, 10);
    if (*text < '0' || *text > '9' || *end || errno || value > UINT_MAX)
        return 0;
    *count = (unsigned)value;
    return 1;
}

static int parse_resolution(const char *text, unsigned *width, unsigned *height)
{
    char *end;
    errno = 0;
    unsigned long w = strtoul(text, &end, 10);
    if (*text < '0' || *text > '9' || (*end != 'x' && *end != 'X'))
        return 0;
    text = end + 1;
    unsigned long h = strtoul(text, &end, 10);
    if (*text < '0' || *text > '9' || *end || errno ||
        w < 2 || h < 2 || w > LD_MAX_RENDER_DIMENSION || h > LD_MAX_RENDER_DIMENSION)
        return 0;
    *width = (unsigned)w;
    *height = (unsigned)h;
    return 1;
}

static int parse_present_window(const char *text, ld_view_window *window)
{
    long values[4];
    for (unsigned i = 0; i < 4; ++i) {
        char *end;
        if (*text < '0' || *text > '9')
            return 0;
        values[i] = strtol(text, &end, 10);
        if (*end != (i == 3 ? '\0' : ','))
            return 0;
        text = end + 1;
    }
    if (values[0] >= values[2] || values[1] > values[3] || values[2] >= LD_CLASSIC_WIDTH || values[3] >= LD_CLASSIC_HEIGHT)
        return 0;
    *window = (ld_view_window){values[0], values[1], values[2], values[3]};
    return 1;
}

static void usage(void)
{
    puts("LameDuke32 - December 1994 native software bootstrap (Windows x86/x64)\n"
         "Usage: lameduke32 --data DIR [--demo FILE | --load-map MAP]\n"
         "  --headless             Render offscreen; preserve rendering side effects\n"
         "  --state-out FILE       Export each demo simulation return for comparison\n"
         "  --canonical-out FILE   Export address-free state at each demo simulation return\n"
         "  --provenance-out FILE  Export CON and actor tags alongside --state-out\n"
         "  --schedule-out FILE    Export controlled frame/clock cadence\n"
         "  --presentation-out FILE Export semantic draw records for headless replay\n"
         "  --framebuffer-out FILE Export every 320x200 headless demo framebuffer and palette\n"
         "  --verify-render-replay Replay each headless demo frame's effects without drawing\n"
         "  --verify-render-purity Check two presentations per headless demo frame\n"
         "  --verify-visibility   Compare logical and classic visibility at the reference window\n"
         "  --resolution WxH       Native indexed render size (default 320x200)\n"
         "  --fov DEG              Horizontal FOV at 4:3 (default 90 degrees)\n"
         "  --screenshot-at N FILE.ppm  Save the first demo frame at or after command cursor N\n"
         "  --original-water       Use the original tile-572 reflection exactly (horizon-fixed scan)\n"
         "  --present-extra N     Draw N additional presentations per logical frame\n"
         "  --present-skip K      Present every K-th logical frame\n"
         "  --present-window X1,Y1,X2,Y2  Override the 320x200 presentation window\n"
         "  --userdir DIR          Writable settings/save overlay (default obj/lameduke/user)\n"
         "  --validate-map         Load/render the selected map, then exit\n"
         "  --steps N              Limit demo steps or live frames for a smoke test\n"
         "  --screenshot FILE.ppm  Save the final framebuffer (including the map view)\n"
         "  --sound                Enable native VOC and MIDI audio\n"
         "  --debug                Original /d behavior (used by DOS comparison captures)\n"
         "  --trace                Log simulation/render boundaries to stderr\n"
         "  --help                 Show this help\n"
         "With no map or demo override, run the original attract demos and menus.\n"
         "Demo validation uses controlled historical 120 Hz timer pulses at frame return.");
}

int main(int argc, char **argv)
{
    const char *data = ".", *userdir = "obj/lameduke/user", *demo_path = NULL;
    const char *state_path = NULL, *map = NULL, *screenshot = NULL, *schedule_path = NULL;
    const char *canonical_path = NULL, *provenance_path = NULL, *presentation_path = NULL;
    const char *framebuffer_path = NULL;
    int headless = 0, validate_map = 0, debug = 0, trace = 0, result = 0;
    unsigned render_proofs = 0, present_extra = 0, present_skip = 1;
    ld_view_window present_window;
    int has_present_window = 0;
    unsigned render_width = LD_CLASSIC_WIDTH, render_height = LD_CLASSIC_HEIGHT;
    double fov = 90.0;
    unsigned screenshot_cursor = 0;
    const char *cursor_screenshot = NULL;
    int cursor_saved = 0;
    uint32_t limit = UINT32_MAX, cursor = 0, frames = 0, ticks = 0;
    unsigned char *demo = NULL; uint32_t count = 0;
    uint8_t map_episode = 0, map_level = 0;
    FILE *schedule = NULL, *framebuffer = NULL;
    SetUnhandledExceptionFilter(crash_report);
    setvbuf(stdout, NULL, _IONBF, 0);
    setvbuf(stderr, NULL, _IONBF, 0);
    for (int i = 1; i < argc; ++i) {
        const char *arg = argv[i];
        if (!strcmp(arg, "--help") || !strcmp(arg, "-h")) { usage(); return 0; }
        if (!strcmp(arg, "--headless")) { headless = 1; continue; }
        if (!strcmp(arg, "--validate-map")) { validate_map = 1; continue; }
        if (!strcmp(arg, "--sound")) { ld_sound_enabled = 1; continue; }
        if (!strcmp(arg, "--debug")) { debug = 1; continue; }
        if (!strcmp(arg, "--trace")) { trace = 1; continue; }
        if (!strcmp(arg, "--verify-render-replay")) { render_proofs |= LDV_RENDER_REPLAY; continue; }
        if (!strcmp(arg, "--verify-render-purity")) { render_proofs |= LDV_RENDER_PURITY; continue; }
        if (!strcmp(arg, "--verify-visibility")) { render_proofs |= LDV_RENDER_VISIBILITY; continue; }
        if (!strcmp(arg, "--original-water")) { extern int ld_water_original; ld_water_original = 1; continue; }
        if (i+1 >= argc) { fprintf(stderr, "Missing value for %s\n", arg); return 2; }
        if (!strcmp(arg, "--data")) data = argv[++i];
        else if (!strcmp(arg, "--userdir")) userdir = argv[++i];
        else if (!strcmp(arg, "--demo")) demo_path = argv[++i];
        else if (!strcmp(arg, "--load-map")) map = argv[++i];
        else if (!strcmp(arg, "--state-out")) state_path = argv[++i];
        else if (!strcmp(arg, "--canonical-out")) canonical_path = argv[++i];
        else if (!strcmp(arg, "--provenance-out")) provenance_path = argv[++i];
        else if (!strcmp(arg, "--schedule-out")) schedule_path = argv[++i];
        else if (!strcmp(arg, "--presentation-out")) presentation_path = argv[++i];
        else if (!strcmp(arg, "--framebuffer-out")) framebuffer_path = argv[++i];
        else if (!strcmp(arg, "--screenshot")) screenshot = argv[++i];
        else if (!strcmp(arg, "--resolution")) {
            if (!parse_resolution(argv[++i], &render_width, &render_height)) {
                fprintf(stderr, "Invalid --resolution. Width and height must be from 2 to %d.\n",
                        LD_MAX_RENDER_DIMENSION);
                return 2;
            }
        } else if (!strcmp(arg, "--fov")) {
            char *end;
            const char *value = argv[++i];
            fov = strtod(value, &end);
            if (end == value || *end || !isfinite(fov) || fov < 30.0 || fov > 150.0) {
                fprintf(stderr, "Invalid --fov. Use 30 to 150 degrees.\n");
                return 2;
            }
        } else if (!strcmp(arg, "--screenshot-at")) {
            if (i + 2 >= argc || !parse_present_count(argv[++i], &screenshot_cursor)) {
                fprintf(stderr, "Use --screenshot-at CURSOR FILE.ppm.\n");
                return 2;
            }
            cursor_screenshot = argv[++i];
        } else if (!strcmp(arg, "--present-extra")) {
            if (!parse_present_count(argv[++i], &present_extra)) {
                fprintf(stderr, "Invalid --present-extra\n");
                return 2;
            }
        } else if (!strcmp(arg, "--present-skip")) {
            if (!parse_present_count(argv[++i], &present_skip) || !present_skip) {
                fprintf(stderr, "Invalid --present-skip\n");
                return 2;
            }
        } else if (!strcmp(arg, "--present-window")) {
            if (!parse_present_window(argv[++i], &present_window)) {
                fprintf(stderr, "Invalid --present-window\n");
                return 2;
            }
            has_present_window = 1;
        } else if (!strcmp(arg, "--steps")) {
            char *end; unsigned long number = strtoul(argv[++i], &end, 10);
            if (*end || !number || number > UINT32_MAX) { fprintf(stderr, "Invalid --steps\n"); return 2; }
            limit = (uint32_t)number;
        } else { fprintf(stderr, "Unknown option: %s\n", arg); return 2; }
    }
    int export_state = state_path || canonical_path;
    if ((map && demo_path) || (export_state && !demo_path) || (provenance_path && !state_path) ||
        (validate_map && !map)) {
        fprintf(stderr, "Use state outputs with --demo, --provenance-out with --state-out, "
                        "and --validate-map with --load-map.\n"); return 2;
    }
    if (cursor_screenshot && (!demo_path || present_skip != 1)) {
        fprintf(stderr, "--screenshot-at requires --demo with every frame presented.\n");
        return 2;
    }
    if ((presentation_path || framebuffer_path) &&
        (!headless || !demo_path || (presentation_path && render_proofs) || present_extra ||
         present_skip != 1 || has_present_window || fov != 90.0 ||
         render_width != LD_CLASSIC_WIDTH || render_height != LD_CLASSIC_HEIGHT)) {
        fprintf(stderr, "Capture exports require a default classic headless demo presentation.\n");
        return 2;
    }
    if ((render_proofs & LDV_RENDER_VISIBILITY) &&
        (render_width != LD_CLASSIC_WIDTH || render_height != LD_CLASSIC_HEIGHT || fov != 90.0)) {
        fprintf(stderr, "--verify-visibility requires the classic target and FOV.\n");
        return 2;
    }
    if (render_proofs && (!demo_path || !headless || ld_sound_enabled)) {
        fprintf(stderr, "Render proofs require --headless --demo with native audio disabled.\n");
        return 2;
    }
    ld_video_configure(render_width, render_height);
    ld_render_configure_fov(fov);
    ld_view_configure_presentation(present_extra, present_skip, has_present_window ? &present_window : NULL);
    ld_runtime_init();
    if (atexit(shutdown_application)) {
        ld_runtime_shutdown();
        return 3;
    }
    if (ld_platform_init(data, userdir, headless)) ld_fatal("cannot initialize native paths");
    if (demo_path) {
        long length; FILE *file = fopen(demo_path, "rb");
        if (!file) ld_fatal("cannot open demo");
        if (fseek(file, 0, SEEK_END) || (length = ftell(file)) < 7 || fseek(file, 0, SEEK_SET))
            ld_fatal("invalid demo file extent");
        demo = malloc((size_t)length);
        if (!demo || fread(demo, 1, length, file) != (size_t)length) ld_fatal("cannot read demo");
        fclose(file); count = read_u32(demo+3);
        if (count < 2 || count > 16384 || (uint64_t)length != 7ull+8ull*count)
            ld_fatal("invalid demo length/count");
        if (demo[0] > 3 || demo[1] > 9) ld_fatal("unsupported demo level selection");
        printf("Demo: %u stored inputs; original outer playback limit %u\n", count, count-1);
    }
    if (map) {
        const char *basename = map;
        char legacy_name[] = "L1.MAP";
        for (const char *p = map; *p; ++p)
            if (*p == '/' || *p == '\\') basename = p+1;
        unsigned episode_letter = (unsigned char)basename[0];
        unsigned char version[4]; FILE *file = fopen(map, "rb");
        if (!file || fread(version, 1, 4, file) != 4) ld_fatal("cannot read selected map");
        fclose(file);
        if (read_u32(version) != 5) ld_fatal("selected map is not version 5");
        /* Preserve the original episode/level selection for shipped names.
         * WAR/custom names use the reconstruction's private L1 alias route. */
        if (episode_letter >= 'l' && episode_letter <= 'o') episode_letter -= 'a'-'A';
        if (strlen(basename) == 6 && (episode_letter >= 'L' && episode_letter <= 'O') &&
            basename[1] >= '1' && basename[1] <= '9' && !_stricmp(basename+2, ".MAP")) {
            map_episode = (uint8_t)(episode_letter-'L'); map_level = (uint8_t)(basename[1]-'1');
            legacy_name[0] = (char)episode_letter; legacy_name[1] = basename[1];
        }
        ld_set_map_alias(map, legacy_name);
    }
    puts("Initializing historical game, CON, ART, tables and renderer...");
    ld_game_init();
    /* The DOS reference captures ran without a sound device: no voice was
     * ever allocated, while the recorded SoundToggle byte stays as captured. */
    if (headless && demo) ld_sound_set_reference_silent();
    if (debug) ud.debug = 1;
    ld_timer_stop();
    if (demo) ld_game_start_demo(demo[0], demo[1], demo[2], count);
    else if (map) {
        ld_game_start_demo(map_episode, map_level, 1, 0);
        if (!validate_map) { ps[0].gm = MODE_GAME; recstat = 0; }
    } else {
        ld_game_begin_attract();
        puts("Starting original attract demos and menus...");
    }
    if (demo || map)
        printf("Loaded: %d sectors, %d walls, %d extras\n", numsectors, numwalls, numextras);
    if (export_state && !ldv_open(state_path, canonical_path, provenance_path, demo_path))
        ld_fatal("cannot open state output");
    if (render_proofs && !ldv_render_proof_open(render_proofs))
        ld_fatal("cannot initialize render proofs");
    if (presentation_path && !presentation_open(presentation_path))
        ld_fatal("cannot open presentation output");
    if (schedule_path) {
        schedule = fopen(schedule_path, "wb");
        if (!schedule) ld_fatal("cannot open schedule output");
        fprintf(schedule, "frame\tcursor\ttotalclock\tlockclock\tirq_requests\tirq_entries\n");
    }
    if (framebuffer_path) {
        framebuffer = fopen(framebuffer_path, "wb");
        if (!framebuffer || fwrite("LDFB0002", 1, 8, framebuffer) != 8)
            ld_fatal("cannot open framebuffer output");
    }
    if (validate_map) ld_game_render_frame();
    else if (demo) {
        uint64_t playback_frequency = timerGetPerformanceFrequency();
        uint64_t playback_origin = timerGetPerformanceCounter();
        /* Original attract loop: drain due inputs, render only while the
         * simulation is caught up, then deliver historical ISR pulses at the
         * logical frame return until totalclock > lockclock. Zero-tic inputs
         * may share a logical frame. */
        while (cursor < count-1 && cursor < limit && !ld_quit_requested()) {
            ld_game_demo_iteration();
            while (totalclock > lockclock && cursor < limit) {
                unsigned char input[8]; uint32_t bits;
                diagnostic_cursor = cursor;
                /* The original tests N-1 only in the outer loop. A zero-tic
                 * final input can consume the last stored record as well. */
                if (cursor >= count) ld_fatal("demo drain exceeded stored inputs");
                for (uint32_t lane=0; lane<4; ++lane) input[lane] = demo[7+lane*count+cursor];
                bits = read_u32(demo+7+4*count+4*cursor) & ~UINT32_C(0x180000);
                for (unsigned lane=0; lane<4; ++lane) input[4+lane] = (uint8_t)(bits>>(lane*8));
                if (trace) fprintf(stderr, "simulate %u clock %ld/%ld\n", cursor, totalclock, lockclock);
                ld_game_simulate_step(input);
                if (trace) fprintf(stderr, "returned %u clock %ld/%ld\n", cursor, totalclock, lockclock);
                if (export_state && !ldv_step(cursor, input)) ld_fatal("state export/input verification failed");
                ++cursor;
            }
            if (cursor >= limit) break;
            if (totalclock <= lockclock) {
                if (trace) fprintf(stderr, "render %u clock %ld/%ld\n", cursor, totalclock, lockclock);
                if (framebuffer) ld_capture_frame_begin(1);
                if (render_proofs) {
                    if (!ldv_render_proof_frame(ld_game_render_frame, cursor))
                        ld_fatal("render effects proof failed");
                } else {
                    if (presentation_path)
                        renderPresentationTap = presentation_write;
                    RP_WRITE(renderPresentationTap, RP_FRAME, frames + 1, cursor, totalclock);
                    ld_game_render_frame();
                    if (renderPresentationTap)
                        ld_reference_export_palette();
                    RP_WRITE(renderPresentationTap, RP_END);
                    renderPresentationTap = NULL;
                }
                if (framebuffer && ld_write_indexed_frame(framebuffer))
                    ld_fatal("cannot write framebuffer output");
                if (cursor_screenshot && !cursor_saved && cursor >= screenshot_cursor) {
                    if (ld_save_screenshot(cursor_screenshot))
                        ld_fatal("cannot write cursor screenshot");
                    cursor_saved = 1;
                    printf("Screenshot: cursor %u\n", cursor);
                }
                ++frames;
                if (trace) fprintf(stderr, "rendered %u\n", cursor);
                if (schedule) fprintf(schedule, "%u\t%u\t%ld\t%ld\t%u\t%u\n", frames, cursor, totalclock, lockclock, ticks, ticks);
                do {
                    /* Actual native audio has no DOS TaskMan BIOS-chain rate.
                     * Keep audible replay at one game tic per 120 Hz pulse;
                     * silent DOS validation still calls its original ISR. */
                    if (!headless) ld_game_timer_tick();
                    else ld_timer_tick();
                    ++ticks;
                } while (totalclock <= lockclock);
                if (!headless) pace_demo(playback_origin, playback_frequency, ticks);
            }
        }
        printf("Playback: %u simulation steps (outer limit %u), %u frames, clock %ld/%ld\n", cursor, count-1, frames, totalclock, lockclock);
    } else {
        uint64_t live_frequency = timerGetPerformanceFrequency();
        uint64_t live_origin = timerGetPerformanceCounter(), live_end;
        if (!ld_live_script_enabled)
            ld_timer_start_live();
        while (!ld_quit_requested() && !(ps[0].gm & MODE_END) && frames < limit) {
            int attract = ld_game_attract_active();
            diagnostic_cursor = frames;
            if (attract ? ld_game_attract_frame() : ld_game_live_frame()) {
                ++frames;
                if (trace) fprintf(stderr, "%s %u clock %ld/%ld mode %u episode %u level %u\n",
                    attract ? "attract" : "live", frames, totalclock, lockclock,
                    (unsigned)ps[0].gm, (unsigned)ps[0].volume, (unsigned)ps[0].level);
            }
            ld_sleep(1);
        }
        ld_timer_stop();
        live_end = timerGetPerformanceCounter();
        printf("%s: %u frames, clock %ld/%ld, %.3f seconds\n", map ? "Live" : "Session",
               frames, totalclock, lockclock,
               (double)(live_end-live_origin)/live_frequency);
    }
    if (export_state && !ldv_close()) result = 3;
    if (!presentation_close()) result = 3;
    if (render_proofs) ldv_render_proof_close();
    if (schedule && fclose(schedule)) result = 3;
    if (framebuffer && fclose(framebuffer)) result = 3;
    if (cursor_screenshot && !cursor_saved) {
        fprintf(stderr, "Playback did not present the requested screenshot cursor.\n");
        result = 3;
    }
    if (screenshot && ld_save_screenshot(screenshot)) { fprintf(stderr, "Cannot write screenshot\n"); result = 3; }
    if (!demo && !validate_map) write_userdefs();
    free(demo);
    return result;
}
