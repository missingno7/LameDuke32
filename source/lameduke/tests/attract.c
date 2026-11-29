/* Contract tests for the incremental original-demo attract adapter. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "build_v5.h"
#include "ld_game.h"

struct player_struct ps[17];
volatile unsigned char keystatus[256];
signed char recsyncvel[16384], recsyncsvel[16384], recsyncangvel[16384];
unsigned long recsyncbits[16384];
unsigned char recsynctics[16384];
long reccnt, recstat, totalclock, lockclock;
short myconnectindex;

static long configured_count[8];
static unsigned char configured_tics[8][8];
static unsigned char opened[64];
static unsigned open_count, enter_count, iteration_count, simulation_count, render_count, pump_count;
static unsigned char entered_mode[64];
static unsigned char captured_inputs[64][8];
static int render_mode = -1;

static void fail(const char *message)
{
    fprintf(stderr, "attract adapter: %s\n", message);
    exit(1);
}

static void check(int condition, const char *message)
{
    if (!condition) fail(message);
}

void ld_pump_events(void) { ++pump_count; }

void opendemoread(unsigned char slot)
{
    unsigned i;
    check(open_count < sizeof(opened), "open log overflow");
    opened[open_count++] = slot;
    reccnt = configured_count[slot];
    memset(recsyncvel, 0, sizeof(recsyncvel));
    memset(recsyncsvel, 0, sizeof(recsyncsvel));
    memset(recsyncangvel, 0, sizeof(recsyncangvel));
    memset(recsyncbits, 0, sizeof(recsyncbits));
    memset(recsynctics, 0, sizeof(recsynctics));
    for (i = 0; i < (unsigned)reccnt && i < 8; ++i) {
        recsyncvel[i] = (signed char)(10 + i);
        recsyncsvel[i] = (signed char)(20 + i);
        recsyncangvel[i] = (signed char)(30 + i);
        recsyncbits[i] = 0x12345600UL + i;
        recsynctics[i] = configured_tics[slot][i];
    }
}

void enterlevel(unsigned char mode)
{
    check(enter_count < sizeof(entered_mode), "enter log overflow");
    entered_mode[enter_count++] = mode;
    totalclock = lockclock = 0;
    ps[myconnectindex].gm = mode;
}

void ld_game_demo_iteration(void) { ++iteration_count; }

void ld_game_simulate_step(const uint8_t input[8])
{
    unsigned i;
    check(simulation_count < sizeof(captured_inputs) / sizeof(captured_inputs[0]),
          "simulation log overflow");
    for (i = 0; i < 8; ++i)
        captured_inputs[simulation_count][i] = input[i];
    lockclock += input[3];
    ++simulation_count;
}

void ld_game_render_frame(void)
{
    ++render_count;
    if (render_mode >= 0)
        ps[myconnectindex].gm = render_mode;
}

static void reset_logs(void)
{
    open_count = enter_count = iteration_count = simulation_count = render_count = pump_count = 0;
    memset(opened, 0, sizeof(opened));
    memset(entered_mode, 0, sizeof(entered_mode));
    memset(captured_inputs, 0, sizeof(captured_inputs));
    render_mode = -1;
}

static void configure_demo(unsigned char slot, long count, unsigned char a, unsigned char b,
                           unsigned char c)
{
    configured_count[slot] = count;
    configured_tics[slot][0] = a;
    configured_tics[slot][1] = b;
    configured_tics[slot][2] = c;
    for (unsigned i = 3; i < 8; ++i)
        configured_tics[slot][i] = 1;
}

int main(void)
{
    unsigned before;
    static const unsigned char expected_next[] = {2,3,4,5,6,7,0,1};

    myconnectindex = 0;
    configure_demo(1, 3, 1, 0, 1);
    configure_demo(2, 4, 1, 1, 1);
    for (unsigned i = 0; i < 8; ++i)
        configure_demo((unsigned char)i, 4, 1, 1, 1);
    configure_demo(1, 3, 1, 0, 1);

    reset_logs();
    ld_game_begin_attract();
    check(open_count == 1 && opened[0] == 1, "attract did not begin with demo 1");
    check(enter_count == 1 && entered_mode[0] == MODE_DEMO,
          "demo did not enter through original MODE_DEMO level setup");
    check(recstat == 2 && reccnt == 2, "replay recording state or N-1 outer count differs");
    check(ld_game_attract_active(), "begin did not mark attract active");

    check(ld_game_attract_frame() == 1, "initial attract frame was not presented immediately");
    check(iteration_count == 1 && render_count == 1 && simulation_count == 0,
          "initial outer iteration call order is wrong");
    before = iteration_count + render_count + simulation_count;
    check(ld_game_attract_frame() == 0, "same-clock poll presented another frame");
    check(pump_count == 1 && before == iteration_count + render_count + simulation_count,
          "waiting poll did game work instead of pumping events only");

    totalclock = 1;
    check(ld_game_attract_frame() == 1, "first due demo frame was not presented");
    check(simulation_count == 1 && captured_inputs[0][0] == 10 &&
          captured_inputs[0][1] == 20 && captured_inputs[0][2] == 30 &&
          captured_inputs[0][3] == 1 && captured_inputs[0][4] == 0 &&
          captured_inputs[0][5] == 0x56 && captured_inputs[0][6] == 0x34 &&
          captured_inputs[0][7] == 0x12,
          "recorded eight-byte input was not forwarded unchanged");

    totalclock = 2;
    check(ld_game_attract_frame() == 1, "zero-tic catch-up failed to render at the caught-up clock");
    check(simulation_count == 3 && captured_inputs[1][3] == 0 && captured_inputs[2][3] == 1,
          "inner catch-up did not drain through the final stored input");
    check(reccnt == 2 && ld_game_attract_active(), "N-1 global count was not retained for playback");

    totalclock = 2;
    before = open_count;
    check(ld_game_attract_frame() == 0 && open_count == before,
          "demo advanced before a real clock tic after presentation");
    totalclock = 3;
    check(ld_game_attract_frame() == 1 && opened[open_count-1] == 2,
          "attract did not advance to demo 2 after the final outer iteration");

    reset_logs();
    for (unsigned i = 1; i < 8; ++i)
        configure_demo((unsigned char)i, 4, 1, 1, 1);
    configure_demo(0, 4, 1, 1, 1);
    ld_game_begin_attract();
    render_mode = MODE_GAME | MODE_DEMO;
    check(ld_game_attract_frame() == 1, "initial demo selection did not present");
    check(open_count == 1, "demo reload occurred before the next clock tic");
    for (unsigned i = 0; i < sizeof(expected_next); ++i) {
        render_mode = MODE_GAME | MODE_DEMO; /* Original menu's Demo selection. */
        totalclock = 1;
        check(ld_game_attract_frame() == 1, "next demo did not start after the clock tic");
        if (!(open_count == i + 2 && opened[i + 1] == expected_next[i])) {
            fprintf(stderr, "cycle item %u: opens=%u latest=%u expected=%u\n", i,
                    open_count, open_count ? opened[open_count-1] : 255, expected_next[i]);
            fail("demo selection did not follow the 1..7,0 cycle");
        }
        check(ld_game_attract_active() && recstat == 2,
              "Demo menu selection ended the attract session");
        render_mode = -1;
    }

    reset_logs();
    configure_demo(1, 4, 1, 1, 1);
    ld_game_begin_attract();
    render_mode = MODE_DEMO; /* Returning from the demo menu continues playback. */
    check(ld_game_attract_frame() == 1 && ld_game_attract_active() && open_count == 1,
          "returning to attract menu incorrectly ended or restarted playback");

    reset_logs();
    ld_game_begin_attract();
    render_mode = MODE_GAME; /* Original New Game menu choice. */
    check(ld_game_attract_frame() == 1 && !ld_game_attract_active() && recstat == 0,
          "New Game did not leave attract mode and clear replay state");
    check(ld_game_attract_frame() == 0, "inactive attract adapter continued presenting");

    reset_logs();
    ld_game_begin_attract();
    render_mode = MODE_END; /* Original quit choice. */
    check(ld_game_attract_frame() == 1 && !ld_game_attract_active(),
          "MODE_END did not return from attract mode");

    puts("LameDuke attract adapter checks passed");
    return 0;
}
