#!/usr/bin/env python3
"""Compare LDP0003 semantic presentation records."""
import argparse
from collections import Counter, defaultdict
from itertools import zip_longest
import json
from pathlib import Path
from struct import Struct


SURFACE = "index picnum overpicnum shade palette xpanning ypanning base_picnum cstat xrepeat yrepeat part"
SCHEMA = {
    1: ("frame", "number cursor clock"),
    2: ("end", ""),
    3: ("pass", "target x y z angle horizon sector clock"),
    4: ("sprite", "index picnum cstat palette shade x y z xrepeat yrepeat xoffset yoffset "
                  "appearance_picnum angle base_picnum renderer_cstat"),
    5: ("wall", SURFACE),
    6: ("mask", SURFACE),
    7: ("ceiling", SURFACE),
    8: ("floor", SURFACE),
    9: ("overlay", "tile x y zoom angle shade palette orientation left top right bottom anchor"),
    10: ("palette", "index brightness flash_r flash_g flash_b flash_amount"),
    11: ("map", "x y angle zoom"),
    12: ("world_position", "index value"),
}
SCHEMA = {kind: (name, keys.split(), Struct("<" + "i" * len(keys.split())))
          for kind, (name, keys) in SCHEMA.items()}
TYPE = Struct("<i")
MAGIC = b"LDP0003\0"
MODES = ("classic", "polymost")
APPEARANCE = {
    4: ("picnum", "cstat", "palette", "shade", "xrepeat", "yrepeat", "xoffset", "yoffset",
        "appearance_picnum", "renderer_cstat"),
    **dict.fromkeys(range(5, 9), ("picnum", "shade", "palette", "xpanning", "ypanning", "cstat",
                                "xrepeat", "yrepeat")),
}
APPEARANCE_COLUMNS = {kind: tuple(SCHEMA[kind][1].index(field) for field in fields)
                      for kind, fields in APPEARANCE.items()}


def frames(path):
    with path.open("rb") as stream:
        if stream.read(len(MAGIC)) != MAGIC:
            raise ValueError(f"{path}: invalid presentation header")
        header = None
        expected = 1
        while raw := stream.read(TYPE.size):
            if len(raw) != TYPE.size:
                raise ValueError(f"{path}: truncated record type")
            kind, = TYPE.unpack(raw)
            if kind not in SCHEMA:
                raise ValueError(f"{path}: invalid record type {kind}")
            name, _, layout = SCHEMA[kind]
            payload = stream.read(layout.size)
            if len(payload) != layout.size:
                raise ValueError(f"{path}: truncated {name} record")
            fields = layout.unpack(payload)
            if kind == 1 and header is None and fields[0] == expected:
                header, rows = fields, []
            elif kind == 2 and header is not None:
                if sum(kind == 10 for kind, _ in rows) != 1 or rows[-1][0] != 10:
                    raise ValueError(f"{path}: frame {expected} lacks a final palette record")
                yield header, rows
                header = None
                expected += 1
            elif kind in (1, 2) or header is None:
                raise ValueError(f"{path}: misplaced {name} record at frame {expected}")
            else:
                rows.append((kind, fields))
        if header is not None:
            raise ValueError(f"{path}: missing frame end")
        if expected == 1:
            raise ValueError(f"{path}: no frames")


def difference(port, oracle, frame, position=None, fields=None):
    point = dict(zip(("frame", "cursor", "clock"), frame))
    if position is not None:
        point["record"] = position
    if port is None or oracle is None or port[0] != oracle[0]:
        point.update(kind="sequence", field="record_type",
                     port=SCHEMA[port[0]][0] if port else None,
                     oracle=SCHEMA[oracle[0]][0] if oracle else None)
        return point
    kind, left = port
    _, right = oracle
    name, keys, _ = SCHEMA[kind]
    point["kind"] = name
    field, a, b = next((k, l, r) for k, l, r in zip(keys, left, right)
                       if l != r and (fields is None or k in fields))
    if kind in (4, 5, 6, 7, 8, 9):
        point["port_id"], point["oracle_id"] = left[0], right[0]
    point.update(field=field, port=a, oracle=b)
    return point


