"""Run focused positive/negative controls for the native build comparator."""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import struct
import subprocess
import sys

sys.dont_write_bytecode = True
from replay_schedule import read as read_schedule


def sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def extent_table(data: bytearray):
    if data[:8] != b"LDV0001\0":
        raise ValueError("unsupported native trace format")
    state_size, extent_count, _ = struct.unpack_from("<III", data, 8)
    position = 20
    extents = {}
    state_offset = 0
    for _ in range(extent_count):
        entry_start = position
        name_length, size, address = struct.unpack_from("<HII", data, position)
        name_start = position + 10
        name = bytes(data[name_start:name_start + name_length]).decode("ascii")
        extents[name] = {"entry_start": entry_start, "name_start": name_start,
                         "size": size, "address": address,
                         "state_offset": state_offset}
        position = name_start + name_length
        state_offset += size
    if state_offset != state_size:
        raise ValueError("input trace extent table is malformed")
    return state_size, extent_count, extents, position


def first_step_pages(data: bytearray, steps_start: int):
    position = steps_start + 12  # ordinal and effective eight-byte input
    while True:
        page = struct.unpack_from("<I", data, position)[0]
        position += 4
        if page == 0xFFFFFFFF:
            return
        length = struct.unpack_from("<H", data, position)[0]
        position += 2
        payload = position
        yield page, length, payload
        position += length


def frame_end_offsets(data: bytearray, steps_start: int):
    offsets = []
    position = steps_start
    while position < len(data):
        if position + 12 > len(data):
            raise ValueError("truncated step header while preparing prefix control")
        position += 12
        while True:
            if position + 4 > len(data):
                raise ValueError("truncated page list while preparing prefix control")
            page = struct.unpack_from("<I", data, position)[0]
            position += 4
            if page == 0xFFFFFFFF:
                offsets.append(position)
                break
            if position + 2 > len(data):
                raise ValueError("truncated page length while preparing prefix control")
            length = struct.unpack_from("<H", data, position)[0]
            position += 2 + length
            if position > len(data):
                raise ValueError("truncated page payload while preparing prefix control")
    return offsets


