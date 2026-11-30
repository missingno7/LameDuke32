"""Exercise song IDs, the chat buffer reference and the legacy save boundary."""
from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

import native_build

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / "source/lameduke"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cc", default="C:/msys64/mingw32/bin/gcc.exe" if os.name == "nt" else "cc")
    parser.add_argument("--semantics-only", action="store_true")
    args = parser.parse_args()
    cc = Path(shutil.which(args.cc) or args.cc).resolve()
    os.environ["PATH"] = str(cc.parent) + os.pathsep + os.environ.get("PATH", "")
    destination = ROOT / "obj/lameduke/text-refs"
    destination.mkdir(parents=True, exist_ok=True)
    out = Path(tempfile.mkdtemp(prefix="check-", dir=destination))
    runs = []

    def run(command):
        argv = [str(item) for item in command]
        result = subprocess.run(argv, cwd=ROOT, capture_output=True, text=True, timeout=120)
        runs.append({"argv": argv, "exit_code": result.returncode, "stdout": result.stdout, "stderr": result.stderr})
        (out / "runs.json").write_text(json.dumps(runs, indent=2) + "\n")
        if result.returncode:
            raise RuntimeError(result.stdout + "\n" + result.stderr)
        return result.stdout.strip()

    test = SOURCE / "tests/text_ref.c"
    for opt in ("-O0", "-O2"):
        exe = out / (opt[1:] + (".exe" if os.name == "nt" else ""))
        run([cc, "-std=c99", opt, "-Wall", "-Wextra", "-Werror", "-I" + str(SOURCE / "include"),
             test, SOURCE / "game/text_ref.c", "-o", exe])
        print(run([exe]), flush=True)

    if not args.semantics_only:
        data = out / "data"
        data.mkdir()
        for release in (False, True):
            mode = "release" if release else "debug"
            plan = native_build.build(str(cc), release, 8, "lameduke-objects", {"PRETTY_OUTPUT": "0"})
            obj, exe = out / (mode + ".o"), out / (mode + ".exe")
            run([*plan["components"]["lameduke_game"]["compile_c"], "-DLD_TEXT_GAME_TEST", "-c", test, "-o", obj])
            objects = [p for p in native_build.objects(plan) if p.name != "main.o"]
            wraps = ["playmusic", "ld_music_set_volume", "getpacket", "overwritesprite", "saveboard", "loadboard"]
            run([*plan["compilers"]["CXX"]["command"], obj, *objects, "-o", exe, *native_build.link_flags(plan),
                 *("-Wl,--wrap=" + name for name in wraps)])
            print(run([exe, data, out / ("user-" + mode)]), flush=True)
    print(out / "runs.json")


if __name__ == "__main__":
    main()