def by_identity(rows):
    result = defaultdict(list)
    ordinal = defaultdict(int)
    target = None
    for kind, values in rows:
        if kind == 3:
            target = values[0]
        # Overlay ordering is checked exactly. Match by tile for extra diagnostic
        # witnesses so an omitted command doesn't shift every following command.
        index = values[0] if kind in (3, 4, 5, 6, 7, 8, 9) else None
        scope = target if kind in (3, 4, 5, 6, 7, 8) else None
        key = (scope, kind, index)
        result[key].append(values)
        ordinal[(scope, kind)] += 1
    return result, ordinal


def diagnose(frame, port, oracle, report):
    left, left_counts = by_identity(port)
    right, right_counts = by_identity(oracle)
    for scope, kind in dict.fromkeys((*left_counts, *right_counts)):
        if left_counts[(scope, kind)] != right_counts[(scope, kind)]:
            name = SCHEMA[kind][0]
            report["witnesses"].setdefault(f"{name}.count", {
                "frame": frame[0], "cursor": frame[1], "target": scope,
                "port": left_counts[(scope, kind)], "oracle": right_counts[(scope, kind)],
            })
    for identity in dict.fromkeys((*left, *right)):
        if (identity in left) == (identity in right):
            continue
        scope, kind, index = identity
        name, fields, _ = SCHEMA[kind]
        report["witnesses"].setdefault(f"{name}.presence", {
            "frame": frame[0], "cursor": frame[1], "target": scope, "index": index,
            "port": dict(zip(fields, left[identity][0])) if identity in left else None,
            "oracle": dict(zip(fields, right[identity][0])) if identity in right else None,
        })
    # Compare the first occurrence of common sprites in their actual draw order.
    # Pure omissions are already reported by count/presence.
    common = {key for key in left.keys() & right.keys() if key[1] == 4}
    ordered_left = [key for key in left if key in common]
    ordered_right = [key for key in right if key in common]
    if ordered_left != ordered_right and "sprite.order" not in report["witnesses"]:
        a, b = next((a, b) for a, b in zip(ordered_left, ordered_right) if a != b)
        report["witnesses"]["sprite.order"] = {
            "frame": frame[0], "cursor": frame[1], "target": a[0], "port": a[2], "oracle": b[2],
        }
    for identity, port_rows in left.items():
        scope, kind, index = identity
        name, fields, _ = SCHEMA[kind]
        for port_values, oracle_values in zip(port_rows, right.get(identity, ())):
            if port_values == oracle_values:
                continue
            for field, a, b in zip(fields, port_values, oracle_values):
                if a == b:
                    continue
                key = f"{name}.{field}"
                report["field_counts"][key] += 1
                if key not in report["witnesses"]:
                    report["witnesses"][key] = {
                        "frame": frame[0], "cursor": frame[1], "clock": frame[2],
                        "target": scope, "index": index,
                        "port": dict(zip(fields, port_values)),
                        "oracle": dict(zip(fields, oracle_values)),
                    }
            if kind == 4:
                picnum, appearance = port_values[1], port_values[12]
                old_picnum, old_appearance = oracle_values[1], oracle_values[12]
                if appearance == old_appearance and picnum != old_picnum:
                    report["witnesses"].setdefault("sprite.art_animation", {
                        "frame": frame[0], "cursor": frame[1], "clock": frame[2],
                        "target": scope, "index": index,
                        "port": dict(zip(fields, port_values)),
                        "oracle": dict(zip(fields, oracle_values)),
                    })


