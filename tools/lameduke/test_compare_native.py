"""Positive and one-field negative controls for native/DOS replay comparison."""
import argparse
import json
import shutil
from pathlib import Path
import struct
import subprocess
import sys
import tempfile


def put_u16(f, value):
    f.write(struct.pack("<H", value))


def put_u32(f, value):
    f.write(struct.pack("<I", value))


def make_trace(path, demo, dos_dir, reference_work):
    sys.dont_write_bytecode = True
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    import dos_trace as dos

    symbols, base = dos.symbols(reference_work)
    names = dict(dos.WIDTHS)
    names["fta_quotes"] = 416
    positions = {}
    state_size = 0
    for name, size in names.items():
        if name not in symbols:
            raise AssertionError(f"missing DOS symbol for extent {name}")
        offset = symbols[name] - base
        positions[name] = (state_size, offset, symbols[name], size)
        state_size += size
    demo_bytes = demo.read_bytes()
    count, = struct.unpack_from("<I", demo_bytes, 3)
    previous = bytearray(state_size)
    with path.open("wb") as out:
        out.write(b"LDV0001\0")
        put_u32(out, state_size); put_u32(out, len(names)); put_u32(out, count)
        for name, (_, _, address, size) in positions.items():
            encoded = name.encode("ascii")
            put_u16(out, len(encoded)); put_u32(out, size); put_u32(out, address)
            out.write(encoded)
        for cursor, _dos_state in dos.steps(dos_dir, demo):
            state = bytearray(state_size)
            for name, (target, source, _address, size) in positions.items():
                state[target:target + size] = _dos_state[source:source + size]
            input8 = bytes(demo_bytes[7 + lane * count + cursor] for lane in range(4))
            bits, = struct.unpack_from("<I", demo_bytes, 7 + 4 * count + 4 * cursor)
            input8 += struct.pack("<I", bits & ~0x00180000)
            put_u32(out, cursor); out.write(input8)
            for page in range(0, state_size, 256):
                size = min(256, state_size - page)
                if state[page:page + size] == previous[page:page + size]:
                    continue
                put_u32(out, page); put_u16(out, size); out.write(state[page:page + size])
                previous[page:page + size] = state[page:page + size]
            put_u32(out, 0xffffffff)


def mutate_step_extent_byte(path, cursor_target, extent_name, extent_byte_offset):
    with path.open("r+b") as f:
        if f.read(8) != b"LDV0001\0":
            raise AssertionError("bad generated trace magic")
        state_size, count, _demo_count = struct.unpack("<III", f.read(12))
        extent_offset = 0
        target_offset = target_size = None
        for _ in range(count):
            name_len, size, _base = struct.unpack("<HII", f.read(10))
            name = f.read(name_len).decode("ascii")
            if name == extent_name:
                target_offset, target_size = extent_offset, size
            extent_offset += size
        if extent_offset != state_size or target_offset is None:
            raise AssertionError(f"generated trace has no extent {extent_name}")
        if not 0 <= extent_byte_offset < target_size:
            raise AssertionError(f"invalid {extent_name} byte offset {extent_byte_offset}")
        target = target_offset + extent_byte_offset
        for expected in range(cursor_target + 1):
            header = f.read(12)
            if len(header) != 12:
                raise AssertionError(f"trace ended before cursor {cursor_target}")
            cursor, = struct.unpack_from("<I", header)
            if cursor != expected:
                raise AssertionError(f"expected cursor {expected}, found {cursor}")
            while True:
                page = struct.unpack("<I", f.read(4))[0]
                if page == 0xffffffff:
                    if expected == cursor_target:
                        raise AssertionError(f"{extent_name}[{extent_byte_offset}] is absent at cursor {cursor_target}")
                    break
                size = struct.unpack("<H", f.read(2))[0]
                payload = f.tell()
                if expected == cursor_target and page <= target < page + size:
                    f.seek(payload + target - page)
                    value = f.read(1)
                    f.seek(payload + target - page)
                    f.write(bytes((value[0] ^ 1,)))
                    return
                f.seek(payload + size)


