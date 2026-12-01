"""Verify module save continuation, detached sprites and v2 compatibility across processes."""

from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import re
import shlex
import struct
import subprocess
import tempfile

from test_native_save import change_word, checksum, compare, controls

ROOT = Path(__file__).resolve().parents[2]
FIXTURE = ROOT / "source/lameduke/tests/savegame_fixture.cpp"
SLOT = "game0000.lds"

SECTOR_HEADS_OFFSET = struct.calcsize(
    "<36x"                        # LDS header
    "hh"                          # WORLD_FIELDS
    "hhiiB"                       # LIVE_FIELDS
    "iB"                          # RNG_FIELDS
    "IhiiiIBhhhhhihhIhhBBiiiii"    # SESSION_FIELDS
)
LIST_HEAD_BYTES = 2 * (1024 + 1)
SPRITE_LINK_BYTES = 2 * 4096
SECTOR_PREV_OFFSET = SECTOR_HEADS_OFFSET + 2 * LIST_HEAD_BYTES
SECTOR_NEXT_OFFSET = SECTOR_PREV_OFFSET + 2 * SPRITE_LINK_BYTES


def detached_controls(slot, head, tail):
    def replace_link(offset, sprite, value):
        edited = bytearray(slot)
        struct.pack_into("<h", edited, offset + 2 * sprite, value)
        return checksum(edited)

    return {
        "detached-two-heads": replace_link(SECTOR_PREV_OFFSET, tail, -1),
        "detached-no-head": replace_link(SECTOR_PREV_OFFSET, head, tail),
        "detached-cycle": replace_link(SECTOR_NEXT_OFFSET, tail, head),
    }


