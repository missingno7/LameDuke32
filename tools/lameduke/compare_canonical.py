"""Compare two complete LDC0001 recordings and their exact replay schedules."""
from __future__ import annotations

import argparse
from itertools import zip_longest
import json
from pathlib import Path
import struct

from canonical_trace import CANONICAL_EXTENTS, LDC, checked_steps
from compare_native import first_field
from compare_native_builds import compare_schedules, load_fields
from dos_trace import demo_count


def canonical_field(name, left, right, offset, fields):
    if name == "animateptr":
        element, within = divmod(offset, 12)
        label = f"animateptr[{element}].{('kind', 'index', 'field')[within // 4]}"
    elif name in ("script_tags", "hittype_tags"):
        element, within = divmod(offset, 8)
        slot = f"[{element}]" if name == "script_tags" else f"[{element // 5}][{element % 5}]"
        label = f"{name}{slot}.{('kind', 'value')[within // 4]}"
    elif name == "user_quote":
        label, element = "user_quote", None
    else:
        detail = first_field(name, left, right, offset, fields, len(left))
        detail.pop("value_kind", None)
        return detail
    start = offset - offset % 4
    return {"field": label, "element": element,
            "native_value": struct.unpack_from("<I", left, start)[0],
            "reference_value": struct.unpack_from("<I", right, start)[0]}


def compare(left, right, demo, left_schedule, right_schedule, fields):
    result = {"status": "incomplete", "steps": [0, 0], "first_difference": None,
              "decode_error": None}
    streams = [checked_steps(path, demo, LDC, CANONICAL_EXTENTS) for path in (left, right)]
    try:
        count = demo_count(demo)
        for a, b in zip_longest(*streams):
            result["steps"][0] += a is not None
            result["steps"][1] += b is not None
            if result["first_difference"] or (a and b and a[2] == b[2]):
                continue
            if a is None or b is None:
                result["first_difference"] = {"field": "cursor", "left": a[0] if a else None,
                                              "right": b[0] if b else None}
                continue
            for name, size in CANONICAL_EXTENTS.items():
                start = a[4][name][0]
                lhs, rhs = a[2][start:start + size], b[2][start:start + size]
                if lhs != rhs:
                    offset = next(i for i, (x, y) in enumerate(zip(lhs, rhs)) if x != y)
                    result["first_difference"] = {"cursor": a[0], "extent": name, "byte_offset": offset,
                                                  **canonical_field(name, lhs, rhs, offset, fields)}
                    break
        if not all(steps in (count - 1, count) for steps in result["steps"]):
            result["decode_error"] = f"expected {count - 1} or {count} inputs in each trace"
    except (OSError, ValueError, struct.error) as error:
        result["decode_error"] = str(error)
    finally:
        for stream in streams:
            stream.close()

    result["schedule"] = compare_schedules(left_schedule, right_schedule)
    result["first_schedule_difference"] = result["schedule"]["first_difference"]
    if not result["decode_error"] and not result["schedule"]["decode_error"]:
        result["status"] = ("equal" if result["first_difference"] is None and result["schedule"]["equal"]
                            else "divergent")
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("left", type=Path)
    parser.add_argument("right", type=Path)
    parser.add_argument("demo", type=Path)
    parser.add_argument("--left-schedule", type=Path, required=True)
    parser.add_argument("--right-schedule", type=Path, required=True)
    parser.add_argument("--reference-work", type=Path, required=True, help="field catalogue location")
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    fields = load_fields(args.reference_work.resolve())
    report = compare(args.left, args.right, args.demo, args.left_schedule, args.right_schedule, fields)
    encoded = json.dumps(report, indent=2) + "\n"
    if args.output:
        args.output.write_text(encoded, encoding="utf-8")
    print(encoded, end="")
    return {"equal": 0, "divergent": 1, "incomplete": 2}[report["status"]]


if __name__ == "__main__":
    raise SystemExit(main())