def polymost_records(rows):
    """Group real submissions by pass, sprite owner or surface ID and wall part."""
    materials = defaultdict(dict)
    overlays = []
    passes = Counter()
    scope = None
    for kind, values in rows:
        if kind == 3:
            target = values[0]
            scope = (target, passes[target])
            passes[target] += 1
            overlays.append((kind, values))
        elif kind in APPEARANCE_COLUMNS:
            if scope is None:
                raise ValueError(f"{SCHEMA[kind][0]} record outside a room pass")
            part = 0 if kind == 4 else values[-1]
            appearance = tuple(values[column] for column in APPEARANCE_COLUMNS[kind])
            materials[(scope, kind, values[0], part)][appearance] = values
        else:
            overlays.append((kind, values))
    return materials, overlays


def polymost_difference(port, oracle, frame, report):
    left, left_overlays = polymost_records(port)
    right, right_overlays = polymost_records(oracle)
    common = left.keys() & right.keys()
    report["paired_material_ids"] += len(common)
    report["port_only_material_ids"] += len(left) - len(common)
    report["oracle_only_material_ids"] += len(right) - len(common)
    for position, (lhs, rhs) in enumerate(zip_longest(left_overlays, right_overlays), 1):
        if lhs != rhs:
            return difference(lhs, rhs, frame, position)
    for identity in left:
        if identity not in common:
            continue
        left_values, right_values = left[identity], right[identity]
        if left_values.keys() == right_values.keys():
            continue
        scope, kind, index, part = identity
        a = min(left_values.keys() - right_values.keys() or left_values)
        b = min(right_values.keys() - left_values.keys() or right_values)
        point = difference((kind, left_values[a]), (kind, right_values[b]), frame, fields=APPEARANCE[kind])
        point.update(target=scope[0], index=index, part=part,
                     port_variants=sorted(left_values), oracle_variants=sorted(right_values))
        return point
    return None


def compare(port, oracle, diagnostics=False, mode="classic"):
    report = {"mode": mode, "status": "equal", "port_frames": 0, "oracle_frames": 0,
              "different_frames": 0, "first_difference": None}
    if diagnostics:
        report.update(field_counts=Counter(), witnesses={})
    if mode == "polymost":
        report.update(paired_material_ids=0, port_only_material_ids=0, oracle_only_material_ids=0)
    for a, b in zip_longest(frames(port), frames(oracle)):
        if a:
            report["port_frames"] += 1
        if b:
            report["oracle_frames"] += 1
        same_frame = a and b and a[0] == b[0]
        mismatch = polymost_difference(a[1], b[1], b[0], report) if mode == "polymost" and same_frame else None
        if (mode == "polymost" and same_frame and not mismatch) or (mode == "classic" and a == b):
            continue
        report["status"] = "divergent"
        report["different_frames"] += 1
        if report["first_difference"] is None:
            if a is None or b is None:
                report["first_difference"] = {
                    "frame": (a or b)[0][0], "kind": "frame", "field": "presence",
                    "port": a is not None, "oracle": b is not None,
                }
            elif a[0] != b[0]:
                report["first_difference"] = difference((1, a[0]), (1, b[0]), b[0])
            elif mismatch:
                report["first_difference"] = mismatch
            else:
                for position, (lhs, rhs) in enumerate(zip_longest(a[1], b[1]), 1):
                    if lhs != rhs:
                        report["first_difference"] = difference(lhs, rhs, b[0], position)
                        break
        if diagnostics and same_frame:
            diagnose(b[0], a[1], b[1], report)
    if mode == "polymost" and not report["paired_material_ids"] and report["status"] == "equal":
        report["status"] = "incomplete"
        report["error"] = "no paired sprite or surface submissions"
    return report


SPAN_FIELDS = {
    3: ("x", "y", "z", "angle", "horizon"),
    4: ("x", "y", "z", "angle"),
    9: ("x", "y", "angle"),
    12: ("value",),
}


