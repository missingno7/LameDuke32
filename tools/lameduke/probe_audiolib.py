#!/usr/bin/env python3
"""Build/link a real Windows AudioLib pilot without the modern Build world."""

from __future__ import annotations

import os
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import sys


ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / "obj" / "lameduke" / "shared-audio" / "pilot"

ADAPTER_SOURCE = r'''#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "fx_man.h"
#include "music.h"
#include "sndcards.h"
#include "fix16.h"
#include "compat.h"
#include "pragmas.h"
#include <fstream>
#include <iostream>
#include <string>
#include <vector>
#include <cstring>

static volatile LONG fx_callback_count;
static volatile LONG fx_callback_value;
static bool music_ready;
static bool fx_ready;

static void fx_callback(intptr_t value)
{
    InterlockedExchange(&fx_callback_value, static_cast<LONG>(value));
    InterlockedIncrement(&fx_callback_count);
}

static bool read_file(const std::string &path, std::vector<char> &bytes)
{
    std::ifstream file(path.c_str(), std::ios::binary);
    if (!file) return false;
    file.seekg(0, std::ios::end);
    std::streamoff length = file.tellg();
    if (length <= 0 || length > 0x7fffffff) return false;
    file.seekg(0, std::ios::beg);
    bytes.resize(static_cast<size_t>(length));
    return static_cast<bool>(file.read(bytes.data(), length));
}

static bool wait_for_callback(LONG previous, DWORD timeout_ms)
{
    for (DWORD waited = 0; waited < timeout_ms; waited += 10)
    {
        if (InterlockedCompareExchange(&fx_callback_count, 0, 0) > previous) return true;
        Sleep(10);
    }
    return InterlockedCompareExchange(&fx_callback_count, 0, 0) > previous;
}

static bool wait_for_voice_end(int handle, DWORD timeout_ms)
{
    for (DWORD waited = 0; waited < timeout_ms; waited += 10)
    {
        if (!FX_SoundActive(handle)) return true;
        Sleep(10);
    }
    return !FX_SoundActive(handle);
}

extern "C" int ld_audio_probe_fx_init(int voices, int channels, int rate, void *initdata)
{
    int status = FX_Init(voices, channels, rate, initdata);
    fx_ready = status == FX_Ok;
    return status;
}

extern "C" int ld_audio_probe_fx_play3d(char *data, uint32_t length, int loophow,
                                         int pitch, int angle, int distance, int priority,
                                         fix16_t volume, intptr_t callback)
{
    return FX_Play3D(data, length, loophow, pitch, angle, distance, priority, volume, callback);
}

extern "C" int ld_audio_probe_music_init(int card)
{
    int status = MUSIC_Init(card);
    music_ready = status == MUSIC_Ok;
    return status;
}

extern "C" int ld_audio_probe_music_play(char *song, int length, int loopflag)
{
    return MUSIC_PlaySong(song, length, loopflag);
}

extern "C" int ld_audio_probe_shutdown(void)
{
    int music_status = music_ready ? MUSIC_Shutdown() : MUSIC_Ok;
    int fx_status = fx_ready ? FX_Shutdown() : FX_Ok;
    music_ready = false;
    fx_ready = false;
    return music_status != MUSIC_Ok ? music_status : fx_status;
}

int main(int argc, char **argv)
{
    std::cout.setf(std::ios::unitbuf);
    if (argc == 1)
        return 0;

    if (argc != 4 || std::strcmp(argv[1], "--exercise") != 0 ||
        std::strcmp(argv[2], "--assets") != 0)
    {
        std::cerr << "usage: adapter-smoke.exe --exercise --assets DIR\n";
        return 64;
    }

    engineCreateAllocator();
    initdivtables();
    const std::string assets = argv[3];
    HWND hwnd = CreateWindowExA(0, "STATIC", "AudioLib smoke host", WS_POPUP,
                                0, 0, 1, 1, nullptr, nullptr,
                                GetModuleHandleA(nullptr), nullptr);
    if (!hwnd)
    {
        std::cout << "hidden_hwnd=failed\n";
        engineDestroyAllocator();
        return 1;
    }
    std::cout << "hidden_hwnd=ok\n";

    int music_init = ld_audio_probe_music_init(ASS_WinMM);
    std::cout << "MUSIC_Init=" << music_init << "\n";
    bool ok = music_init == MUSIC_Ok;

    int fx_init = ld_audio_probe_fx_init(8, 2, 11000, hwnd);
    std::cout << "FX_Init=" << fx_init << "\n";
    ok = ok && fx_init == FX_Ok;

    if (fx_init == FX_Ok)
    {
        FX_SetCallBack(fx_callback);
        FX_SetVolume(96);
        std::vector<char> voc;
        if (!read_file(assets + "\\SCUBA.VOC", voc))
        {
            std::cout << "VOC_read=failed\n";
            ok = false;
        }
        else
        {
            LONG before = InterlockedCompareExchange(&fx_callback_count, 0, 0);
            int handle = ld_audio_probe_fx_play3d(voc.data(), static_cast<uint32_t>(voc.size()),
                                                  FX_ONESHOT, 0, 64, 0, 0,
                                                  fix16_from_int(1), 0x1357);
            bool active = handle > 0 && FX_SoundActive(handle);
            std::cout << "VOC_stop_play=" << handle << ",active=" << active << "\n";
            int stop_status = handle > 0 ? FX_StopSound(handle) : FX_Error;
            bool stopped_callback = handle > 0 && wait_for_callback(before, 3000) &&
                InterlockedCompareExchange(&fx_callback_value, 0, 0) == 0x1357;
            std::cout << "FX_StopSound=" << stop_status
                      << ",callback=" << stopped_callback << "\n";
            ok = ok && handle > 0 && active && stopped_callback;
        }

        std::vector<char> short_voc;
        if (!read_file(assets + "\\SHOOTING.VOC", short_voc))
        {
            std::cout << "VOC_natural_read=failed\n";
            ok = false;
        }
        else
        {
            LONG before = InterlockedCompareExchange(&fx_callback_count, 0, 0);
            int handle = ld_audio_probe_fx_play3d(short_voc.data(), static_cast<uint32_t>(short_voc.size()),
                                                  FX_ONESHOT, 0, 64, 0, 0,
                                                  fix16_from_int(1), 0x2468);
            bool ended = handle > 0 && wait_for_voice_end(handle, 6000);
            bool callback = handle > 0 && wait_for_callback(before, 3000) &&
                InterlockedCompareExchange(&fx_callback_value, 0, 0) == 0x2468;
            std::cout << "VOC_natural=" << handle << ",ended=" << ended
                      << ",callback=" << callback << "\n";
            ok = ok && handle > 0 && ended && callback;
        }
    }

    if (music_init == MUSIC_Ok)
    {
        std::vector<char> midi;
        if (!read_file(assets + "\\E2M1.MID", midi))
        {
            std::cout << "MIDI_read=failed\n";
            ok = false;
        }
        else
        {
            MUSIC_SetVolume(64);
            int play_status = ld_audio_probe_music_play(midi.data(), static_cast<int>(midi.size()), 0);
            std::cout << "MUSIC_PlaySong=" << play_status << "\n";
            bool playback_ok = play_status == MUSIC_Ok;
            if (playback_ok)
            {
                Sleep(200);
                MUSIC_Pause();
                Sleep(100);
                MUSIC_Continue();
                Sleep(200);
                int stop_status = MUSIC_StopSong();
                std::cout << "MUSIC_PauseContinueStop=" << stop_status << "\n";
                playback_ok = stop_status == MUSIC_Ok;
            }
            ok = ok && playback_ok;
        }
    }

    int shutdown_status = ld_audio_probe_shutdown();
    std::cout << "Audio_Shutdown=" << shutdown_status << "\n";
    DestroyWindow(hwnd);
    engineDestroyAllocator();
    std::cout << "exercise_status=" << (ok ? "ok" : "failed") << "\n";
    return ok ? 0 : 2;
}
'''