def mutate_first_extent_byte(path, extent_name, extent_byte_offset):
    mutate_step_extent_byte(path, 0, extent_name, extent_byte_offset)


def drop_final_native_step(path):
    """Remove one complete record, leaving a syntactically valid LDV trace."""
    starts = []
    with path.open("r+b") as f:
        if f.read(8) != b"LDV0001\0":
            raise AssertionError("bad generated trace magic")
        _state_size, extent_count, _demo_count = struct.unpack("<III", f.read(12))
        for _ in range(extent_count):
            name_len, _size, _base = struct.unpack("<HII", f.read(10))
            f.seek(name_len, 1)
        while True:
            start = f.tell()
            header = f.read(12)
            if not header:
                break
            if len(header) != 12:
                raise AssertionError("generated trace has a partial final header")
            starts.append(start)
            while True:
                field = f.read(4)
                if len(field) != 4:
                    raise AssertionError("generated trace has a partial page list")
                page, = struct.unpack("<I", field)
                if page == 0xffffffff:
                    break
                length_raw = f.read(2)
                if len(length_raw) != 2:
                    raise AssertionError("generated trace has a partial page length")
                length, = struct.unpack("<H", length_raw)
                f.seek(length, 1)
        if len(starts) < 2:
            raise AssertionError("need multiple native steps for final-row control")
        f.truncate(starts[-1])


def mutate_missing_extent(path, old_name="ps", new_name="zz"):
    with path.open("r+b") as f:
        f.seek(12)
        count, = struct.unpack("<I", f.read(4))
        f.seek(20)
        for _ in range(count):
            descriptor = f.tell()
            name_len, _size, _base = struct.unpack("<HII", f.read(10))
            name = f.read(name_len)
            if name.decode("ascii") == old_name:
                if len(new_name) != name_len:
                    raise AssertionError("replacement extent name must have equal length")
                f.seek(descriptor + 10)
                f.write(new_name.encode("ascii"))
                return
    raise AssertionError(f"extent {old_name} was not found")


def sprite_record(picnum=214, cstat=0, sectnum=-1, statnum=5, x=10):
    record = bytearray(38)
    struct.pack_into("<i", record, 0, x)
    record[12] = cstat
    struct.pack_into("<h", record, 16, picnum)
    struct.pack_into("<hh", record, 28, sectnum, statnum)
    return record


