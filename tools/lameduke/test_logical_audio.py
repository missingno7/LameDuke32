"""Exercise logical voices, the sound-32 passenger branch and native save v2."""
from __future__ import annotations

import argparse
import filecmp
from itertools import islice, zip_longest
import json
from pathlib import Path
import shutil
import struct
import subprocess
import zlib

from canonical_trace import CANONICAL_EXTENTS, LDC, checked_steps
from render_fixtures import ROOT, board, demo, digest, load_plan

PREFILL, FOLLOW = 10, 48
SLOT = "SAVE___1.LDS"
DEVICE_CASES = ("real", "muted", "headless", "restart", "off", "fail")


def run_case(command, context, log, audio_driver=None):
    env = dict(context["env"])
    if audio_driver is None:
        env.pop("SDL_AUDIODRIVER", None)
    else:
        env["SDL_AUDIODRIVER"] = audio_driver
    with log.open("wb") as output:
        result = subprocess.run(list(map(str, command)), cwd=context["cwd"], env=env,
                                stdout=output, stderr=subprocess.STDOUT, timeout=120)
    if result.returncode:
        raise RuntimeError(f"{result.returncode} from {command[0]}: {log}\n"
                           + log.read_text(errors="replace")[-4000:])


def build(context, output):
    plan = context["plan"]
    prefix = plan["compilers"]["CC"]["command"]
    compile_c = plan["components"]["lameduke_game"]["compile_c"]
    if compile_c[:len(prefix)] != prefix:
        raise ValueError("Unexpected CC prefix in build plan")
    compiler = [*context["compilers"]["CC"], *compile_c[len(prefix):]]
    obj = output / "logical_audio.o"
    exe = output / "logical_audio.exe"
    run_case([*compiler, "-c", ROOT / "source/lameduke/tests/logical_audio.c", "-o", obj],
             context, output / "compile.log")
    objects = [p for p in context["objects"] if p.name != "main.o"]
    run_case([*context["compilers"]["CXX"], obj, *objects, *context["link_flags"], "-o", exe],
             context, output / "link.log")
    return exe


def same_trace(left, right):
    for name in ("state.ldc", "sound.tsv"):
        if not filecmp.cmp(left / name, right / name, shallow=False):
            raise AssertionError(f"{name} differs between {left} and {right}")


def compare_continuation(full, loaded):
    states = islice(checked_steps(full / "state.ldc", full / "inputs.dmo", LDC, CANONICAL_EXTENTS), PREFILL, None)
    restored = checked_steps(loaded / "state.ldc", loaded / "inputs.dmo", LDC, CANONICAL_EXTENTS)
    count = 0
    for left, right in zip_longest(states, restored):
        if left is None or right is None or left[1:] != right[1:]:
            raise AssertionError(f"Restored canonical state differs at continuation step {count}")
        count += 1
    if count != FOLLOW:
        raise AssertionError(f"Expected {FOLLOW} continuation steps, got {count}")
    if (full / "sound.tsv").read_bytes().splitlines()[PREFILL:] != (loaded / "sound.tsv").read_bytes().splitlines():
        raise AssertionError("Restored voice state differs")


def verify_profile(context, assets, output, audio_driver):
    exe = build(context, output)

    def run(operation, device, save=None):
        case = output / f"{operation}-{device}"
        case.mkdir()
        if operation == "demo":
            inputs = assets / "MYDEMO_0.DMO"
        else:
            (case / "L1.MAP").write_bytes(board())
            inputs = case / "inputs.dmo"
            demo(inputs, FOLLOW if operation == "load" else PREFILL + FOLLOW)
        if save is not None:
            (case / SLOT).write_bytes(save)
        driver = "lameduke-missing-audio-driver" if device == "fail" else audio_driver
        run_case([exe, assets, case, operation, device, inputs], context, case / "run.log", driver)
        print(f"{output.name} {case.name} passed", flush=True)
        return case

    run("pool", "headless")
    run("disabled", "headless")
    train = {device: run("train", device) for device in DEVICE_CASES}
    corpus = {device: run("demo", device) for device in DEVICE_CASES}
    for cases in (train, corpus):
        for path in cases.values():
            same_trace(cases["real"], path)

    save = (train["real"] / SLOT).read_bytes()
    if struct.unpack_from("<I", save, 8)[0] != 2:
        raise AssertionError("Expected native save v2")
    for path in train.values():
        if (path / SLOT).read_bytes() != save:
            raise AssertionError(f"Active sound-32 save differs for {path}")
    compare_continuation(train["real"], run("load", "headless", save))
    compare_continuation(train["real"], run("load", "real", save))
    old_version = bytearray(save)
    struct.pack_into("<I", old_version, 8, 1)
    struct.pack_into("<I", old_version, len(save)-4, zlib.crc32(old_version[:-4]))
    run("reject-v1", "headless", old_version)
    return {"plan": str(context["path"]), "audio_driver": audio_driver or "SDL default endpoint",
            "train": digest(train["real"] / "state.ldc"), "train_audio": digest(train["real"] / "sound.tsv"),
            "active_save": digest(train["real"] / SLOT), "demo": digest(corpus["real"] / "state.ldc"),
            "demo_audio": digest(corpus["real"] / "sound.tsv")}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--assets", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--plan", action="append", type=Path, required=True,
                        help="built configuration.json, repeat for each architecture/profile")
    parser.add_argument("--sdl-audio-driver", help="override the SDL output driver for diagnostics")
    args = parser.parse_args()
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    assets = args.assets.resolve(strict=True)
    results = {}
    for index, path in enumerate(args.plan):
        context = load_plan(path)
        flags = context["plan"]["components"]["lameduke_game"]["compile_c"]
        arch = context["plan"]["compilers"]["CC"]["machine"].split("-")[0]
        profile = "debug" if "-O0" in flags else "release"
        work = output / f"{arch}-{profile}"
        work.mkdir()
        results[work.name] = verify_profile(context, assets, work, args.sdl_audio_driver)
        (output / "summary.json").write_text(json.dumps(results, indent=2) + "\n", encoding="utf-8")
        if index:
            baseline = next(iter(results.values()))
            for key in ("train", "train_audio", "active_save", "demo", "demo_audio"):
                if results[work.name][key] != baseline[key]:
                    raise AssertionError(f"{key} differs across architectures or build profiles")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