def interpolation_records(rows):
    """Keep pass identity and actual submission multiplicity."""
    records = defaultdict(list)
    scope = -1
    for kind, values in rows:
        if kind == 3:
            scope += 1
        index = values[0] if kind in (3, 4, 5, 6, 7, 8, 9, 12) else None
        part = values[-1] if kind in (5, 6, 7, 8) else None
        records[(scope, kind, index, part)].append(values)
    for (_, kind, _, _), values in records.items():
        keys = SCHEMA[kind][1]
        fixed = tuple(i for i, key in enumerate(keys) if key not in SPAN_FIELDS.get(kind, ()))
        # Match fragments by material and keep their order when tied.
        values.sort(key=lambda row: tuple(row[i] for i in fixed))
    return records


def in_span(value, start, end, angle):
    if angle:
        value = ((value - start + 1024) & 2047) - 1024
        end = ((end - start + 1024) & 2047) - 1024
        start = 0
    return min(start, end) <= value <= max(start, end)


def interpolation_difference(sample, start, end, report):
    a, b, c = map(interpolation_records, (sample, start, end))
    for identity in dict.fromkeys((*a, *c)):
        scope, kind, index, part = identity
        name, fields, _ = SCHEMA[kind]
        rows, end_rows = a.get(identity, ()), c.get(identity, ())
        witness = {"pass": scope, "kind": name, "index": index, "part": part}
        if len(rows) != len(end_rows):
            return dict(witness, field="count", sample=len(rows), end=len(end_rows))
        old_rows = b.get(identity, ())
        for i, (row, end_row) in enumerate(zip(rows, end_rows)):
            previous = old_rows[i] if len(old_rows) == len(end_rows) else end_row
            for key, value, old, new in zip(fields, row, previous, end_row):
                position = key in SPAN_FIELDS.get(kind, ())
                valid = in_span(value, old, new, key == "angle") if position else value == new
                if not valid:
                    return dict(witness, field=key, sample=value, start=old, end=new)
                if position and value != new:
                    report["interpolated_fields"][f"{name}.{key}"] += 1
    return None


def compare_interpolated(sample, start, end, selected_frames=()):
    report = {"mode": "interpolated", "status": "equal", "frames": 0, "different_frames": 0,
              "interpolated_fields": Counter(), "first_difference": None}
    for a, b, c in zip_longest(frames(sample), frames(start), frames(end)):
        if a is None or b is None or c is None or a[0] != b[0] or a[0] != c[0]:
            raise ValueError(f"interpolation trace schedules differ at {(a or b or c)[0]}")
        frame, cursor, _ = a[0]
        if selected_frames and frame not in selected_frames:
            continue
        report["frames"] += 1
        mismatch = interpolation_difference(a[1], b[1], c[1], report)
        if mismatch:
            report["status"] = "divergent"
            report["different_frames"] += 1
            if report["first_difference"] is None:
                report["first_difference"] = dict(mismatch, frame=frame, cursor=cursor)
    if not report["frames"] or (report["status"] == "equal" and not report["interpolated_fields"]):
        report.update(status="incomplete", error="no interpolated motion in checked frames")
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("port", type=Path)
    parser.add_argument("oracle", type=Path)
    parser.add_argument("--mode", choices=(*MODES, "interpolated"), default="classic")
    parser.add_argument("--span-start", type=Path, help="ratio-zero trace for interpolated mode")
    parser.add_argument("--frame", type=int, action="append", default=[], help="check selected frame numbers")
    parser.add_argument("--diagnostics", action="store_true", help="also report differences by draw identity")
    args = parser.parse_args()
    try:
        if args.mode == "interpolated":
            if args.span_start is None:
                parser.error("--mode interpolated requires --span-start")
            report = compare_interpolated(args.port, args.span_start, args.oracle, args.frame)
        else:
            if args.span_start or args.frame:
                parser.error("--span-start and --frame require --mode interpolated")
            report = compare(args.port, args.oracle, args.diagnostics, args.mode)
    except (OSError, ValueError) as error:
        parser.exit(2, f"{error}\n")
    print(json.dumps(report, indent=2))
    return int(report["status"] != "equal")


if __name__ == "__main__":
    raise SystemExit(main())