def test_lasersite_provenance_helpers():
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    import compare_native as comparator

    index = 478
    offset = index * 38
    left = bytearray(4096 * 38)
    right = bytearray(4096 * 38)
    left[offset:offset + 38] = sprite_record(x=100)
    right[offset:offset + 38] = sprite_record(x=99)
    eligible = comparator.update_lasersite_provenance({}, bytes(left), bytes(right))
    if index not in eligible:
        raise AssertionError("paired hidden LASERSITE did not acquire provenance")

    # A new paired hidden observation refreshes the fingerprint when a reused
    # hidden marker has a changed angle, and can then enter the free list.
    struct.pack_into("<h", left, offset + 18, 1)
    struct.pack_into("<h", right, offset + 18, 1)
    eligible = comparator.update_lasersite_provenance(eligible, bytes(left), bytes(right))
    if index not in eligible:
        raise AssertionError("new paired hidden-miss observation did not refresh provenance")

    # The same row remains eligible in both free lists after deletion.
    struct.pack_into("<hh", left, offset + 28, 1024, 1024)
    struct.pack_into("<hh", right, offset + 28, 1024, 1024)
    struct.pack_into("<i", left, offset, 200)
    struct.pack_into("<i", right, offset, 199)
    eligible = comparator.update_lasersite_provenance(eligible, bytes(left), bytes(right))
    masked, first = comparator.mask_lasersite_coordinates(bytes(left), bytes(right), eligible)
    if index not in eligible or first != offset or masked != bytes(right):
        raise AssertionError("hidden-to-free LASERSITE cosmetic bytes were not retained")

    # A changed metadata value after entering the free list clears provenance.
    struct.pack_into("<h", left, offset + 32, 1)
    struct.pack_into("<h", right, offset + 32, 1)
    eligible = comparator.update_lasersite_provenance(eligible, bytes(left), bytes(right))
    if index in eligible:
        raise AssertionError("changed free-list LASERSITE metadata retained provenance")
    struct.pack_into("<h", left, offset + 32, 0)
    struct.pack_into("<h", right, offset + 32, 0)
    struct.pack_into("<hh", left, offset + 28, -1, 5)
    struct.pack_into("<hh", right, offset + 28, -1, 5)
    eligible = comparator.update_lasersite_provenance(eligible, bytes(left), bytes(right))
    if index not in eligible:
        raise AssertionError("fresh paired hidden observation did not reacquire provenance")

    # A valid hit clears provenance, and later free-list residency cannot restore it.
    struct.pack_into("<hh", left, offset + 28, 189, 5)
    struct.pack_into("<hh", right, offset + 28, 189, 5)
    eligible = comparator.update_lasersite_provenance(eligible, bytes(left), bytes(right))
    if index in eligible:
        raise AssertionError("valid-hit LASERSITE failed to clear provenance")
    struct.pack_into("<hh", left, offset + 28, 1024, 1024)
    struct.pack_into("<hh", right, offset + 28, 1024, 1024)
    eligible = comparator.update_lasersite_provenance(eligible, bytes(left), bytes(right))
    if index in eligible:
        raise AssertionError("valid-hit-to-free LASERSITE regained old provenance")

    # Reusing the sprite as another tile also clears provenance permanently.
    struct.pack_into("<hh", left, offset + 28, -1, 5)
    struct.pack_into("<hh", right, offset + 28, -1, 5)
    eligible = comparator.update_lasersite_provenance(eligible, bytes(left), bytes(right))
    if index not in eligible:
        raise AssertionError("newly observed paired hidden LASERSITE was not tracked")
    struct.pack_into("<h", left, offset + 16, 191)
    struct.pack_into("<h", right, offset + 16, 191)
    eligible = comparator.update_lasersite_provenance(eligible, bytes(left), bytes(right))
    struct.pack_into("<h", left, offset + 16, 214)
    struct.pack_into("<h", right, offset + 16, 214)
    struct.pack_into("<hh", left, offset + 28, 1024, 1024)
    struct.pack_into("<hh", right, offset + 28, 1024, 1024)
    eligible = comparator.update_lasersite_provenance(eligible, bytes(left), bytes(right))
    if index in eligible:
        raise AssertionError("unrelated tile reuse regained old LASERSITE provenance")


def compare(tool, trace, demo, reference, reference_work, allow_cosmetic=False):
    command = [sys.executable, "-B", str(tool), str(trace), str(demo), str(reference),
               "--reference-work", str(reference_work)]
    if allow_cosmetic:
        command.append("--allow-cosmetic")
    return subprocess.run(command, capture_output=True, text=True)