def build_fixture(log: Path, port: str, output: Path):
    commands = log.read_text(encoding="utf-8", errors="replace").splitlines()
    compile_cmd = link_cmd = None
    for line in commands:
        if "g++.exe " not in line:
            continue
        if " -c " in line and "lameduke.cpp -o " in line:
            compile_cmd = shlex.split(line)
        if f" -o {port} " in line:
            link_cmd = shlex.split(line)
    if compile_cmd is None or link_cmd is None:
        raise ValueError("Expected the module entry compile and executable link commands in the make log")

    source_index = compile_cmd.index("-c") + 1
    module = Path(compile_cmd[source_index]).parent
    original = compile_cmd[compile_cmd.index("-o") + 1]
    fixture = str(output / "savegame_fixture.o")
    compile_cmd[source_index] = str(FIXTURE)
    compile_cmd[compile_cmd.index("-o") + 1] = fixture
    compile_cmd.insert(source_index - 1, f"-I{module.as_posix()}")
    link_cmd[link_cmd.index(original)] = fixture
    if "-save-temps=obj" in link_cmd:
        link_cmd.remove("-save-temps=obj")
    if "-dumpdir" in link_cmd:
        dump_index = link_cmd.index("-dumpdir")
        del link_cmd[dump_index:dump_index + 2]
    env = dict(os.environ)
    env["PATH"] = str(Path(compile_cmd[0]).resolve().parent) + os.pathsep + env["PATH"]
    subprocess.run(compile_cmd, cwd=ROOT, env=env, check=True, timeout=120)

    executables = []
    for label, base in (("writer", "0x400000"), ("reader", "0x1800000")):
        executable = output / f"{label}.exe"
        link_cmd[link_cmd.index("-o") + 1] = str(executable)
        subprocess.run([*link_cmd, f"-Wl,--disable-dynamicbase,--image-base,{base}"],
                       cwd=ROOT, env=env, check=True, timeout=180)
        executables.append(executable)
    return executables


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--assets", required=True, type=Path)
    parser.add_argument("--build-log", type=Path, required=True,
                        help="verbose make log containing the module entry compile and link commands")
    parser.add_argument("--port", default="lameduke32.exe", help="link target name from the build log")
    parser.add_argument("--check-audio", action="store_true", help="also check real and unavailable AudioLib output")
    parser.add_argument("--output", type=Path, default=ROOT / "obj/lameduke/shared-save")
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    output = Path(tempfile.mkdtemp(prefix="check-", dir=args.output.resolve()))
    assets = args.assets.resolve(strict=True)
    writer, reader = build_fixture(args.build_log, args.port, output)

    def run(exe, profile, *argv, env=None):
        profile.mkdir(exist_ok=True)
        result = subprocess.run([exe, assets, profile, *argv], cwd=ROOT, env=env, capture_output=True, timeout=120)
        (profile / f"{argv[0]}.log").write_bytes(result.stdout + result.stderr)
        if result.returncode:
            raise RuntimeError(result.stdout.decode(errors="replace") + result.stderr.decode(errors="replace"))
        return result.stdout.decode(errors="replace")

    profile = output / "profile"
    run(writer, profile, "save")
    run(reader, profile, "load")
    slot = (profile / SLOT).read_bytes()
    version, _, size = struct.unpack_from("<III", slot, 8)
    assert slot[:8] == b"LDSAVE\0\0" and version == 3
    assert len(slot) == 36 + size + 4 and slot[-5] == 0  # Headless writer
    assert not list(profile.glob("*.tmp"))
    frames = [compare(profile / f"save-{i:03}.lds", profile / f"load-{i:03}.lds") for i in range(41)]
    assert len(set(frames)) == len(frames)

    # V3 appends the preview to the original v2 payload. Strip the trailer
    # and recompute the existing header and checksum to exercise v2 decoding.
    v2_slot = change_word(change_word(slot[:-5] + slot[-4:], 8, 2), 16, size - 1)
    old = output / "version-2"
    old.mkdir()
    (old / SLOT).write_bytes(v2_slot)
    run(reader, old, "load")
    assert [compare(profile / f"save-{i:03}.lds", old / f"load-{i:03}.lds") for i in range(41)] == frames

    detached = output / "detached"
    witness = run(writer, detached, "detached-save")
    head, tail = map(int, re.search(r"Detached tracers (\d+) (\d+)", witness).groups())
    run(reader, detached, "detached-load")
    detached_trace = compare(detached / "detached-before.ldc", detached / "detached-after.ldc")
    detached_slot = (detached / SLOT).read_bytes()
    assert struct.unpack_from("<I", detached_slot, 8)[0] == 3
    assert struct.unpack_from("<h", detached_slot, SECTOR_PREV_OFFSET + tail * 2)[0] == head
    assert struct.unpack_from("<h", detached_slot, SECTOR_NEXT_OFFSET + head * 2)[0] == tail

    rejections = {}
    cases = controls(v2_slot)
    cases["thumbnail-flag"] = (checksum(slot[:-5] + b"\x02" + slot[-4:]), "Invalid save thumbnail flag")
    cases["thumbnail-truncated"] = (checksum(slot[:-5] + b"\x01" + slot[-4:]), "Truncated save state")
    cases.update({name: (data, "Invalid save sprite sector list")
                  for name, data in detached_controls(detached_slot, head, tail).items()})
    for case, (data, error) in cases.items():
        negative = output / case
        negative.mkdir()
        if data is None:
            (negative / "SAVE___1.SAV").write_bytes(b"original raw slot")
        else:
            (negative / SLOT).write_bytes(data)
        run(reader, negative, "reject", error)
        rejections[case] = compare(negative / "before-000.lds", negative / "after-000.lds")

    audio = {}
    if args.check_audio:
        real = output / "audio-real"
        unavailable = output / "audio-unavailable"
        env = dict(os.environ)
        env.pop("SDL_AUDIODRIVER", None)
        run(writer, real, "audio", env=env)
        run(reader, unavailable, "audio-unavailable", env=dict(env, SDL_AUDIODRIVER="unavailable"))
        for profile in (real, unavailable):
            initial = profile / "before-000.lds"
            audio[profile.name] = [compare(initial, profile / f"{stage}-000.lds")
                                   for stage in ("after", "disabled")]
        assert audio[real.name] == audio[unavailable.name]

    for path in output.glob("*/*-???.lds"):
        path.unlink()
    receipt = output / "receipt.json"
    receipt.write_text(json.dumps({"continuation": frames, "detached_canonical": detached_trace,
                                   "rejections": rejections, "audio": audio}, indent=2) + "\n")
    print(f"V2 and v3 save checkpoints and 40 continued steps are identical. {len(rejections)} rejections preserved state.")
    print("Detached tracer canonical state matched on manual, quick and automatic slots and after the tracer update.")
    print(receipt)


if __name__ == "__main__":
    main()
