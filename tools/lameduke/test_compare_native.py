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


def mutate_first_extent_byte(path, extent_name, extent_byte_offset):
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
        cursor, = struct.unpack("<I", f.read(4))
        if cursor != 0:
            raise AssertionError("first generated trace step is not cursor zero")
        f.seek(8, 1)
        while True:
            page, = struct.unpack("<I", f.read(4))
            if page == 0xffffffff:
                raise AssertionError(f"{extent_name}[{extent_byte_offset}] is absent from first state record")
            size, = struct.unpack("<H", f.read(2))
            payload = f.tell()
            if page <= target < page + size:
                f.seek(payload + target - page)
                value = f.read(1)
                f.seek(payload + target - page)
                f.write(bytes((value[0] ^ 1,)))
                return
            f.seek(payload + size)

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


def compare(tool, trace, demo, reference, reference_work):
    return subprocess.run(
        [sys.executable, "-B", str(tool), str(trace), str(demo), str(reference),
         "--reference-work", str(reference_work)], capture_output=True, text=True)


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
    shutil.copyfile(native_ok, truncated)
    with truncated.open("r+b") as f:
        f.truncate(truncated.stat().st_size - 17)
    truncated_result = expect_incomplete(
        "truncated trace", compare(tool, truncated, a.demo.resolve(), a.reference.resolve(), reference_work),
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
                      "state_trace_bytes": native_ok.stat().st_size,
                      "retained_directory": str(work) if not cleanup else None}, indent=2))
    if cleanup:
        shutil.rmtree(work)


if __name__ == "__main__":
    main()
