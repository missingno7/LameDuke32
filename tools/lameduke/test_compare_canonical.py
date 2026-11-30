"""Exercise the canonical comparator with valid one-record divergence controls."""
from __future__ import annotations

import argparse
from pathlib import Path
import struct
import sys

sys.dont_write_bytecode = True

from canonical_trace import CANONICAL_EXTENTS, LDC, checked_steps, write_header, write_step
from compare_canonical import compare
from compare_native_builds import load_fields
from replay_schedule import read as read_schedule
from run_checkpoint import write_json


def controls(trace, demo, schedule, output, fields):
    output.mkdir(parents=True, exist_ok=True)
    records = checked_steps(trace, demo, LDC, CANONICAL_EXTENTS)
    try:
        cursor, input8, state, _, positions = next(records)
    finally:
        records.close()
    # DMO with two stored records, so one simulation record is complete.
    source = demo.read_bytes()
    count, = struct.unpack_from("<I", source, 3)
    short_demo = output / "control.dmo"
    short_demo.write_bytes(source[:3] + struct.pack("<I", 2)
                           + b"".join(source[start:start + 2] for start in range(7, 7 + 4 * count, count))
                           + source[7 + 4 * count:15 + 4 * count])

    def fixture(name, image):
        path = output / f"{name}.ldc"
        with path.open("wb") as stream:
            write_header(stream, LDC, CANONICAL_EXTENTS, 2)
            write_step(stream, cursor, input8, image, bytes(len(image)))
        return path

    schedule_row = read_schedule(schedule)[0]

    def schedule_fixture(name, row):
        path = output / f"{name}.tsv"
        path.write_text("\t".join(row) + "\n" + "\t".join(map(str, row.values())) + "\n", encoding="utf-8")
        return path

    left = fixture("original", state)
    frame = schedule_fixture("original", schedule_row)
    shifted = schedule_fixture("shifted", {**schedule_row, "totalclock": schedule_row["totalclock"] + 1})
    animation = bytearray(state)
    slot = 511
    start = positions["animateptr"][0] + slot * 12
    original_target = struct.unpack_from("<III", state, start)
    changed_target = (2, 1, 1) if original_target == (2, 0, 1) else (2, 0, 1)
    animation_field = next(field for field, before, after in
                           zip(("kind", "index", "field"), original_target, changed_target) if before != after)
    struct.pack_into("<III", animation, start, *changed_target)
    # Changing just provenance leaves the historical reference bits identical.
    tagged = bytearray(state)
    start = positions["script_tags"][0]
    assert struct.unpack_from("<I", state, start)[0] == 1, "expected the compiler end-reference tag"
    struct.pack_into("<II", tagged, start, 0, 0)
    song = bytearray(state)
    start = positions["ps"][0] + 134
    original_song, = struct.unpack_from("<I", state, start)
    struct.pack_into("<I", song, start, original_song % 50 + 1)

    checks = (
        ("identity", left, frame, "equal", None, None),
        ("animation", fixture("animation", animation), frame, "divergent",
         f"animateptr[{slot}].{animation_field}", None),
        ("tag", fixture("tag", tagged), frame, "divergent", "script_tags[0].kind", None),
        ("song", fixture("song", song), frame, "divergent", "ps[0].music", None),
        ("schedule", left, shifted, "divergent", None, "totalclock"),
    )
    results = {}
    for name, right, right_frame, status, state_field, frame_field in checks:
        result = compare(left, right, short_demo, frame, right_frame, fields)
        result["passed"] = (result["status"] == status
                            and (result["first_difference"] or {}).get("field") == state_field
                            and (result["first_schedule_difference"] or {}).get("field") == frame_field)
        results[name] = result
    passed = all(result["passed"] for result in results.values())
    write_json(output / "controls.json", {"passed": passed, "controls": results})
    return passed


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for flag in ("trace", "demo", "schedule", "reference-work", "output"):
        parser.add_argument(f"--{flag}", required=True, type=Path)
    args = parser.parse_args()
    return 0 if controls(args.trace, args.demo, args.schedule, args.output,
                         load_fields(args.reference_work.resolve())) else 1


if __name__ == "__main__":
    raise SystemExit(main())
