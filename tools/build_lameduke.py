#!/usr/bin/env python3
"""Build the validation reference or orchestrate its regression harnesses."""
from __future__ import annotations
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
from lameduke import native_build

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "source" / "lameduke" / "reference"
OBJECTS = ROOT / "obj" / "lameduke"
SHARED_MOUSE = ROOT / "source" / "build" / "src" / "winmouse.c"
SHARED_MOUSE_HEADER = ROOT / "source" / "build" / "include" / "winmouse.h"


def extract_c_function(source: bytes, signature: bytes) -> bytes:
    """Return one complete function definition without reformatting its bytes."""
    start = source.index(signature)
    opening = source.index(b"{", start)
    depth = 0
    state = "code"
    i = opening
    while i < len(source):
        ch = source[i]
        nxt = source[i + 1] if i + 1 < len(source) else 0
        if state == "code":
            if ch == ord("/") and nxt == ord("*"):
                state = "comment"
                i += 2
                continue
            if ch == ord("/") and nxt == ord("/"):
                state = "line_comment"
                i += 2
                continue
            if ch == ord('"'):
                state = "string"
            elif ch == ord("'"):
                state = "char"
            elif ch == ord("{"):
                depth += 1
            elif ch == ord("}"):
                depth -= 1
                if depth == 0:
                    return source[start:i + 1]
        elif state == "comment":
            if ch == ord("*") and nxt == ord("/"):
                state = "code"
                i += 2
                continue
        elif state == "line_comment":
            if ch == ord("\n"):
                state = "code"
        elif state in ("string", "char"):
            if ch == ord("\\"):
                i += 2
                continue
            if (state == "string" and ch == ord('"')) or (state == "char" and ch == ord("'")):
                state = "code"
        i += 1
    raise ValueError(f"unterminated C function: {signature.decode('ascii')}")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cc", default=os.environ.get("LAMEDUKE_CC", "C:/msys64/mingw32/bin/gcc.exe"))
    parser.add_argument("--release", action="store_true")
    parser.add_argument("--clean", action="store_true")
    parser.add_argument("--compile-only", action="store_true")
    parser.add_argument("--test-primitives", action="store_true", help="build/run the x86/x64 arithmetic and raster contract checks")
    parser.add_argument("--test-platform", action="store_true", help="build/run asset and user-overlay path checks")
    parser.add_argument("--test-compat", action="store_true", help="build/run call-site legacy compatibility adapter checks")
    parser.add_argument("--test-player-rays", action="store_true", help="build/run PLAYER hitscan result handling at O0 and O2")
    parser.add_argument("--test-live", action="store_true", help="build/run native live-loop cadence checks")
    parser.add_argument("--test-input", action="store_true", help="build/run shared mouse and native input adapter checks")
    parser.add_argument("--test-attract", action="store_true", help="build/run attract-loop cadence and transition checks")
    parser.add_argument("--test-attract-assets", type=Path, metavar="DIR",
                        help="build/run the original demo/menu flow with real read-only game assets")
    parser.add_argument("--test-audio-assets", type=Path, metavar="DIR",
                        help="exercise shared audio with real devices, a hidden window and original assets")
    parser.add_argument("--jobs", type=int, default=min(8, os.cpu_count() or 1))
    args = parser.parse_args()
    compiler = shutil.which(args.cc) or args.cc
    # GCC's cc1 and the linked executable need the matching MSYS2 DLLs.
    os.environ["PATH"] = str(Path(compiler).resolve().parent) + os.pathsep + os.environ.get("PATH", "")
    machine = subprocess.check_output([compiler, "-dumpmachine"], text=True).strip()
    if not machine.startswith(("i686-", "i386-", "x86_64-")) or "mingw" not in machine:
        parser.error("requires i686 or x86_64 MinGW-w64 GCC")
    if args.clean:
        native_build.build(compiler, args.release, args.jobs, "cleanlameduke-reference")
        return 0
    OBJECTS.mkdir(parents=True, exist_ok=True)
    common = ["-std=gnu99", "-DLAMEDUKE_NATIVE=1", "-g", "-O2" if args.release else "-O0",
              "-funsigned-char", "-fwrapv", "-fno-strict-aliasing", "-fcommon",
              "-Wno-unknown-pragmas", "-Wno-implicit-function-declaration",
              "-Wno-implicit-int", "-Werror=int-conversion", "-Werror=incompatible-pointer-types",
              "-Werror=pointer-to-int-cast", "-Werror=int-to-pointer-cast",
              "-I" + str(SOURCE / "include"), "-I" + str(SOURCE / "engine"),
              "-I" + str(SOURCE / "game"),
              "-I" + str(SHARED_MOUSE_HEADER.parent)]
    if args.test_attract:
        test_exe = OBJECTS / "attract-test.exe"
        command = [compiler, *common, "-Wall", "-Wextra", "-Werror",
                   str(SOURCE / "tests" / "attract.c"),
                   str(SOURCE / "game" / "ld_attract.c"), "-o", str(test_exe)]
        subprocess.run(command, check=True)
        return subprocess.run([str(test_exe)], check=False).returncode
    if args.test_input:
        plan = native_build.build(compiler, args.release, args.jobs, "lameduke-reference-video")
        metadata = plan["components"]["ldbridge"]
        test_exe = OBJECTS / "sdl-input-test.exe"
        shared_tests = SHARED_MOUSE.parent.parent / "tests"
        command = [*metadata["compile_cxx"], str(SOURCE / "tests" / "sdl_input.cpp"),
                   str(shared_tests / "softsurface.cpp"),
                   *(str(p) for p in native_build.objects(plan, tuple(
                       name for name in plan["components"] if name not in ("ldreference_game", "ldplatform", "ldaudio")))
                     if p.name != "shared_audio.o"),
                   "-o", str(test_exe), "-Wl,--wrap=SDL_SetRelativeMouseMode", *native_build.link_flags(plan)]
        subprocess.run(command, check=True)
        result = subprocess.run([str(test_exe)], check=False)
        if result.returncode:
            return result.returncode
        result = subprocess.run([str(test_exe), "--native-hidden"], check=False)
        if result.returncode:
            return result.returncode
        shared_tests = SHARED_MOUSE.parent.parent / "tests"
        cases = [
            ("winmouse-test", [shared_tests / "winmouse.c"]),
            ("winmouse-host-test", [shared_tests / "winmouse_host.c", SHARED_MOUSE]),
        ]
        for name, test_sources in cases:
            test_exe = OBJECTS / (name + ".exe")
            command = [compiler, *common, "-Wall", "-Wextra", "-Werror",
                       *(str(p) for p in test_sources), "-o", str(test_exe), "-luser32", "-lgdi32"]
            subprocess.run(command, check=True)
            result = subprocess.run([str(test_exe)], check=False)
            if result.returncode:
                return result.returncode
        # Exercise the modern consumer too, without historical ABI defines.
        test_exe = OBJECTS / "rawinput-test.exe"
        command = [compiler, "-std=gnu++17", "-g", "-O2" if args.release else "-O0",
                   "-funsigned-char", "-DRENDERTYPEWIN=1", "-Wall", "-Wextra", "-Werror",
                   "-Wno-attributes", "-I" + str(SHARED_MOUSE_HEADER.parent),
                   "-I" + str(ROOT / "source" / "enet" / "include"),
                   "-I" + str(ROOT / "source" / "glad" / "include"),
                   str(shared_tests / "rawinput.cpp"), "-o", str(test_exe), "-lstdc++", "-luser32"]
        subprocess.run(command, check=True)
        return subprocess.run([str(test_exe)], check=False).returncode
    if args.test_platform:
        plan = native_build.build(compiler, args.release, args.jobs, "lameduke-reference-counter")
        test_exe = OBJECTS / "platform-test.exe"
        objects = []
        for name, source in (("paths", SOURCE / "tests" / "platform_paths.c"),
                             ("platform", SOURCE / "platform" / "paths_win32.c"),
                             ("clock", SOURCE / "game" / "ld_clock.c"),
                             ):
            obj = OBJECTS / ("platform-test-" + name + ".o")
            subprocess.run([compiler, *common, "-Wall", "-Wextra", "-Werror", "-c", str(source),
                            "-o", str(obj)], check=True)
            objects.append(obj)
        command = [*plan["compilers"]["CXX"]["command"], *(str(obj) for obj in objects),
                   *(str(obj) for obj in native_build.objects(plan, ("counter",))),
                   "-o", str(test_exe), *native_build.link_flags(plan)]
        subprocess.run(command, check=True)
        return subprocess.run([str(test_exe)], check=False).returncode
    if args.test_compat:
        test_exe = OBJECTS / "compat-test.exe"
        command = [compiler, *common, "-Wall", "-Wextra", "-Werror",
                   "-include", str(SOURCE / "include" / "ld_platform.h"),
                   str(SOURCE / "tests" / "compat.c"),
                   str(SOURCE / "engine" / "compat.c"), "-o", str(test_exe)]
        subprocess.run(command, check=True)
        return subprocess.run([str(test_exe)], check=False).returncode
    if args.test_player_rays:
        base_common = [flag for flag in common if flag not in ("-O0", "-O2")]
        player_source_path = SOURCE / "game" / "player.c"
        player_source = player_source_path.read_bytes()
        prefix_end = player_source.index(b"/* Kick player")
        aim_macro_start = player_source.index(b"#define TRACER_AIM_ANGLE")
        aim_macro_end = player_source.index(b"\n", aim_macro_start) + 1
        tracer = extract_c_function(player_source, b"void spawn_pistol_tracer(short snum)")
        shooter = extract_c_function(player_source, b"void shoot(short i, short atwith, unsigned char impact)")
        extracted = (player_source[:prefix_end] + player_source[aim_macro_start:aim_macro_end]
                     + b"\n" + tracer + b"\n#undef TRACER_AIM_ANGLE\n\n" + shooter + b"\n")
        extracted_path = OBJECTS / "player-rays-source.c"
        extracted_path.write_bytes(extracted)
        (OBJECTS / "player-rays-source.json").write_text(json.dumps({
            "source": str(player_source_path),
            "source_sha256": hashlib.sha256(player_source).hexdigest(),
            "extracted_sha256": hashlib.sha256(extracted).hexdigest(),
            "functions": ["spawn_pistol_tracer", "shoot"],
        }, indent=2) + "\n", encoding="utf-8")
        for opt in ("-O0", "-O2"):
            test_exe = OBJECTS / ("player-rays-" + opt[2:] + ".exe")
            command = [compiler, *base_common, opt, "-Wall", "-Wextra", "-Werror",
                       "-ffunction-sections", "-fdata-sections",
                       "-include", str(SOURCE / "include" / "ld_platform.h"),
                       str(SOURCE / "tests" / "player_rays.c"),
                       str(extracted_path),
                       "-Wl,--gc-sections", "-o", str(test_exe)]
            subprocess.run(command, check=True)
            result = subprocess.run([str(test_exe)], check=False)
            if result.returncode:
                return result.returncode
        return 0
    if args.test_live:
        test_exe = OBJECTS / "live-loop-test.exe"
        command = [compiler, *common, "-Wall", "-Wextra", "-Werror",
                   "-ffunction-sections", "-fdata-sections",
                   "-include", str(SOURCE / "include" / "ld_platform.h"),
                   str(SOURCE / "tests" / "live_loop.c"),
                   str(SOURCE / "game" / "ld_game.c"),
                   "-Wl,--gc-sections", "-o", str(test_exe)]
        subprocess.run(command, check=True)
        return subprocess.run([str(test_exe)], check=False).returncode
    if args.test_primitives:
        test_exe = OBJECTS / "primitives-test.exe"
        command = [compiler, *common, "-Wall", "-Wextra", "-Werror",
                   "-include", str(SOURCE / "include" / "ld_platform.h"),
                   str(SOURCE / "tests" / "primitives.c"),
                   str(SOURCE / "engine" / "primitives.c"), "-o", str(test_exe)]
        subprocess.run(command, check=True)
        result = subprocess.run([str(test_exe)], check=False)
        if result.returncode:
            return result.returncode
        for mode in ("--trap-scale-overflow", "--trap-divscale-overflow"):
            fault = subprocess.run([str(test_exe), mode], capture_output=True, timeout=10)
            if fault.returncode & 0xffffffff != 0xc000001d:
                print(f"{mode}: expected arithmetic trap, received {fault.returncode}", file=sys.stderr)
                return 1
        print("LameDuke IDIV overflow trap checks passed", flush=True)
        return 0
    if args.test_audio_assets:
        plan = native_build.build(compiler, args.release, args.jobs, "lameduke-reference-audio")
        metadata = plan["components"]["ldbridge"]
        test_exe = OBJECTS / "audio-integration-test.exe"
        command = [*metadata["compile_cxx"], str(SOURCE / "tests" / "audio_integration.cpp"),
                   *(str(p) for p in native_build.objects(plan, tuple(
                       name for name in plan["components"] if name not in ("ldreference_game", "ldplatform")))
                     if p.name != "shared_sdl.o"),
                   "-o", str(test_exe), *native_build.link_flags(plan)]
        subprocess.run(command, check=True)
        return subprocess.run([str(test_exe), str(args.test_audio_assets.resolve())],
                              check=False).returncode
    target = "lameduke-reference-objects" if args.compile_only or args.test_attract_assets else "lameduke-reference"
    plan = native_build.build(compiler, args.release, args.jobs, target)
    if args.compile_only:
        return 0
    if args.test_attract_assets:
        test_exe = OBJECTS / "attract-integration-test.exe"
        userdir = Path(tempfile.mkdtemp(prefix="attract-game-", dir=OBJECTS))
        harness = OBJECTS / "attract-integration.o"
        subprocess.run([compiler, *common, "-c", str(SOURCE / "tests" / "attract_integration.c"),
                        "-o", str(harness)], check=True)
        objects = [obj for obj in native_build.objects(plan)
                   if obj != ROOT / plan["components"]["ldplatform"]["objects"][
                       plan["components"]["ldplatform"]["sources"].index("source/lameduke/reference/platform/main.c")]]
        command = [*plan["compilers"]["CXX"]["command"], "-g", str(harness),
                   *(str(obj) for obj in objects), "-o", str(test_exe), *native_build.link_flags(plan)]
        subprocess.run(command, check=True)
        return subprocess.run([str(test_exe), str(args.test_attract_assets.resolve()), str(userdir)],
                              check=False).returncode
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