def mutate_sprite_x(source: Path, destination: Path):
    data = bytearray(source.read_bytes())
    _state_size, _count, extents, steps_start = extent_table(data)
    sprite = extents.get("sprite")
    if sprite is None:
        raise ValueError("input trace has no sprite extent")
    sprite_start = sprite["state_offset"]
    sprite_end = sprite_start + sprite["size"]
    mutation = None
    for page, length, payload in first_step_pages(data, steps_start):
        low, high = max(page, sprite_start), min(page + length, sprite_end)
        if low >= high:
            continue
        row = max(0, (low - sprite_start + 37) // 38)
        candidate = sprite_start + row * 38
        if candidate + 4 <= high:
            mutation = payload + candidate - page
            break
    if mutation is None:
        raise ValueError("first step has no changed sprite x field for numeric control")
    data[mutation] ^= 0x40
    destination.write_bytes(data)
    return {"file_offset": mutation, "state_extent": "sprite",
            "field_byte": (mutation,)}


def first_step_state(data: bytearray, steps_start: int, state_size: int):
    state = bytearray(state_size)
    for page, length, payload in first_step_pages(data, steps_start):
        state[page:page + length] = data[payload:payload + length]
    return state


def mutate_first_step_word(source: Path, destination: Path, extent_name: str,
                           byte_offset: int, replacement: int):
    data = bytearray(source.read_bytes())
    _state_size, _count, extents, steps_start = extent_table(data)
    extent = extents.get(extent_name)
    if extent is None or byte_offset < 0 or byte_offset + 4 > extent["size"]:
        raise ValueError(f"invalid word target {extent_name}[{byte_offset}]")
    state_offset = extent["state_offset"] + byte_offset
    target_payload = None
    for page, length, payload in first_step_pages(data, steps_start):
        if page <= state_offset and state_offset + 4 <= page + length:
            target_payload = payload + state_offset - page
            break
    if target_payload is None:
        raise ValueError(f"first step does not store {extent_name} byte {byte_offset}")
    original, = struct.unpack_from("<I", data, target_payload)
    if original == replacement:
        raise ValueError(f"mutation leaves {extent_name} word unchanged")
    struct.pack_into("<I", data, target_payload, replacement)
    destination.write_bytes(data)
    return {"extent": extent_name, "byte_offset": byte_offset,
            "original": original, "replacement": replacement}


def find_reference_words(trace: Path):
    data = bytearray(trace.read_bytes())
    state_size, _count, extents, steps_start = extent_table(data)
    state = first_step_state(data, steps_start, state_size)
    script = extents.get("script")
    hittype = extents.get("hittype")
    if script is None or hittype is None:
        raise ValueError("input trace lacks script or hittype extent")
    base, end = script["address"], script["address"] + script["size"]
    if base > 0xFFFFFFFF or end > 0x100000000:
        raise ValueError("script observation extent is not representable")

    action_target = None
    actor_offset = hittype["state_offset"]
    for row in range(4096):
        cell_offset = row * 20 + 4 * 4  # ACTOR_ACTION_PTR == hittype[row][4]
        value, = struct.unpack_from("<I", state, actor_offset + cell_offset)
        if base <= value < end and (value - base) % 4 == 0 and value + 4 < end:
            action_target = {"byte_offset": cell_offset, "value": value,
                             "row": row, "cell": 4}
            break
    if action_target is None:
        raise ValueError("first frame contains no valid action-cell script reference")

    script_target = None
    script_offset = script["state_offset"]
    for word in range(script["size"] // 4):
        offset = word * 4
        value, = struct.unpack_from("<I", state, script_offset + offset)
        if base <= value < end and (value - base) % 4 == 0 and value + 4 < end:
            script_target = {"byte_offset": offset, "value": value, "word": word}
            break
    if script_target is None:
        raise ValueError("first frame contains no valid script reference word")
    return action_target, script_target


def prepare_prefix(source: Path, destination: Path, step_count: int):
    data = bytearray(source.read_bytes())
    _size, _count, _extents, steps_start = extent_table(data)
    ends = frame_end_offsets(data, steps_start)
    if step_count < 1 or step_count >= len(ends):
        raise ValueError("prefix control step count must be positive and shorter than the trace")
    destination.write_bytes(data[:ends[step_count - 1]])


def mutate_extent_name(source: Path, destination: Path):
    data = bytearray(source.read_bytes())
    _size, _count, extents, _steps_start = extent_table(data)
    position = extents["ps"]["name_start"]
    data[position] = ord("q")
    destination.write_bytes(data)


def mutate_extent_size(source: Path, destination: Path):
    data = bytearray(source.read_bytes())
    _size, _count, extents, _steps_start = extent_table(data)
    position = extents["ps"]["entry_start"] + 2
    size, = struct.unpack_from("<I", data, position)
    struct.pack_into("<I", data, position, size + 4)
    destination.write_bytes(data)


def mutate_schedule(source: Path, destination: Path):
    rows = read_schedule(source)
    rows[0]["irq_requests"] = max(rows[0]["irq_requests"] + 1,
                                  rows[0]["irq_entries"])
    columns = ("frame", "cursor", "totalclock", "lockclock", "irq_requests", "irq_entries")
    lines = ["\t".join(columns)]
    lines.extend("\t".join(str(row[key]) for key in columns) for row in rows)
    destination.write_text("\n".join(lines) + "\n", encoding="utf-8")


def invoke(args, left, right, output, left_schedule=None, right_schedule=None):
    tool = Path(__file__).with_name("compare_native_builds.py").resolve()
    command = [sys.executable, "-B", str(tool), str(left), str(right), str(args.demo),
               "--reference-work", str(args.reference_work)]
    if left_schedule:
        command += ["--left-schedule", str(left_schedule)]
    if right_schedule:
        command += ["--right-schedule", str(right_schedule)]
    command += ["--output", str(output)]
    process = subprocess.run(command, capture_output=True, text=True)
    try:
        report = json.loads(output.read_text(encoding="utf-8"))
    except Exception as error:
        report = {"status": "no-report", "error": str(error),
                  "stdout": process.stdout, "stderr": process.stderr}
    return {"exit_code": process.returncode, "report": report,
            "stderr": process.stderr, "command": command}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--trace", type=Path, required=True)
    parser.add_argument("--demo", type=Path, required=True)
    parser.add_argument("--schedule", type=Path, required=True)
    parser.add_argument("--reference-work", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()

    for path in (args.trace, args.demo, args.schedule, args.reference_work):
        if not path.exists():
            parser.error(f"required input does not exist: {path}")
    output = args.output.resolve()
    if output.exists() and (not output.is_dir() or any(output.iterdir())):
        parser.error(f"--output must be fresh or empty: {output}")
    output.mkdir(parents=True, exist_ok=True)
    controls = output / "controls"
    controls.mkdir()

    same = args.trace.resolve()
    numeric = controls / "numeric-byte.ldv"
    mutate_info = mutate_sprite_x(same, numeric)
    prefix_left, prefix_right = controls / "prefix-left.ldv", controls / "prefix-right.ldv"
    prepare_prefix(same, prefix_left, 10)
    prepare_prefix(same, prefix_right, 10)
    missing = controls / "missing-extent.ldv"
    changed = controls / "changed-extent-width.ldv"
    mutate_extent_name(same, missing)
    mutate_extent_size(same, changed)
    bad_schedule = controls / "changed-schedule.tsv"
    mutate_schedule(args.schedule, bad_schedule)

    action_target, script_target = find_reference_words(same)
    changed_action = controls / "changed-action-cell.ldv"
    action_mutation = mutate_first_step_word(
        same, changed_action, "hittype", action_target["byte_offset"],
        action_target["value"] + 4)
    changed_script_reference = controls / "changed-script-reference-word.ldv"
    script_mutation = mutate_first_step_word(
        same, changed_script_reference, "script", script_target["byte_offset"],
        script_target["value"] + 4)

    definitions = [
        ("positive_same_trace", same, same, args.schedule, args.schedule,
         "equal", 0),
        ("numeric_state_byte", numeric, same, args.schedule, args.schedule,
         "divergent", 1),
        ("changed_action_cell", changed_action, same, args.schedule, args.schedule,
         "divergent", 1),
        ("changed_script_reference_word", changed_script_reference, same,
         args.schedule, args.schedule, "divergent", 1),
        ("same_truncated_prefix", prefix_left, prefix_right, None, None,
         "incomplete", 2),
        ("missing_extent_name", missing, same, None, None,
         "incomplete", 2),
        ("changed_extent_width", changed, same, None, None,
         "incomplete", 2),
        ("mismatched_schedule", same, same, bad_schedule, args.schedule,
         "divergent", 1),
    ]
    cases = []
    for name, left, right, left_schedule, right_schedule, expected_status, expected_exit in definitions:
        report_path = controls / f"{name}.json"
        actual = invoke(args, left, right, report_path, left_schedule, right_schedule)
        status = actual["report"].get("status")
        passed = actual["exit_code"] == expected_exit and status == expected_status
        if name == "numeric_state_byte":
            diff = actual["report"].get("first_difference") or {}
            passed = passed and diff.get("extent") == "sprite" and diff.get("field", "").endswith(".x")
        if name == "changed_action_cell":
            diff = actual["report"].get("first_difference") or {}
            passed = passed and diff.get("extent") == "hittype"
        if name == "changed_script_reference_word":
            diff = actual["report"].get("first_difference") or {}
            passed = passed and diff.get("extent") == "script"
        if name == "mismatched_schedule":
            passed = passed and actual["report"].get("first_schedule_difference") is not None
        cases.append({"name": name, "expected_status": expected_status,
                      "expected_exit_code": expected_exit, "passed": passed,
                      "receipt": str(report_path.resolve()),
                      "report_status": status, "exit_code": actual["exit_code"],
                      "first_difference": actual["report"].get("first_difference"),
                      "decode_error": actual["report"].get("decode_error"),
                      "first_schedule_difference": actual["report"].get("first_schedule_difference"),
                      "stderr": actual["stderr"]})

    result = {"format": "LameDuke32 native build comparator controls v1",
              "trace": {"path": str(same), "sha256": sha256(same)},
              "demo": {"path": str(args.demo.resolve()), "sha256": sha256(args.demo.resolve())},
              "schedule": {"path": str(args.schedule.resolve()), "sha256": sha256(args.schedule.resolve())},
              "numeric_mutation": mutate_info,
              "action_cell_target": action_target, "action_cell_mutation": action_mutation,
              "script_reference_target": script_target,
              "script_reference_mutation": script_mutation,
              "cases": cases,
              "passed": all(case["passed"] for case in cases)}
    receipt = output / "controls.json"
    receipt.write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
    print(json.dumps({"receipt": str(receipt.resolve()), "passed": result["passed"],
                      "cases": [{"name": case["name"], "passed": case["passed"],
                                 "status": case["report_status"]} for case in cases]}, indent=2))
    return 0 if result["passed"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
