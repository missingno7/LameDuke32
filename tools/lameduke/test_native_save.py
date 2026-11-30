"""Verify native save continuation across processes and transactional rejection."""
from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile
import zlib

import native_build

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / "source/lameduke/reference"
HEADER_BYTES = 36
ACTOR_BYTES = 4096 * 5 * 12
ANIMWALL_BYTES = 256 * 6
ANIMATION_BYTES = 22
SLOT = "SAVE___1.LDS"


def checksum(data):
    return bytes(data[:-4]) + struct.pack("<I", zlib.crc32(data[:-4]))


def change_word(data, offset, word):
    changed = bytearray(data)
    struct.pack_into("<I", changed, offset, word)
    return checksum(changed)


def controls(save):
    animation_count, = struct.unpack_from("<i", save, HEADER_BYTES + 12)
    actors = len(save) - 4 - animation_count * ANIMATION_BYTES - ANIMWALL_BYTES - ACTOR_BYTES
    assert 0 < animation_count < 512 and actors > HEADER_BYTES
    # First cell payload: bits, kind, word index. A bad tagged index must
    # reach semantic validation with a valid CRC.
    bad_actor = change_word(save, actors + 4, 1)
    bad_actor = change_word(bad_actor, actors + 8, 6144)
    return {
        "truncated-header": (save[:12], "Truncated save header"),
        "truncated-payload": (save[:-1], "Truncated save payload"),
        "checksum": (save[:-1] + bytes([save[-1] ^ 1]), "Save checksum mismatch"),
        "con-content": (change_word(save, 20, struct.unpack_from("<I", save, 20)[0] ^ 1),
                        "Save CON content mismatch"),
        "board-content": (change_word(save, 28, struct.unpack_from("<I", save, 28)[0] ^ 1),
                          "Save board content mismatch"),
        "version": (change_word(save, 8, 99), "Unsupported native save version 99"),
        "semantic-version": (change_word(save, 12, 99), "Unsupported save CON semantic version 99"),
        "oversized": (change_word(save, 16, (1 << 20) + 1), "Save payload is oversized"),
        "trailing-data": (save + b"x", "Oversized save file"),
        "actor-reference": (bad_actor, "Invalid save actor reference at row 0 cell 0"),
        "foreign": (b"FOREIGN\0", "Unrecognized save format"),
        "legacy": (None, "Legacy .SAV slot"),
    }


def compare(left, right):
    a, b = left.read_bytes(), right.read_bytes()
    if a != b:
        first = next((i for i, (x, y) in enumerate(zip(a, b)) if x != y), min(len(a), len(b)))
        raise AssertionError(f"{left.name} and {right.name} differ at byte {first} ({len(a)}, {len(b)} bytes)")
    return hashlib.sha256(a).hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--assets", required=True, type=Path)
    parser.add_argument("--cc", default="C:/msys64/mingw32/bin/gcc.exe" if os.name == "nt" else "cc")
    parser.add_argument("--mode", choices=("debug", "release", "both"), default="both")
    args = parser.parse_args()
    cc = Path(shutil.which(args.cc) or args.cc).resolve()
    os.environ["PATH"] = str(cc.parent) + os.pathsep + os.environ.get("PATH", "")
    assets = args.assets.resolve(strict=True)
    destination = ROOT / "obj/lameduke/native-save"
    destination.mkdir(parents=True, exist_ok=True)
    out = Path(tempfile.mkdtemp(prefix="check-", dir=destination))
    print(out, flush=True)
    runs, verification = [], {}

    def run(command):
        argv = list(map(str, command))
        result = subprocess.run(argv, cwd=ROOT, text=True, capture_output=True, timeout=120)
        runs.append({"argv": argv, "exit_code": result.returncode,
                     "stdout": result.stdout, "stderr": result.stderr})
        (out / "runs.json").write_text(json.dumps(runs, indent=2) + "\n")
        if result.returncode:
            raise RuntimeError(result.stdout + "\n" + result.stderr)
        return result.stdout.strip()

    for mode in (("debug", "release") if args.mode == "both" else (args.mode,)):
        work = out / mode
        work.mkdir()
        plan = native_build.build(str(cc), mode == "release", 8, "lameduke-reference-objects", {"PRETTY_OUTPUT": "0"})
        obj = work / "native_save.o"
        run([*plan["components"]["ldreference_game"]["compile_c"], "-c", SOURCE / "tests/native_save.c", "-o", obj])
        objects = [p for p in native_build.objects(plan) if p.name != "main.o"]
        linker = [*plan["compilers"]["CXX"]["command"], obj, *objects, *native_build.link_flags(plan)]
        writer, reader = work / "writer.exe", work / "reader.exe"
        run([*linker, "-o", writer, "-Wl,--disable-dynamicbase,--image-base,0x400000"])
        run([*linker, "-o", reader, "-Wl,--disable-dynamicbase,--image-base,0x1800000"])

        profile = work / "profile"
        profile.mkdir()
        original = profile / "SAVE___1.SAV"
        original.write_bytes(b"previous slot")
        saved = run([writer, assets, profile, "save"])
        loaded = run([reader, assets, profile, "load"])
        assert saved.split("script address ")[1] != loaded.split("script address ")[1]
        assert original.read_bytes() == b"previous slot"
        assert not list(profile.glob("*.tmp"))
        slot = (profile / SLOT).read_bytes()
        assert slot.startswith(b"LDSAVE\0\0") and len(slot) == HEADER_BYTES + struct.unpack_from("<I", slot, 16)[0] + 4
        frames = [compare(profile / f"save-{i:03}.lds", profile / f"load-{i:03}.lds") for i in range(41)]
        assert len(set(frames)) == len(frames), "state must advance each tick"

        negatives = {}
        for name, (data, expected) in controls(slot).items():
            negative = work / name
            negative.mkdir()
            if data is None:
                (negative / "SAVE___1.SAV").write_bytes(original.read_bytes())
            else:
                (negative / SLOT).write_bytes(data)
            run([reader, assets, negative, "reject", expected])
            negatives[name] = compare(negative / "before-000.lds", negative / "after-000.lds")
        verification[mode] = {"checkpoint_and_tick_sha256": frames, "negative_control_sha256": negatives}
        print(f"{mode}: checkpoint and 40 continued ticks identical; {len(negatives)} load rejections leave state intact",
              flush=True)

    receipt = out / "receipt.json"
    receipt.write_text(json.dumps({"runs": runs, "verification": verification}, indent=2) + "\n")
    print(receipt)


if __name__ == "__main__":
    main()
