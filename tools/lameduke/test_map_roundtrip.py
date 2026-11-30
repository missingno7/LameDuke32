"""Exercise the editor's v5 reader and writer on all shipped maps."""
import argparse
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile

from render_fixtures import board
from run_map_sweep import MAPS


def roundtrip(exe, source, original, guard_checks=False):
    outputs = [source.with_name(f"{source.stem}-{phase}.map") for phase in ("clean", "moved", "restored")]
    mode = "--guard-roundtrip" if guard_checks else "--roundtrip"
    run = subprocess.run([exe, mode, source.name, *(p.name for p in outputs)],
                         cwd=source.parent, capture_output=True, text=True, timeout=30)
    version, = struct.unpack_from("<I", original)
    if version == 4 and source.name.upper() in ("L9.MAP", "M8.MAP"):
        if run.returncode == 4 and all(not p.exists() for p in outputs):
            return "v4 holdover, rejected by the v5 loader", []
        return "", [f"{source.name}: expected explicit v4 rejection"]
    if run.returncode or not all(p.is_file() for p in outputs):
        return "", [f"{source.name}: exit {run.returncode}\n{run.stdout}{run.stderr}"]

    # All bytes must survive, even outside the decoded sector/wall/sprite arrays.
    first_wall = 24 + 37 * struct.unpack_from("<H", original, 20)[0]
    x, = struct.unpack_from("<i", original, first_wall)
    expected_moved = bytearray(original)
    struct.pack_into("<i", expected_moved, first_wall, x + 1)
    failures = []
    for output, expected in zip(outputs, (original, expected_moved, original)):
        actual = output.read_bytes()
        if actual != expected:
            offset = next((i for i, (a, b) in enumerate(zip(actual, expected)) if a != b),
                          min(len(actual), len(expected)))
            failures.append(f"{output.name}: differs at byte {offset} "
                            f"(expected {len(expected)} bytes, got {len(actual)})")
    return "clean, moved and restored", failures


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", type=Path, default=Path("lamemapster32.exe"))
    parser.add_argument("--assets", type=Path, required=True)
    args = parser.parse_args()
    exe = args.exe.resolve()
    maps = sorted(p for p in args.assets.iterdir() if p.suffix.lower() == ".map")
    names = {path.name.upper() for path in maps}
    expected = {f"{name}.MAP" for name in (*MAPS, "L9", "M8")}
    if missing := expected - names:
        parser.error(f"missing shipped maps: {', '.join(sorted(missing))}")

    passed = 0
    failed = []
    with tempfile.TemporaryDirectory(prefix="lamemapster-roundtrip-") as directory:
        root = Path(directory)
        for path in maps:
            source = root / path.name
            shutil.copyfile(path, source)
            original = source.read_bytes()
            status, failures = roundtrip(exe, source, original)
            failed.extend(failures)
            if not failures:
                passed += struct.unpack_from("<I", original)[0] == 5
                print(f"{path.name}: {status}")

        # Shipped maps have an empty extras block. Exercise a nonempty block
        # and a distinct opaque suffix in a copy of L1.
        l1 = (root / "L1.MAP").read_bytes()
        assert l1[-2:] == b"\0\0"
        fixture = root / "L1-extras.MAP"
        fixture_bytes = l1[:-2] + struct.pack("<H5h", 1, -2, 41, 103, 1, -1) + b"\xA5\x00\xFF"
        fixture.write_bytes(fixture_bytes)
        status, failures = roundtrip(exe, fixture, fixture_bytes)
        failed.extend(failures)
        if not failures:
            print(f"{fixture.name}: {status}, including nonempty extras and opaque trailer")

        # The floor heightmap and alternate neighbor are disk-only fields.
        fixture = root / "V5-guards.MAP"
        guarded = bytearray(board(heightmap=True, rotations=True))
        first_wall = 24 + 37
        guarded[22 + 30] = 255  # unsigned sector visibility
        struct.pack_into("<hh", guarded, first_wall + 25, 0, 1)
        fixture.write_bytes(guarded)
        status, failures = roundtrip(exe, fixture, guarded, guard_checks=True)
        failed.extend(failures)
        if not failures:
            print(f"{fixture.name}: {status}, after rejected keys, VM edits and save")

    for failure in failed:
        print(failure)
    print(f"{passed} shipped v5 maps passed, {len(failed)} failures")
    return bool(failed) or passed != 29


if __name__ == "__main__":
    raise SystemExit(main())
