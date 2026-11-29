#!/usr/bin/env python3
"""Build the isolated historical LameDuke target without modern Build's ABI."""
from __future__ import annotations
import argparse
import concurrent.futures
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
from lameduke import shared_audio_build

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "source" / "lameduke"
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
    parser.add_argument("--test-primitives", action="store_true", help="build/run the x86 arithmetic and raster contract checks")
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
    if args.clean:
        # Every deletion is checked against the single explicit object directory.
        target = OBJECTS.resolve()
        if target != (ROOT.resolve() / "obj" / "lameduke"):
            raise RuntimeError("unexpected clean target")
        if target.exists():
            shutil.rmtree(target)
        return 0
    compiler = shutil.which(args.cc) or args.cc
    # GCC's cc1 and the linked x86 executable need the matching MSYS2 DLLs.
    os.environ["PATH"] = str(Path(compiler).resolve().parent) + os.pathsep + os.environ.get("PATH", "")
    machine = subprocess.check_output([compiler, "-dumpmachine"], text=True).strip()
    if not machine.startswith(("i686-", "i386-")) or "mingw" not in machine:
        parser.error("bootstrap requires i686-w64-mingw32 GCC; pointer-bearing records are not x64-safe yet")
    OBJECTS.mkdir(parents=True, exist_ok=True)
    common = ["-std=gnu99", "-DLAMEDUKE_NATIVE=1", "-g", "-O2" if args.release else "-O0",
              "-funsigned-char", "-fwrapv", "-fno-strict-aliasing", "-fcommon",
              "-Wno-unknown-pragmas", "-Wno-implicit-function-declaration",
              "-Wno-implicit-int", "-Wno-int-conversion", "-Wno-incompatible-pointer-types",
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
        shared_tests = SHARED_MOUSE.parent.parent / "tests"
        cases = [
            ("input-test", [SOURCE / "tests" / "input.c"]),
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
        test_exe = OBJECTS / "platform-test.exe"
        command = [compiler, *common, "-Wall", "-Wextra", "-Werror",
                   str(SOURCE / "tests" / "platform_paths.c"),
                   str(SOURCE / "platform" / "win32.c"), str(SHARED_MOUSE),
                   "-o", str(test_exe), "-luser32", "-lgdi32"]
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
        cxx, audio_objects, _, metadata = shared_audio_build.build(compiler, args.release, args.jobs)
        test_exe = OBJECTS / "audio-integration-test.exe"
        command = [cxx, *metadata["flags"], str(SOURCE / "tests" / "audio_integration.cpp"),
                   *(str(p) for p in audio_objects), "-o", str(test_exe),
                   *shared_audio_build.link_flags()]
        subprocess.run(command, check=True)
        return subprocess.run([str(test_exe), str(args.test_audio_assets.resolve())],
                              check=False).returncode
    sources = sorted(SOURCE.rglob("*.c"))
    sources = [p for p in sources if "tests" not in p.parts]
    sources.append(SHARED_MOUSE)
    headers = sorted(SOURCE.rglob("*.h")) + [SHARED_MOUSE_HEADER]
    header_digest = hashlib.sha256(b"".join(p.read_bytes() for p in headers)).hexdigest()
    errors = []

    def compile_one(source: Path):
        shared = source == SHARED_MOUSE
        relative = Path("shared") / source.name if shared else source.relative_to(SOURCE)
        obj = OBJECTS / relative.with_suffix(".o")
        obj.parent.mkdir(parents=True, exist_ok=True)
        flags = common[:]
        if not shared and source.parent.name != "platform":
            flags += ["-include", str(SOURCE / "include" / "ld_platform.h")]
        command = [compiler, *flags, "-c", str(source), "-o", str(obj)]
        digest = hashlib.sha256((json.dumps(command) + header_digest).encode() + source.read_bytes()).hexdigest()
        stamp = obj.with_suffix(".sha256")
        if not obj.exists() or not stamp.exists() or stamp.read_text() != digest:
            result = subprocess.run(command, capture_output=True, text=True)
            print(f"CC {source.relative_to(ROOT)}", flush=True)
            if result.stderr:
                print(result.stderr, file=sys.stderr, flush=True)
            if result.returncode:
                return obj, result.returncode
            stamp.write_text(digest)
        return obj, 0

    with concurrent.futures.ThreadPoolExecutor(max_workers=max(1, args.jobs)) as pool:
        results = list(pool.map(compile_one, sources))
    if any(code for _, code in results):
        return 1
    cxx, audio_objects, audio_sources, audio_metadata = shared_audio_build.build(compiler, args.release, args.jobs)
    if args.compile_only:
        return 0
    if args.test_attract_assets:
        test_exe = OBJECTS / "attract-integration-test.exe"
        userdir = Path(tempfile.mkdtemp(prefix="attract-game-", dir=OBJECTS))
        harness = OBJECTS / "attract-integration.o"
        subprocess.run([compiler, *common, "-c", str(SOURCE / "tests" / "attract_integration.c"),
                        "-o", str(harness)], check=True)
        command = [cxx, "-g", str(harness),
                   *(str(obj) for obj, _ in results if obj != OBJECTS / "platform" / "main.o"),
                   *(str(p) for p in audio_objects), "-o", str(test_exe),
                   *shared_audio_build.link_flags()]
        subprocess.run(command, check=True)
        return subprocess.run([str(test_exe), str(args.test_attract_assets.resolve()), str(userdir)],
                              check=False).returncode
    output = ROOT / "lameduke32.exe"
    command = [cxx, "-g", "-o", str(output), *(str(obj) for obj, _ in results),
               *(str(p) for p in audio_objects), *shared_audio_build.link_flags()]
    print("LINK lameduke32.exe", flush=True)
    result = subprocess.run(command)
    if result.returncode:
        return result.returncode
    (OBJECTS / "build.json").write_text(json.dumps({
        "compiler": subprocess.check_output([compiler, "--version"], text=True).splitlines()[0],
        "machine": machine, "flags": common,
        "sources": {str(p.relative_to(ROOT)): hashlib.sha256(p.read_bytes()).hexdigest() for p in sources + audio_sources},
        "headers": {str(p.relative_to(ROOT)): hashlib.sha256(p.read_bytes()).hexdigest() for p in headers},
        "shared_audio": audio_metadata,
        "link_command": command,
        "build_tools": {str(p.relative_to(ROOT)): hashlib.sha256(p.read_bytes()).hexdigest()
                        for p in [Path(__file__).resolve(), Path(shared_audio_build.__file__).resolve()]},
        "executable_sha256": hashlib.sha256(output.read_bytes()).hexdigest(),
    }, indent=2) + "\n")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
