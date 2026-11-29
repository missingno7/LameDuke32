"""Compare complete LDV traces from two native builds using audited pointer normalization."""
from __future__ import annotations

import argparse
import hashlib
import importlib.util
import json
from pathlib import Path
import sys

sys.dont_write_bytecode = True

import compare_native as native_compare
import dos_trace
from replay_schedule import read as read_schedule


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def load_fields(reference_work: Path):
    recon_root = next((parent for parent in (reference_work, *reference_work.parents)
                       if (parent / "tools" / "exe" / "fields.py").is_file()), None)
    if recon_root is None:
        raise ValueError("cannot locate reconstruction tools/exe/fields.py from --reference-work")
    field_path = recon_root / "tools" / "exe" / "fields.py"
    spec = importlib.util.spec_from_file_location("_lameduke_build_compare_fields", field_path)
    if spec is None or spec.loader is None:
        raise ValueError(f"cannot load audited field catalogue: {field_path}")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module.FIELDS


def bases(positions):
    return {name: entry[1] for name, entry in positions.items()}


def first_difference(name, left, right, byte_offset, fields, width, cursor):
    detail = native_compare.first_field(name, left, right, byte_offset, fields, width)
    return {"cursor": cursor, "extent": name, "byte_offset": byte_offset, **detail}


def file_record(path: Path | None):
    if path is None:
        return None
    resolved = path.resolve()
    return {"path": str(resolved), "exists": resolved.is_file(),
            "sha256": sha256(resolved) if resolved.is_file() else None,
            "bytes": resolved.stat().st_size if resolved.is_file() else 0}