def compiler() -> tuple[Path, Path]:
    candidates: list[Path] = []
    configured = os.environ.get("MINGW32_BIN")
    if configured:
        candidates.append(Path(configured))
    candidates.append(Path(r"C:\msys64\mingw32\bin"))

    for directory in candidates:
        cxx, ar = directory / "g++.exe", directory / "ar.exe"
        if cxx.is_file() and ar.is_file():
            target = subprocess.check_output([str(cxx), "-dumpmachine"], text=True).strip()
            if target.startswith(("i686-", "i586-")):
                return cxx, ar

    for name in ("i686-w64-mingw32-g++", "g++"):
        found = shutil.which(name)
        if not found:
            continue
        cxx = Path(found)
        target = subprocess.check_output([str(cxx), "-dumpmachine"], text=True).strip()
        if target.startswith(("i686-", "i586-")):
            ar = cxx.with_name("ar.exe")
            if ar.is_file():
                return cxx, ar

    raise RuntimeError("32-bit MinGW g++/ar not found; set MINGW32_BIN")


def run(command: list[str | Path], label: str) -> None:
    with (OUT / "build.log").open("a", encoding="utf-8") as log:
        log.write("$ " + " ".join(str(part) for part in command) + "\n")
        result = subprocess.run(
            [str(part) for part in command], cwd=ROOT, text=True,
            stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
        )
        log.write(result.stdout)
        if result.returncode:
            raise RuntimeError(f"{label} failed with status {result.returncode}; see {OUT / 'build.log'}")


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def source_digest(paths: list[Path]) -> str:
    digest = hashlib.sha256()
    for path in sorted(paths):
        digest.update(path.relative_to(ROOT).as_posix().encode("utf-8"))
        digest.update(b"\0")
        digest.update(path.read_bytes())
        digest.update(b"\0")
    return digest.hexdigest()


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exercise", action="store_true", help="initialize real WinMM MIDI and DirectSound and play source assets")
    parser.add_argument("--assets", type=Path, help="directory containing SCUBA.VOC, SHOOTING.VOC, and E2M1.MID")
    args = parser.parse_args()
    if args.exercise != (args.assets is not None):
        parser.error("--exercise and --assets DIR must be supplied together")

    try:
        cxx, ar = compiler()
        os.environ["PATH"] = str(cxx.parent) + os.pathsep + os.environ.get("PATH", "")
        OUT.mkdir(parents=True, exist_ok=True)
        (OUT / "build.log").write_text("", encoding="utf-8")
        print(f"MinGW: {cxx}")
        adapter_cpp = OUT / "adapter-smoke.cpp"
        adapter_cpp.write_text(ADAPTER_SOURCE, encoding="ascii")

        defines = ["-D_WIN32", "-DWIN32", "-DRENDERTYPEWIN", "-DAUDIOLIB_NO_SF2"]
        includes = [
            "-I", ROOT / "source/audiolib/include",
            "-I", ROOT / "source/audiolib/src",
            "-I", ROOT / "source/build/include",
            "-I", ROOT / "source/build/src",
            "-I", ROOT / "source/glad/include",
            "-I", ROOT / "platform/Windows/include",
        ]
        cxxflags = [
            "-std=gnu++14", "-O2", "-fno-exceptions", "-fno-rtti",
            "-funsigned-char", "-ffunction-sections", "-fdata-sections",
            *defines, *includes,
        ]

        audio_sources = sorted((ROOT / "source/audiolib/src").glob("*.cpp"))
        excluded = {"driver_alsa.cpp", "driver_sdl.cpp", "driver_sf2.cpp", "music_external.cpp"}
        audio_objects: list[Path] = []
        for source in audio_sources:
            if source.name in excluded:
                continue
            obj = OUT / f"audio-{source.stem}.o"
            print(f"CC audiolib/{source.name}")
            run([cxx, *cxxflags, "-c", source, "-o", obj], f"compile {source.name}")
            audio_objects.append(obj)

        host_sources = [
            "async_support.cpp", "compat.cpp", "fix16.cpp", "loguru.cpp",
            "mutex.cpp", "divsupport.cpp", "smmalloc.cpp", "smmalloc_generic.cpp",
            "smmalloc_tls.cpp", "winerror.cpp",
        ]
        host_objects: list[Path] = []
        for name in host_sources:
            source = ROOT / "source/build/src" / name
            obj = OUT / f"host-{source.stem}.o"
            print(f"CC host/{source.name}")
            run([cxx, *cxxflags, "-c", source, "-o", obj], f"compile {source.name}")
            host_objects.append(obj)

        adapter_obj = OUT / "adapter-smoke.o"
        print("CC adapter-smoke.cpp")
        run([cxx, *cxxflags, "-c", adapter_cpp, "-o", adapter_obj], "compile adapter")

        archive = OUT / "libaudiolib-pilot.a"
        archive.unlink(missing_ok=True)
        print("AR libaudiolib-pilot.a")
        run([ar, "rcs", archive, *audio_objects], "archive AudioLib")

        executable = OUT / "adapter-smoke.exe"
        winlibs = ROOT / "platform/Windows/lib/32"
        print("LINK adapter-smoke.exe")
        run([
            cxx, "-Wl,--gc-sections", adapter_obj, archive, *host_objects,
            "-L", winlibs, "-ldsound", "-ldxguid", "-lwinmm", "-lole32",
            "-luuid", "-lavrt", "-lgdi32", "-luser32", "-o", executable,
        ], "link adapter")
        no_device = subprocess.run([str(executable)], cwd=ROOT, env=os.environ.copy(), check=False)
        if no_device.returncode:
            raise RuntimeError(f"no-device launch failed with status {no_device.returncode}")

        compiler_version = subprocess.check_output([str(cxx), "--version"], text=True).splitlines()[0]
        build_sources = [
            *(source for source in audio_sources if source.name not in excluded),
            *(ROOT / "source/build/src" / name for name in host_sources),
            adapter_cpp,
            Path(__file__).resolve(),
        ]
        receipt = {
            "compiler": compiler_version,
            "target": subprocess.check_output([str(cxx), "-dumpmachine"], text=True).strip(),
            "flags": ["-std=gnu++14", "-O2", "-fno-exceptions", "-fno-rtti", "-funsigned-char", "-ffunction-sections", "-fdata-sections", *defines],
            "capabilities": ["DirectSound PCM", "WinMM MIDI", "VOC", "SMF", "SF2 disabled", "FLAC/Vorbis/XMP codec support disabled"],
            "source_sha256": source_digest(build_sources),
            "executable_sha256": sha256(executable),
            "no_device_launch_status": no_device.returncode,
        }

        runtime_status = "not-run"
        if args.exercise:
            assets = args.assets.resolve()
            required = ["SCUBA.VOC", "SHOOTING.VOC", "E2M1.MID"]
            absent = [name for name in required if not (assets / name).is_file()]
            if absent:
                raise RuntimeError(f"missing source audio assets: {', '.join(absent)}")
            result = subprocess.run(
                [str(executable), "--exercise", "--assets", str(assets)], cwd=ROOT,
                env=os.environ.copy(), text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
            )
            (OUT / "exercise.log").write_text(result.stdout, encoding="utf-8")
            print(result.stdout, end="")
            runtime_status = "passed" if result.returncode == 0 else f"failed:{result.returncode}"
            receipt["exercise"] = {
                "assets": str(assets),
                "status": runtime_status,
                "output": result.stdout.splitlines(),
            }
        receipt["runtime_status"] = runtime_status
        (OUT / "receipt.json").write_text(json.dumps(receipt, indent=2) + "\n", encoding="utf-8")
        print(f"linked {executable.relative_to(ROOT)}")
        print(f"receipt: {(OUT / 'receipt.json').relative_to(ROOT)}")
        if args.exercise:
            return 0 if runtime_status == "passed" else 2
        print("The no-device launch smoke passed. Use --exercise --assets DIR for physical playback.")
        return 0
    except (OSError, subprocess.CalledProcessError, RuntimeError) as exc:
        print(f"AudioLib pilot failed: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
