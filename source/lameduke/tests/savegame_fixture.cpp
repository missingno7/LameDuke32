/* Replace the application entry for a fixed-step test of the product saves. */
#define app_main lamedukeAppMain
#include "lameduke.cpp"
#undef app_main

#include "fx_man.h"
#include "music.h"

namespace
{
bool playingEffect()
{
    auto const *driver = SDL_GetCurrentAudioDriver();
    return driver && strcmp(driver, "dummy") && strcmp(driver, "disk") &&
           FX_GetDevice() == ASS_SDL && FX_SoundsPlaying() == 1;
}

bool midiPositionAdvanced()
{
    auto const driver = MIDI_GetDevice();
    if (driver != ASS_WinMM)
        return false;
    songposition position{};
    MUSIC_GetSongPosition(&position);
    return position.tickposition > 0;
}
}

#include "actors.h"
#include "canonical_trace.h"
#include "config.h"
#include "engine_1994.h"
#include "game.h"
#include "global.h"
#include "paths.h"
#include "player.h"
#include "premap.h"
#include "savegame.h"
#include "sounds.h"
#include "view.h"

#include <string>

namespace lameduke
{
namespace
{
constexpr int checkpoint = 24;
constexpr int continuation = 40;

void require(bool condition, const char *message)
{
    if (!condition)
        FatalError(message);
}

void step(unsigned tick)
{
    uint8_t input[8] = {0, 0, 0, 4};
    if (tick % 13 < 7)
        input[0] = 11;
    if (tick % 17 < 5)
        input[2] = uint8_t(-5);
    if (tick % 11 < 5)
        input[4] |= SB_FIRE;
    if (tick == 8 || tick == 26)
        input[4] |= SB_OPEN;
    if (tick == 10 || tick == 33)
        input[4] |= SB_JUMP;
    totalclock += input[3];
    G_SetViewHud(G_DrawPlayerHud);
    G_RunLogicalView(0);
    G_SimulateReplayStep(input);
}

void startFixture()
{
    newgame(0, 0, 1);
    enterlevel(MODE_GAME);
    auto const sectorId = ps[0].cursectnum;
    int const row = EGS(sectorId, ps[0].posx+256, ps[0].posy, ps[0].posz,
                        0, 1820, 0, 16, 16, 0, 0, 0, -1, STAT_ACTOR);
    require(row >= 0 && A_GetCellType(row, 4)->kind == LD_CON_SCRIPT_REFERENCE,
            "Expected an active CON reference");
    require(setanimation(sectorId, World_SectorRef(sectorId, LD_WORLD_CEILING_Z),
                         sector[sectorId].ceilingz-8192, 7) >= 0, "Expected a moving sector");
}

void snapshot(const char *label, unsigned tick)
{
    require(G_SaveGame(7), saveGameError());
    char name[64];
    Bsnprintf(name, sizeof(name), "/%s-%03u.lds", label, tick);
    std::string const profile = CONFIG_UserDirectory();
    require(rename((profile + "/game0007.lds").c_str(), (profile + name).c_str()) == 0,
            "Could not retain the save comparison frame");
}

void checkCheckpoint()
{
    SoundSnapshot sound{};
    S_CaptureVoices(&sound);
    bool subway = false;
    for (auto const &voice : sound.active)
        subway |= voice.sound == 32 && voice.remaining == LD_SOUND_LOOP;
    require(subway && sound.latest[32].num > 0, "Expected a live logical subway voice");
    require(animatecnt > 0 && G_GetAnimationTarget(0).object == LD_WORLD_SECTOR,
            "Expected the checkpoint animation");
    require(conInstruction != LD_CON_NULL && lockclock > 0, "Expected an advanced game");
    require(ps[0].music == S_EnvironmentMusicId(7) && user_quote_source == LD_QUOTE_TYPED_MESSAGE,
            "Expected the checkpoint song and quote IDs");
}

void runDetachedFixture(bool writing)
{
    constexpr int laserSite = 214;
    newgame(0, 0, 1);
    enterlevel(MODE_GAME);
    require(headspritesect_19941230(-1) == -1, "The fixture must start with an empty detached list");
    if (writing)
    {
        auto const player = ps[0];
        // Just inside E1L1's east wall. Facing east puts the pistol muzzle
        // across the wall while the player and ray start sector are valid.
        ps[0].posx = 35824;
        ps[0].posy = 26500;
        ps[0].ang = 16;
        ps[0].horiz = 100;
        ps[0].weapon_pos = 6;
        require(inside(ps[0].posx, ps[0].posy, ps[0].cursectnum) > 0, "Invalid tracer fixture position");
        spawn_pistol_tracer(0);
        ++ps[0].posy;
        spawn_pistol_tracer(0);
        ps[0] = player;
    }
    else
    {
        SaveGameMetadata metadata{};
        require(G_GetSaveSlotMetadata(0, &metadata) == LD_SLOT_VALID, "Detached tracer slot is invalid");
        loadplayer(0);
        require(!*saveGameError(), saveGameError());
    }

    int const head = headspritesect_19941230(-1);
    require(head >= 0 && sprite[head].picnum == laserSite && sprite[head].sectnum == -1 &&
            sprite[head].statnum == STAT_MISC && prevspritesect[head] == -1, "Missing detached tracer head");
    int const tail = nextspritesect[head];
    require(tail >= 0 && sprite[tail].picnum == laserSite && sprite[tail].sectnum == -1 &&
            sprite[tail].statnum == STAT_MISC && prevspritesect[tail] == head && nextspritesect[tail] == -1,
            "Missing detached tracer tail");
    printf("Detached tracers %d %d\n", head, tail);

    std::string const path = std::string(CONFIG_UserDirectory()) +
        (writing ? "/detached-before.ldc" : "/detached-after.ldc");
    uint8_t const input[8] = {};
    require(canonicalOpen(path.c_str(), 4) && canonicalStep(0, input), "Cannot capture detached tracer state");
    if (writing)
    {
        saveplayer(0);
        require(!*saveGameError(), saveGameError());
    }
    for (unsigned slot = LD_SAVEGAME_QUICK; slot <= LD_SAVEGAME_AUTO; ++slot)
    {
        require(writing ? G_SaveGame(slot) : G_LoadGame(slot), saveGameError());
        require(canonicalStep(slot - LD_SAVEGAME_QUICK + 1, input), "Cannot verify a dedicated save slot");
    }
    if (!writing)
    {
        // Exercise the first update after a load without a preceding trace projection.
        loadplayer(0);
        require(!*saveGameError(), saveGameError());
    }
    moveexplosions();
    require(headspritesect_19941230(-1) == -1 && sprite[head].sectnum == MAXSECTORS &&
            sprite[tail].sectnum == MAXSECTORS, "The tracer update did not retire both detached sprites");
    require(canonicalStep(3, input) && canonicalClose(), "Cannot capture retired tracer state");
}

int runAudioFixture(bool expectDevice)
{
    gSetup.effects = 1;
    gSetup.music = expectDevice;
    S_Startup();
    startFixture();
    xyzsound(32, ps[0].i, ps[0].posx + 1024, ps[0].posy - 512, ps[0].posz);
    require(bool(S_FXDeviceActive()) == expectDevice, "Unexpected PCM availability");
    SoundSnapshot sound{};
    S_CaptureVoices(&sound);
    require(sound.active[0].sound == 32 && sound.active[0].remaining == LD_SOUND_LOOP,
            "The logical loop must start regardless of PCM availability");
    snapshot("before", 0);

    if (expectDevice)
    {
        require(playingEffect(), "Expected an active VOC in the AudioLib SDL mixer");
        SDL_Delay(1850); // SUBWAY's authored loop contains 189 tics of PCM.
        require(playingEffect(), "The authored VOC repeat ended after one pass");
        require(midiPositionAdvanced(), "Expected an advancing Windows MME MIDI song");
    }

    gSetup.effectsVolume = gSetup.musicVolume = 0;
    S_ApplyVolume();
    S_Restart();
    require(bool(S_FXDeviceActive()) == expectDevice, "PCM availability changed unexpectedly");
    if (expectDevice)
        require(playingEffect(), "The restarted mixer did not mirror the logical loop");
    snapshot("after", 0);

    gSetup.effects = gSetup.music = 0;
    S_Poll();
    require(!S_FXDeviceActive() && !S_MusicDeviceActive(), "Disabling audio left a device open");
    snapshot("disabled", 0);
    S_Shutdown();
    engineUnInit();
    return 0;
}

int runSaveFixture(int argc, char const *const *argv)
{
    require(argc >= 4, "usage: savegame-fixture ASSETS PROFILE save|load|detached-save|detached-load|reject [diagnostic]");
    require(CONFIG_SetUserDirectory(argv[2]), "Cannot resolve the profile");
    const char *operation = argv[3];
    bool const audio = !strcmp(operation, "audio") || !strcmp(operation, "audio-unavailable");
    require(G_InitPlatform(argv[1], CONFIG_UserDirectory(), !audio) == 0, "Cannot initialize profile");
    SDL_SetHintWithPriority(SDL_HINT_VIDEODRIVER, "dummy", SDL_HINT_OVERRIDE);
    if (audio)
    {
        CONFIG_ReadSetup();
        CONFIG_ApplyGameSettings();
    }
    require(initializeContent(argv[1], CONFIG_UserDirectory()), "Cannot initialize Build content");
    require(videoSetGameMode(0, 640, 480, 8, 1) == 0, "Cannot initialize dummy video");
    require(G_Init() == 0, "Cannot initialize LameDuke");
    ud.debug = 1;
    if (audio)
        return runAudioFixture(!strcmp(operation, "audio"));

    if (!strcmp(operation, "detached-save") || !strcmp(operation, "detached-load"))
    {
        runDetachedFixture(!strcmp(operation, "detached-save"));
        engineUnInit();
        return 0;
    }

    if (!strcmp(operation, "save"))
    {
        startFixture();
        for (int tick = 0; tick < checkpoint; ++tick)
            step(tick);
        xyzsound(32, ps[0].i, ps[0].posx, ps[0].posy, ps[0].posz);
        ps[0].music = S_EnvironmentMusicId(7);
        user_quote_source = LD_QUOTE_TYPED_MESSAGE;
        user_quote_time = 16;
        memcpy(typemessage, "checkpoint", sizeof("checkpoint"));
        typemessageleng = sizeof("checkpoint") - 1;
        ps[0].gm |= MODE_MENU;
        saveplayer(0);
        require(!*saveGameError(), saveGameError());
        saveplayer(0);
        require(!*saveGameError(), "Could not atomically replace slot zero");
        ps[0].gm &= ~MODE_MENU;
    }
    else if (!strcmp(operation, "load"))
    {
        require(numsectors == 0, "The reader should start without a loaded level");
        loadplayer(0);
        require(!*saveGameError(), saveGameError());
    }
    else
    {
        require(argc == 5 && !strcmp(operation, "reject"), "Invalid fixture operation");
        startFixture();
        step(0);
        ps[0].gm |= MODE_MENU;
        current_menu = 138;
        snapshot("before", 0);
        require(!G_LoadGame(0) && strstr(saveGameError(), argv[4]), saveGameError());
        require(ps[0].gm == (MODE_GAME | MODE_MENU) && current_menu == 138, "Rejected load closed the menu");
        snapshot("after", 0);
        engineUnInit();
        return 0;
    }

    checkCheckpoint();
    snapshot(operation, 0);
    for (int tick = 0; tick < continuation; ++tick)
    {
        step(checkpoint + tick);
        snapshot(operation, tick + 1);
    }
    engineUnInit();
    return 0;
}
}
}

extern "C" int app_main(int argc, char const *const *argv)
{
    return lameduke::runSaveFixture(argc, argv);
}