def expect_incomplete(label, proc, minimum_paired=0):
    if proc.returncode != 2:
        raise AssertionError(f"{label}: expected exit 2, got {proc.returncode}\n{proc.stdout}\n{proc.stderr}")
    report = json.loads(proc.stdout)
    if report.get("status") != "incomplete" or not report.get("decode_error"):
        raise AssertionError(f"{label}: incomplete receipt missing status/error: {report}")
    if report["observed_steps"]["paired"] < minimum_paired:
        raise AssertionError(f"{label}: prior matched steps were lost: {report['observed_steps']}")
    return report


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--reference-work", type=Path, required=True)
    p.add_argument("--demo", type=Path, required=True)
    p.add_argument("--reference", type=Path, required=True,
                   help="original captured trial directory, usually replay/cert0/o")
    p.add_argument("--output", type=Path, help="retain generated controls here")
    a = p.parse_args()
    reference_work = a.reference_work.resolve()
    tool = Path(__file__).with_name("compare_native.py")
    if a.output:
        work = a.output.resolve()
        work.mkdir(parents=True, exist_ok=True)
        cleanup = False
    else:
        work = Path(tempfile.mkdtemp(prefix="ldv-compare-control-"))
        cleanup = True
    native_ok, native_bad = work / "native-identical.ldv", work / "native-one-byte-diff.ldv"
    truncated, malformed, empty, missing = (work / "truncated.ldv", work / "malformed.ldv",
                                               work / "empty.ldv", work / "missing-extent.ldv")
    make_trace(native_ok, a.demo.resolve(), a.reference.resolve(), reference_work)
    shutil.copyfile(native_ok, native_bad)
    mutate_first_extent_byte(native_bad, "sprite", 0)
    positive = compare(tool, native_ok, a.demo.resolve(), a.reference.resolve(), reference_work)
    if positive.returncode:
        raise AssertionError("identical state control failed\n" + positive.stdout + positive.stderr)
    negative = compare(tool, native_bad, a.demo.resolve(), a.reference.resolve(), reference_work)
    if negative.returncode != 1:
        raise AssertionError("one-byte divergence was not rejected\n" + negative.stdout + negative.stderr)
    result = json.loads(negative.stdout)
    first = result["first_difference"]
    if first["cursor"] != 0 or first["field"] != "sprite[0].x":
        raise AssertionError(f"wrong first-difference report: {first}")
    if result.get("strict_status") != "divergent" or result.get("classification") != "unexplained":
        raise AssertionError(f"raw strict result/classification missing: {result}")
    typed_controls = {}
    for name, offset, expected_field in (
            ("hittype", 41 * 20 + 2 * 4, "hittype[41][2]"),
            ("headspritesect", 421 * 2, "headspritesect[421]")):
        shutil.copyfile(native_ok, native_bad)
        mutate_first_extent_byte(native_bad, name, offset)
        proc = compare(tool, native_bad, a.demo.resolve(), a.reference.resolve(), reference_work)
        if proc.returncode != 1:
            raise AssertionError(f"{name} typed negative control was not rejected\n{proc.stdout}\n{proc.stderr}")
        typed = json.loads(proc.stdout)["first_difference"]
        if typed.get("cursor") != 0 or typed.get("field") != expected_field:
            raise AssertionError(f"wrong typed {name} first-difference report: {typed}")
        if typed.get("native_value") == typed.get("reference_value"):
            raise AssertionError(f"typed {name} report does not show the differing values: {typed}")
        typed_controls[name] = typed
    native_short = work / "native-missing-final-step.ldv"
    shutil.copyfile(native_ok, native_short)
    drop_final_native_step(native_short)
    short_proc = compare(tool, native_short, a.demo.resolve(), a.reference.resolve(), reference_work)
    if short_proc.returncode != 1:
        raise AssertionError(f"one-row-short trace was not rejected\n{short_proc.stdout}\n{short_proc.stderr}")
    short_diff = json.loads(short_proc.stdout)["first_difference"]
    stored_count, = struct.unpack_from("<I", a.demo.resolve().read_bytes(), 3)
    if (short_diff.get("field") != "trace.length" or
            short_diff.get("native_steps") != stored_count - 1 or
            short_diff.get("reference_steps") != stored_count):
        raise AssertionError(f"wrong one-row-short report: {short_diff}")
    native_short_early = work / "native-missing-final-step-with-early-diff.ldv"
    shutil.copyfile(native_short, native_short_early)
    mutate_first_extent_byte(native_short_early, "sprite", 0)
    early_proc = compare(tool, native_short_early, a.demo.resolve(), a.reference.resolve(), reference_work)
    if early_proc.returncode != 1:
        raise AssertionError(f"early-diff/short trace was not rejected\n{early_proc.stdout}\n{early_proc.stderr}")
    early_short_diff = json.loads(early_proc.stdout)["first_difference"]
    if early_short_diff.get("field") != "sprite[0].x":
        raise AssertionError(f"trace-length mismatch obscured earlier first difference: {early_short_diff}")
    short_allow = compare(tool, native_short, a.demo.resolve(), a.reference.resolve(), reference_work,
                          allow_cosmetic=True)
    if short_allow.returncode != 1:
        raise AssertionError(f"--allow-cosmetic accepted unequal complete lengths\n{short_allow.stdout}\n{short_allow.stderr}")
    if json.loads(short_allow.stdout).get("classification") != "unexplained":
        raise AssertionError("unequal complete lengths were not classified unexplained")

    # Cert0 has a hidden ordinary-miss LASERSITE at cursor 94, sprite 158.
    lasersite_index = 158
    lasersite_x = lasersite_index * 38
    hidden_miss_cursor = 94
    cosmetic = work / "hidden-lasersite-x.ldv"
    shutil.copyfile(native_ok, cosmetic)
    mutate_step_extent_byte(cosmetic, hidden_miss_cursor, "sprite", lasersite_x)
    cosmetic_strict = compare(tool, cosmetic, a.demo.resolve(), a.reference.resolve(), reference_work)
    if cosmetic_strict.returncode != 1:
        raise AssertionError("strict mode accepted a hidden LASERSITE difference")
    cosmetic_report = json.loads(cosmetic_strict.stdout)
    if (cosmetic_report.get("status") != "divergent" or
            cosmetic_report.get("strict_status") != "divergent" or
            cosmetic_report.get("classification") != "cosmetic_only" or
            cosmetic_report.get("first_unexplained_difference") is not None or
            cosmetic_report.get("first_difference", {}).get("field") != "sprite[158].x"):
        raise AssertionError(f"wrong strict/cosmetic-only report: {cosmetic_report}")
    cosmetic_allowed = compare(tool, cosmetic, a.demo.resolve(), a.reference.resolve(), reference_work,
                               allow_cosmetic=True)
    if cosmetic_allowed.returncode != 0:
        raise AssertionError(f"--allow-cosmetic rejected the eligible hidden LASERSITE\n{cosmetic_allowed.stdout}\n{cosmetic_allowed.stderr}")
    allowed_report = json.loads(cosmetic_allowed.stdout)
    if (allowed_report.get("status") != "divergent" or
            allowed_report.get("strict_status") != "divergent" or
            allowed_report.get("classification") != "cosmetic_only" or
            allowed_report.get("first_difference") != cosmetic_report.get("first_difference")):
        raise AssertionError(f"cosmetic acceptance lost the raw strict report: {allowed_report}")

    cosmetic_field_controls = {"x": 0, "y": 4, "z": 8, "xrepeat": 14, "yrepeat": 15}
    for field, field_offset in cosmetic_field_controls.items():
        target = work / f"hidden-lasersite-{field}.ldv"
        shutil.copyfile(native_ok, target)
        mutate_step_extent_byte(target, hidden_miss_cursor, "sprite", lasersite_x + field_offset)
        proc = compare(tool, target, a.demo.resolve(), a.reference.resolve(), reference_work,
                       allow_cosmetic=True)
        if proc.returncode != 0:
            raise AssertionError(f"eligible LASERSITE {field} was not classified cosmetic\n{proc.stdout}\n{proc.stderr}")
        field_report = json.loads(proc.stdout)
        if (field_report.get("classification") != "cosmetic_only" or
                field_report.get("first_unexplained_difference") is not None):
            raise AssertionError(f"eligible LASERSITE {field} escaped the narrow policy: {field_report}")

    # Mutating any strict sprite metadata alongside X must disable masking.
    eligibility_controls = {}
    for label, metadata_offset in (("sectnum", 28), ("owner", 26), ("cstat", 12), ("status", 30)):
        target = work / f"hidden-lasersite-x-plus-{label}.ldv"
        shutil.copyfile(native_ok, target)
        mutate_step_extent_byte(target, hidden_miss_cursor, "sprite", lasersite_x)
        mutate_step_extent_byte(target, hidden_miss_cursor, "sprite", lasersite_index * 38 + metadata_offset)
        proc = compare(tool, target, a.demo.resolve(), a.reference.resolve(), reference_work,
                       allow_cosmetic=True)
        if proc.returncode != 1:
            raise AssertionError(f"LASERSITE {label} change was accepted\n{proc.stdout}\n{proc.stderr}")
        report = json.loads(proc.stdout)
        if report.get("classification") != "unexplained" or not report.get("first_unexplained_difference"):
            raise AssertionError(f"LASERSITE {label} change escaped strict classification: {report}")
        eligibility_controls[label] = report["first_unexplained_difference"]

    # A real LASERSITE at cursor 65 is in sector 189 (a valid hit). Its X remains strict.
    valid_hit = work / "valid-hit-lasersite-x.ldv"
    shutil.copyfile(native_ok, valid_hit)
    mutate_step_extent_byte(valid_hit, 65, "sprite", lasersite_x)
    valid_hit_proc = compare(tool, valid_hit, a.demo.resolve(), a.reference.resolve(), reference_work,
                             allow_cosmetic=True)
    if valid_hit_proc.returncode != 1:
        raise AssertionError(f"valid-hit LASERSITE X was accepted\n{valid_hit_proc.stdout}\n{valid_hit_proc.stderr}")
    valid_hit_report = json.loads(valid_hit_proc.stdout)
    if valid_hit_report.get("classification") != "unexplained":
        raise AssertionError(f"valid-hit LASERSITE X was masked: {valid_hit_report}")

    # Coordinates on a non-LASERSITE sprite remain strict even under the option.
    non_laser = work / "non-lasersite-x.ldv"
    shutil.copyfile(native_ok, non_laser)
    mutate_step_extent_byte(non_laser, 0, "sprite", 0)
    non_laser_proc = compare(tool, non_laser, a.demo.resolve(), a.reference.resolve(), reference_work,
                             allow_cosmetic=True)
    if non_laser_proc.returncode != 1 or json.loads(non_laser_proc.stdout).get("classification") != "unexplained":
        raise AssertionError("--allow-cosmetic accepted a non-LASERSITE sprite X difference")

    test_lasersite_provenance_helpers()
    demo1 = a.demo.resolve().parent / "MYDEMO_1.DMO"
    reference1 = reference_work / "replay" / "cert1" / "o"
    if not demo1.is_file() or not (reference1 / "steps.bin").is_file():
        raise AssertionError("hidden-to-free lifecycle control requires shipped demo 1 and cert1/O")
    lifecycle_trace = work / "hidden-to-free-lasersite.ldv"
    make_trace(lifecycle_trace, demo1, reference1, reference_work)
    lifecycle_sprite_x = 478 * 38
    mutate_step_extent_byte(lifecycle_trace, 634, "sprite", lifecycle_sprite_x)
    mutate_step_extent_byte(lifecycle_trace, 635, "sprite", lifecycle_sprite_x)
    lifecycle_strict = compare(tool, lifecycle_trace, demo1, reference1, reference_work)
    if lifecycle_strict.returncode != 1:
        raise AssertionError("strict comparison accepted hidden-to-free LASERSITE differences")
    lifecycle_report = json.loads(lifecycle_strict.stdout)
    if (lifecycle_report.get("classification") != "cosmetic_only" or
            lifecycle_report.get("first_difference", {}).get("cursor") != 634 or
            lifecycle_report.get("first_difference", {}).get("field") != "sprite[478].x" or
            lifecycle_report.get("cosmetic_extents_by_step", {}).get("sprite") != 2):
        raise AssertionError(f"hidden-to-free LASERSITE provenance was not preserved: {lifecycle_report}")
    lifecycle_allowed = compare(tool, lifecycle_trace, demo1, reference1, reference_work,
                                allow_cosmetic=True)
    if lifecycle_allowed.returncode != 0:
        raise AssertionError(f"--allow-cosmetic rejected hidden-to-free LASERSITE differences\n{lifecycle_allowed.stdout}\n{lifecycle_allowed.stderr}")

    shutil.copyfile(native_ok, truncated)
    with truncated.open("r+b") as f:
        f.truncate(truncated.stat().st_size - 17)
    truncated_result = expect_incomplete(
        "truncated trace", compare(tool, truncated, a.demo.resolve(), a.reference.resolve(), reference_work,
                                   allow_cosmetic=True),
        minimum_paired=1)
    malformed.write_bytes(b"not-an-ldv-trace")
    malformed_result = expect_incomplete(
        "malformed trace", compare(tool, malformed, a.demo.resolve(), a.reference.resolve(), reference_work))
    empty.write_bytes(b"")
    empty_result = expect_incomplete(
        "empty trace", compare(tool, empty, a.demo.resolve(), a.reference.resolve(), reference_work))
    shutil.copyfile(native_ok, missing)
    mutate_missing_extent(missing)
    missing_result = expect_incomplete(
        "missing extent", compare(tool, missing, a.demo.resolve(), a.reference.resolve(), reference_work))
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    from run_demo_suite import text_output
    if text_output(b"\xff") != "\ufffd":
        raise AssertionError("timeout byte output was not decoded safely")
    from replay_schedule import read as read_schedule
    accepted_schedule = a.reference.resolve() / "schedule.tsv"
    if not read_schedule(accepted_schedule):
        raise AssertionError("accepted schedule unexpectedly has no frames")
    truncated_schedule = work / "schedule-truncated.tsv"
    truncated_schedule.write_text(
        "frame\tcursor\ttotalclock\tlockclock\tirq_requests\tirq_entries\n"
        "1\t0\t0\t0\t0\t0\n"
        "2\t1\t1\t6\t1\t\n", encoding="utf-8")
    try:
        read_schedule(truncated_schedule)
    except ValueError as error:
        if "row 3" not in str(error) or "irq_entries" not in str(error):
            raise AssertionError(f"truncated schedule lacks row/column diagnostic: {error}")
    else:
        raise AssertionError("truncated schedule was accepted")
    print(json.dumps({"positive_control": "pass", "negative_control": "pass",
                      "incomplete_controls": {"truncated": truncated_result["observed_steps"],
                                               "malformed": malformed_result["observed_steps"],
                                               "empty": empty_result["observed_steps"],
                                               "missing_extent": missing_result["observed_steps"]},
                      "timeout_output_bytes": "pass",
                      "truncated_schedule_after_prefix": "rejected with row-specific error",
                      "reported_first_difference": first,
                      "typed_first_difference_controls": typed_controls,
                      "hidden_lasersite_cosmetic_strict_report": cosmetic_report,
                      "hidden_lasersite_cosmetic_allowed_report": allowed_report,
                      "hidden_lasersite_allowed_fields": list(cosmetic_field_controls),
                      "hidden_to_free_lasersite_lifecycle": lifecycle_report,
                      "valid_hit_to_free_free_metadata_change_and_unrelated_reuse_clear_provenance": "pass",
                      "lasersite_metadata_remains_strict": eligibility_controls,
                      "valid_hit_lasersite_remains_strict": valid_hit_report["first_unexplained_difference"],
                      "non_lasersite_x_remains_strict": json.loads(non_laser_proc.stdout)["first_unexplained_difference"],
                      "unequal_length_control": short_diff,
                      "early_difference_preserved_with_unequal_length": early_short_diff,
                      "state_trace_bytes": native_ok.stat().st_size,
                      "retained_directory": str(work) if not cleanup else None}, indent=2))
    if cleanup:
        shutil.rmtree(work)


if __name__ == "__main__":
    main()