def compare_schedules(left_path: Path | None, right_path: Path | None):
    if left_path is None and right_path is None:
        return {"provided": False, "equal": None, "left": None, "right": None,
                "first_difference": None, "decode_error": None}
    if left_path is None or right_path is None:
        return {"provided": True, "equal": False, "left": file_record(left_path),
                "right": file_record(right_path), "first_difference": None,
                "decode_error": "both --left-schedule and --right-schedule are required"}
    try:
        left_rows = read_schedule(left_path)
        right_rows = read_schedule(right_path)
    except Exception as error:
        return {"provided": True, "equal": False, "left": file_record(left_path),
                "right": file_record(right_path), "first_difference": None,
                "decode_error": str(error)}

    first = None
    for index, (left_row, right_row) in enumerate(zip(left_rows, right_rows)):
        if left_row != right_row:
            differing = next(key for key in left_row if left_row[key] != right_row[key])
            first = {"row": index + 1, "field": differing,
                     "left": left_row[differing], "right": right_row[differing]}
            break
    if first is None and len(left_rows) != len(right_rows):
        first = {"row": min(len(left_rows), len(right_rows)) + 1,
                 "field": "schedule.length", "left": len(left_rows),
                 "right": len(right_rows)}
    return {"provided": True, "equal": first is None,
            "left": {**file_record(left_path), "frames": len(left_rows)},
            "right": {**file_record(right_path), "frames": len(right_rows)},
            "first_difference": first, "decode_error": None}


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("left", type=Path, help="LDV0001 trace from the baseline build")
    parser.add_argument("right", type=Path, help="LDV0001 trace from the comparison build")
    parser.add_argument("demo", type=Path, help="exact DMO used by both traces")
    parser.add_argument("--reference-work", type=Path, required=True,
                        help="read-only reconstruction work path containing audited tools/exe/fields.py")
    parser.add_argument("--left-schedule", type=Path)
    parser.add_argument("--right-schedule", type=Path)
    parser.add_argument("--left-exe", type=Path)
    parser.add_argument("--right-exe", type=Path)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()

    left_path, right_path, demo = args.left.resolve(), args.right.resolve(), args.demo.resolve()
    reference_work = args.reference_work.resolve()
    widths = dos_trace.WIDTHS
    fields = load_fields(reference_work)
    pointer_widths = dict(widths)
    pointer_widths["fta_quotes"] = 13 * 32

    field_path = (next(parent for parent in (reference_work, *reference_work.parents)
                       if (parent / "tools" / "exe" / "fields.py").is_file()) /
                  "tools" / "exe" / "fields.py").resolve()
    result = {
        "format": "LameDuke32 native build differential v1",
        "status": "incomplete",
        "comparison_basis": "all audited state extents; canonical typed-pointer normalization only",
        "left": {"trace": file_record(left_path), "executable": file_record(args.left_exe)},
        "right": {"trace": file_record(right_path), "executable": file_record(args.right_exe)},
        "demo": file_record(demo),
        "reference_work": str(reference_work),
        "field_catalogue": {"path": str(field_path), "sha256": sha256(field_path)},
        "tool_sources": {},
        "expected_steps": None,
        "observed_steps": {"left": 0, "right": 0, "paired": 0},
        "extent_count": len(widths),
        "audited_extent_count": len(widths),
        "native_auxiliary_extents": [],
        "left_extent_widths_valid": None,
        "right_extent_widths_valid": None,
        "input_stream_equal": None,
        "first_input_difference": None,
        "first_difference": None,
        "first_raw_difference": None,
        "different_extents_by_step": {},
        "raw_different_extents_by_step": {},
        "first_schedule_difference": None,
        "schedule": None,
        "decode_error": None,
    }
    for filename in ("compare_native_builds.py", "compare_native.py", "dos_trace.py",
                     "replay_schedule.py"):
        source = Path(__file__).with_name(filename)
        result["tool_sources"][filename] = {"path": str(source.resolve()), "sha256": sha256(source)}

    try:
        count = dos_trace.demo_count(demo)
        result["expected_steps"] = {"minimum": count - 1, "maximum": count}
        left_iter = iter(native_compare.native_steps(left_path, demo))
        right_iter = iter(native_compare.native_steps(right_path, demo))
        left_count = right_count = paired = 0
        state_counts = result["different_extents_by_step"]
        raw_counts = result["raw_different_extents_by_step"]
        first_state = first_raw = first_input = None
        left_bases = right_bases = None
        left_widths_ok = right_widths_ok = False
        inputs_equal = True
        pointer_cache = {}

        while True:
            try:
                left_step = next(left_iter)
            except StopIteration:
                left_step = None
            except Exception as error:
                result["decode_error"] = {"side": "left", "message": str(error)}
                break
            try:
                right_step = next(right_iter)
            except StopIteration:
                right_step = None
            except Exception as error:
                result["decode_error"] = {"side": "right", "message": str(error)}
                break

            if left_step is not None:
                left_count += 1
            if right_step is not None:
                right_count += 1
            if left_step is None or right_step is None:
                break

            left_cursor, left_input, left_state, left_names, left_positions = left_step
            right_cursor, right_input, right_state, right_names, right_positions = right_step
            if left_cursor != right_cursor:
                first_state = first_state or {"cursor": paired, "field": "trace.cursor",
                                              "left": left_cursor, "right": right_cursor}
                break
            if left_input != right_input:
                inputs_equal = False
                if first_input is None:
                    byte = next(i for i, (a, b) in enumerate(zip(left_input, right_input)) if a != b)
                    first_input = {"cursor": left_cursor, "byte_offset": byte,
                                   "left_hex": left_input.hex(), "right_hex": right_input.hex()}
            if left_names != right_names:
                raise ValueError("native traces register different extent name/width tables")
            if not set(widths).issubset(left_names):
                missing_left = sorted(set(widths) - set(left_names))
                raise ValueError(f"left trace omits audited extents: {missing_left}")
            if not set(widths).issubset(right_names):
                missing_right = sorted(set(widths) - set(right_names))
                raise ValueError(f"right trace omits audited extents: {missing_right}")
            if any(left_names[name] != width for name, width in widths.items()):
                raise ValueError("left native extent widths differ from the 92-extent audited catalogue")
            if any(right_names[name] != width for name, width in widths.items()):
                raise ValueError("right native extent widths differ from the 92-extent audited catalogue")
            result["native_auxiliary_extents"] = [
                {"name": name, "width": left_names[name]}
                for name in sorted(set(left_names) - set(widths))]
            left_widths_ok = right_widths_ok = True
            if left_bases is None:
                left_bases, right_bases = bases(left_positions), bases(right_positions)

            paired += 1
            for name, width in left_names.items():
                left_offset = left_positions[name][0]
                right_offset = right_positions[name][0]
                left_raw = left_state[left_offset:left_offset + width]
                right_raw = right_state[right_offset:right_offset + width]
                if left_raw != right_raw:
                    raw_counts[name] = raw_counts.get(name, 0) + 1
                    if first_raw is None:
                        raw_offset = next(i for i in range(width) if left_raw[i] != right_raw[i])
                        first_raw = first_difference(name, left_raw, right_raw, raw_offset,
                                                     fields, width, left_cursor)
                    # Translate only pointer fields and target ranges already
                    # audited by compare_native.pointer_normalize; every other
                    # byte remains strict. Cache repeated pointer-rich pages.
                    cache_key = (name, left_raw)
                    left_normalized = pointer_cache.get(cache_key)
                    if left_normalized is None:
                        left_normalized = native_compare.pointer_normalize(
                            name, left_raw, left_bases, right_bases, pointer_widths)
                        if len(pointer_cache) >= 64:
                            pointer_cache.pop(next(iter(pointer_cache)))
                        pointer_cache[cache_key] = left_normalized
                    if left_normalized != right_raw:
                        state_counts[name] = state_counts.get(name, 0) + 1
                        if first_state is None:
                            offset = next(i for i in range(width)
                                          if left_normalized[i] != right_raw[i])
                            first_state = first_difference(name, left_normalized, right_raw,
                                                           offset, fields, width, left_cursor)

        result["observed_steps"] = {"left": left_count, "right": right_count,
                                    "paired": paired}
        result["left_extent_widths_valid"] = left_widths_ok
        result["right_extent_widths_valid"] = right_widths_ok
        result["input_stream_equal"] = inputs_equal if paired else None
        result["first_input_difference"] = first_input
        result["first_difference"] = first_state
        result["first_raw_difference"] = first_raw

        minimum, maximum = count - 1, count
        if result["decode_error"] is None and paired < minimum:
            result["decode_error"] = {"side": "comparison",
                                      "message": f"incomplete paired trace: observed {paired}, expected at least {minimum}"}
        if result["decode_error"] is None and not minimum <= left_count <= maximum:
            result["decode_error"] = {"side": "left",
                                      "message": f"observed {left_count} steps, expected {minimum} or {maximum}"}
        if result["decode_error"] is None and not minimum <= right_count <= maximum:
            result["decode_error"] = {"side": "right",
                                      "message": f"observed {right_count} steps, expected {minimum} or {maximum}"}
        if result["decode_error"] is None and left_count != right_count:
            result["first_difference"] = result["first_difference"] or {
                "cursor": paired, "field": "trace.length",
                "left_steps": left_count, "right_steps": right_count}
        if result["decode_error"] is None and first_input is not None:
            result["first_difference"] = result["first_difference"] or {
                "cursor": first_input["cursor"], "field": "effective_input",
                "byte_offset": first_input["byte_offset"],
                "left_hex": first_input["left_hex"], "right_hex": first_input["right_hex"]}
    except Exception as error:
        result["decode_error"] = {"side": "comparison", "message": str(error)}

    result["schedule"] = compare_schedules(args.left_schedule, args.right_schedule)
    if result["schedule"]["decode_error"]:
        result["decode_error"] = result["decode_error"] or {
            "side": "schedule", "message": result["schedule"]["decode_error"]}
    result["first_schedule_difference"] = result["schedule"]["first_difference"]

    if result["decode_error"] is not None:
        result["status"] = "incomplete"
        exit_code = 2
    else:
        result["status"] = "divergent" if (
            result["first_difference"] is not None or
            result["schedule"]["equal"] is False
        ) else "equal"
        exit_code = 1 if result["status"] == "divergent" else 0

    encoded = json.dumps(result, indent=2) + "\n"
    if args.output:
        output = args.output.resolve()
        output.parent.mkdir(parents=True, exist_ok=True)
        output.write_text(encoded, encoding="utf-8")
    print(encoded, end="")
    return exit_code


if __name__ == "__main__":
    raise SystemExit(main())
