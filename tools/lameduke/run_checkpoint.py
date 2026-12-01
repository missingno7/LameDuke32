"""Run the reference validation checkpoint or the shared-engine module gate."""
from __future__ import annotations

import argparse
from collections import Counter
import hashlib
import json
import os
from pathlib import Path
import re
import struct
import subprocess
import sys
import time

sys.dont_write_bytecode = True
from dos_trace import steps as dos_steps, symbols as dos_symbols
from replay_shared import SHIPPED_DEMOS


ROOT = Path(__file__).resolve().parents[2]
DEFAULT_ASSETS = Path(r"D:\Prog\lameduke_recon\assets")
DEFAULT_SHIPPED_REFERENCE = Path(r"D:\Prog\lameduke_recon\build\workers\audit-rerun2\exe")
DEFAULT_ADDITIONAL_REFERENCE = Path(r"D:\Prog\lameduke_recon\build\workers\exeval\f2")
DEFAULT_BASELINE_ROOT = Path(r"D:\Prog\LameDuke32\obj\lameduke")
HISTORICAL_SCRIPT_BASE = 0x0026B6C8
SCRIPT_BYTES = 6144 * 4
EXPECTED_UB = {
    "certcourse-N2": (91, "sprite[222].y"),
    "certL3-DRONE1-2": (71, "sprite[175].yvel"),
    "certL2-slime-gate": (163, "sprite[264].x"),
    "certnavL2": (391, "sprite[264].x"),
    "certflight-O1": (460, "sprite[249].x"),
}


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def load_json(path: Path):
    return json.loads(path.read_text(encoding="utf-8"))


def baseline_receipts(root: Path, label: str, profile: str):
    for capture_root in (root / "validation", root.parent / "checkpoints" / label):
        shipped = capture_root / f"shipped-{label}-{profile}" / "suite.json"
        additional = capture_root / f"additional-{label}-{profile}" / "additional-recordings.json"
        if shipped.is_file() and additional.is_file():
            return shipped, additional
    raise ValueError(f"missing preceding {profile} native capture receipts for {label}")


def write_json(path: Path, value):
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = path.with_suffix(path.suffix + ".tmp")
    temporary.write_text(json.dumps(value, indent=2) + "\n", encoding="utf-8")
    temporary.replace(path)


def overlaps(left: Path, right: Path) -> bool:
    left_s, right_s = os.path.normcase(str(left.resolve())), os.path.normcase(str(right.resolve()))
    try:
        return os.path.commonpath((left_s, right_s)) in (left_s, right_s)
    except ValueError:
        return False


def run_logged(command, cwd: Path, log_path: Path, timeout: int, *, check_world_extensions=False):
    environment = {**os.environ, "PYTHONDONTWRITEBYTECODE": "1"}
    if check_world_extensions:
        environment["LD_CHECK_WORLD_EXTENSIONS"] = "1"
    started = time.monotonic()
    record = {"command": [str(part) for part in command], "cwd": str(cwd),
              "log": str(log_path.resolve()), "timeout_seconds": timeout}
    try:
        process = subprocess.run(command, cwd=cwd, capture_output=True, text=True,
                                 timeout=timeout, env=environment)
        record.update({"exit_code": process.returncode, "stdout": process.stdout,
                       "stderr": process.stderr})
    except subprocess.TimeoutExpired as error:
        record.update({"exit_code": None, "timed_out": True,
                       "stdout": error.stdout.decode(errors="replace") if isinstance(error.stdout, bytes) else (error.stdout or ""),
                       "stderr": error.stderr.decode(errors="replace") if isinstance(error.stderr, bytes) else (error.stderr or "")})
    except OSError as error:
        record.update({"exit_code": None, "launch_error": str(error), "stdout": "", "stderr": ""})
    record["elapsed_seconds"] = round(time.monotonic() - started, 3)
    log_path.parent.mkdir(parents=True, exist_ok=True)
    log_path.write_text("COMMAND: " + json.dumps(record["command"]) + "\n"
                        + "STDOUT:\n" + record["stdout"] + "\nSTDERR:\n"
                        + record["stderr"] + "\n", encoding="utf-8")
    return record


def first_dmo(root: Path, capture_id: str, metadata):
    overlay = root / "replay" / capture_id / "o" / "overlay"
    names = [name for name in metadata.get("aliases", {})
             if isinstance(name, str) and name.upper().endswith(".DMO")]
    if len(names) != 1:
        raise ValueError(f"{capture_id}: expected one DMO alias, found {names}")
    path = overlay / names[0]
    if not path.is_file():
        raise ValueError(f"{capture_id}: DOS DMO alias is missing: {path}")
    return path


def word_at(state: bytes | bytearray, address: int, object_base: int) -> int:
    offset = address - object_base
    if offset < 0 or offset + 4 > len(state):
        raise ValueError(f"DOS symbol address {address:#x} is outside object 2")
    return struct.unpack_from("<I", state, offset)[0]


def script_index(value: int, base: int, allow_end: bool = False):
    end = base + SCRIPT_BYTES
    if value == 0:
        return None
    if value < base or value > end or (value == end and not allow_end):
        raise ValueError(f"DOS script reference {value:#010x} is outside [{base:#010x}, {end:#010x})")
    if (value - base) % 4:
        raise ValueError(f"DOS script reference {value:#010x} is not base + 4*k")
    return (value - base) // 4


def verify_dos_script_addresses(shipped_reference: Path, additional_reference: Path,
                                additional_ids: list[str]):
    captures = [(shipped_reference, f"cert{i}") for i in range(8)]
    captures.extend((additional_reference, capture_id) for capture_id in additional_ids)
    report = {"script_address": HISTORICAL_SCRIPT_BASE,
              "script_address_hex": f"0x{HISTORICAL_SCRIPT_BASE:08X}",
              "script_bytes": SCRIPT_BYTES, "capture_count": len(captures),
              "captures": []}
    symbol_cache = {}
    for reference_root, capture_id in captures:
        if reference_root not in symbol_cache:
            symbol_cache[reference_root] = dos_symbols(reference_root)
        symbols_map, object_base = symbol_cache[reference_root]
        actual_base = symbols_map.get("script")
        if actual_base != HISTORICAL_SCRIPT_BASE:
            raise ValueError(f"{reference_root}: calibrated script symbol is {actual_base!r}, expected 0x26B6C8")
        if object_base != 0x00254000:
            raise ValueError(f"{reference_root}: object-2 base is {object_base:#x}, expected 0x254000")
        capture_root = reference_root / "replay" / capture_id / "o"
        metadata = load_json(capture_root / "inputs.json")
        dmo = first_dmo(reference_root, capture_id, metadata)
        cursor, state = next(dos_steps(capture_root, dmo))
        if cursor != 0:
            raise ValueError(f"{capture_id}: DOS first snapshot cursor is {cursor}")

        projected = {}
        for name in ("scriptptr", "insptr"):
            value = word_at(state, symbols_map[name], object_base)
            index = script_index(value, actual_base, allow_end=True)
            if index is None:
                raise ValueError(f"{capture_id}: DOS {name} is null in its first snapshot")
            projected[name] = {"address": value, "address_hex": f"0x{value:08X}",
                               "script_word_index": index}

        roots_count = 0
        roots_address = symbols_map["actorscrptr"] - object_base
        for index in range(4096):
            value, = struct.unpack_from("<I", state, roots_address + index * 4)
            if value:
                script_index(value, actual_base)
                roots_count += 1

        cell_counts = {"action": 0, "move": 0}
        cell_samples = []
        hittype_address = symbols_map["hittype"] - object_base
        for row in range(4096):
            for kind, cell in (("action", 4), ("move", 1)):
                value, = struct.unpack_from("<I", state, hittype_address + row * 20 + cell * 4)
                if actual_base <= value < actual_base + SCRIPT_BYTES:
                    word_index = script_index(value, actual_base)
                    cell_counts[kind] += 1
                    if len(cell_samples) < 8:
                        cell_samples.append({"row": row, "kind": kind, "cell": cell,
                                             "address": value, "address_hex": f"0x{value:08X}",
                                             "script_word_index": word_index})
        if not sum(cell_counts.values()):
            raise ValueError(f"{capture_id}: no DOS action/move script references in the first snapshot")
        report["captures"].append({
            "capture_id": capture_id, "reference_work": str(reference_root),
            "first_snapshot_cursor": cursor, "scriptptr": projected["scriptptr"],
            "insptr": projected["insptr"], "actor_root_reference_count": roots_count,
            "action_move_reference_cells": cell_counts,
            "action_move_examples": cell_samples,
        })
    return report


def count_values(values):
    return dict(sorted(Counter(values).items()))


def inspect_shipped(receipt_path: Path):
    receipt = load_json(receipt_path)
    if len(receipt.get("demos", [])) != 8:
        raise ValueError(f"{receipt_path}: expected all eight shipped demos")
    cases = []
    for case in receipt["demos"]:
        comparison_path = Path(case["comparison"].get(
            "first_difference_report", Path(case["state"]).parent.parent / "comparison.json"))
        comparison = load_json(comparison_path)
        observed = comparison.get("observed_steps", {})
        complete = (comparison.get("decode_error") is None
                    and observed.get("native") == observed.get("reference")
                    and observed.get("paired") == observed.get("native"))
        schedule_equal = case.get("schedule_equal") is True
        cases.append({"capture_id": case["name"], "classification": comparison.get("classification"),
                      "strict_status": comparison.get("strict_status"),
                      "native_completed": case.get("run", {}).get("ok") is True,
                      "complete": complete,
                      "inputs_match_dmo": complete and case.get("run", {}).get("ok") is True,
                      "frame_clock_schedule_equal": schedule_equal,
                      "frames": case.get("schedule_frames", [None, None])[0],
                      "comparison": str(comparison_path.resolve()),
                      "first_difference": comparison.get("first_difference"),
                      "first_unexplained_difference": comparison.get("first_unexplained_difference")})
    classifications = count_values(case["classification"] for case in cases)
    strict = count_values(case["strict_status"] for case in cases)
    return {"receipt": str(receipt_path.resolve()), "status": receipt.get("status"),
            "recordings": len(cases), "strict_status_counts": strict,
            "classification_counts": classifications,
            "input_match_count": sum(case["inputs_match_dmo"] for case in cases),
            "frame_clock_schedule_match_count": sum(case["frame_clock_schedule_equal"] for case in cases),
            "frame_count": sum(case["frames"] or 0 for case in cases),
            "cases": cases}


def inspect_additional(receipt_path: Path, expected_ids: list[str]):
    receipt = load_json(receipt_path)
    if receipt.get("selected_capture_ids") != expected_ids:
        raise ValueError(f"{receipt_path}: selected additional IDs differ from the canonical corpus")
    all_cases = {case["capture_id"]: case for case in receipt.get("cases", [])}
    if set(all_cases) != set(expected_ids):
        raise ValueError(f"{receipt_path}: case IDs differ from the selected canonical corpus")
    duplicates = {case["capture_id"]: case.get("duplicate_of")
                  for case in receipt.get("deduplicates", [])}
    cases = []
    for capture_id in expected_ids:
        case = all_cases[capture_id]
        if case.get("status") == "duplicate":
            continue
        comparison = case.get("comparison", {})
        schedule = case.get("schedule", {})
        native_completed = case.get("native_run", {}).get("exit_code") == 0
        cases.append({"capture_id": capture_id,
                      "classification": comparison.get("classification"),
                      "strict_status": comparison.get("strict_status"),
                      "native_completed": native_completed,
                      "complete": comparison.get("complete") is True,
                      "inputs_match_dmo": comparison.get("complete") is True and native_completed,
                      "frame_clock_schedule_equal": schedule.get("equal") is True,
                      "frames": schedule.get("native_frames"),
                      "comparison": case.get("comparison", {}).get("report"),
                      "first_unexplained_difference": comparison.get("first_unexplained_difference")})
    classifications = count_values(case["classification"] for case in cases)
    strict = count_values(case["strict_status"] for case in cases)
    ub_cases = {}
    for case in cases:
        difference = case.get("first_unexplained_difference") or {}
        if case["classification"] == "unexplained":
            ub_cases[case["capture_id"]] = (difference.get("cursor"), difference.get("field"))
    return {"receipt": str(receipt_path.resolve()), "status": receipt.get("status"),
            "selected_recordings": len(expected_ids), "unique_recordings": len(cases),
            "duplicate_map": duplicates, "strict_status_counts": strict,
            "classification_counts": classifications,
            "native_completed_count": sum(case["native_completed"] for case in cases),
            "input_match_count": sum(case["inputs_match_dmo"] for case in cases),
            "frame_clock_schedule_match_count": sum(case["frame_clock_schedule_equal"] for case in cases),
            "frame_count": sum(case["frames"] or 0 for case in cases),
            "documented_ub_first_differences": {key: list(value) for key, value in sorted(ub_cases.items())},
            "cases": cases}


def inspect_native_cross(receipt_path: Path):
    receipt = load_json(receipt_path)
    cases = []
    for case in receipt.get("cases", []):
        report_path = Path(case["report"])
        report = load_json(report_path)
        schedule = report.get("schedule") or {}
        cases.append({"kind": case.get("kind"), "case_id": case.get("case_id"),
                      "status": case.get("status"), "input_stream_equal": report.get("input_stream_equal") is True,
                      "frame_clock_schedule_equal": schedule.get("equal") is True,
                      "paired_steps": report.get("observed_steps", {}).get("paired"),
                      "report": str(report_path.resolve())})
    equal = sum(case["status"] == "equal" for case in cases)
    return {"receipt": str(receipt_path.resolve()), "status": receipt.get("status"),
            "expected_comparisons": receipt.get("expected_comparisons"),
            "comparisons": len(cases), "equal": equal,
            "divergent": sum(case["status"] == "divergent" for case in cases),
            "incomplete": sum(case["status"] not in ("equal", "divergent") for case in cases),
            "input_match_count": sum(case["input_stream_equal"] for case in cases),
            "frame_clock_schedule_match_count": sum(case["frame_clock_schedule_equal"] for case in cases),
            "cases": cases}


def add_error(summary, message):
    summary.setdefault("errors", []).append(message)


def module_main(argv) -> int:
    parser = argparse.ArgumentParser(description="Gate both LameDuke module profiles against the reference.")
    parser.add_argument("--debug-exe", type=Path, required=True)
    parser.add_argument("--release-exe", type=Path, required=True)
    parser.add_argument("--oracle", type=Path, default=ROOT / "lameduke32-reference.exe")
    parser.add_argument("--assets", type=Path, default=DEFAULT_ASSETS)
    parser.add_argument("--reference-work", type=Path, default=DEFAULT_ADDITIONAL_REFERENCE)
    parser.add_argument("--capture-root", type=Path, help="defaults to replay/ under --reference-work")
    parser.add_argument("--output-root", type=Path, required=True)
    parser.add_argument("--jobs", type=int, default=3, help="concurrent recordings per profile")
    parser.add_argument("--framebuffer-check", action="store_true",
                        help="also gate classic presentation on eight debug and 83 release recordings")
    parser.add_argument("--framebuffer-oracle", type=Path,
                        help="reference rebuilt with --framebuffer-out, if different from --oracle")
    parser.add_argument("--framebuffer-allowlist", type=Path)
    parser.add_argument("--framebuffer-regions", type=Path)
    parser.add_argument("--live-diff", action="store_true",
                        help="also compare scripted DOS, reference and symbol-bearing debug live sessions")
    args = parser.parse_args(argv)

    builds = {}
    for name, path in (("debug", args.debug_exe), ("release", args.release_exe), ("oracle", args.oracle)):
        path = path.resolve()
        if not path.is_file():
            parser.error(f"{name} executable does not exist: {path}")
        builds[name] = {"path": str(path), "sha256": sha256(path)}
    if len({build["sha256"] for build in builds.values()}) != len(builds):
        parser.error("debug, release, and reference must be distinct executables")
    framebuffer_oracle = builds["oracle"]
    if args.framebuffer_oracle:
        path = args.framebuffer_oracle.resolve()
        if not path.is_file():
            parser.error(f"framebuffer reference executable does not exist: {path}")
        framebuffer_oracle = {"path": str(path), "sha256": sha256(path)}
    output = args.output_root.resolve()
    if output.exists() and (not output.is_dir() or any(output.iterdir())):
        parser.error(f"--output-root must be fresh or empty: {output}")
    if args.jobs < 1:
        parser.error("--jobs must be positive")
    assets, reference_work = args.assets.resolve(), args.reference_work.resolve()
    capture_root = (args.capture_root or reference_work / "replay").resolve()
    for path in (assets, reference_work, capture_root):
        if not path.is_dir() or overlaps(output, path):
            parser.error(f"missing source directory or overlapping output: {path}")

    summary = {"format": "LameDuke32 module checkpoint v1", "status": "running",
               "builds": builds, "profiles": {}}
    summary_path = output / "summary.json"
    write_json(summary_path, summary)
    for stage, profile, mode in (("debug", "debug", None), ("release", "release", None),
                                 ("presentation-classic", "release", "classic"),
                                 ("presentation-polymost", "release", "polymost")):
        replay_dir = output / stage
        command = [sys.executable, "-B", str(ROOT / "tools/lameduke/replay_shared.py"),
                   "--port", builds[profile]["path"], "--oracle", builds["oracle"]["path"],
                   "--assets", str(assets), "--reference-work", str(reference_work),
                   "--capture-root", str(capture_root), "--output", str(replay_dir),
                   "--jobs", str(args.jobs), "--all", "--discard-traces"]
        if mode:
            command.extend(("--presentation", "--mode", mode))
        record = run_logged(command, ROOT, output / "logs" / f"{stage}.log", 83 * 2 * 180 + 60,
                            check_world_extensions=True)
        receipt = replay_dir / "results.json"
        results = load_json(receipt) if receipt.is_file() else {}
        equal = {name for name, report in results.items() if report["status"] == "equal"
                 and report["schedule_bytes_equal"] is True
                 and (report.get("mode") == mode if mode else report["schedule"]["equal"] is True)}
        shipped = len(equal.intersection(SHIPPED_DEMOS))
        additional = len(equal.difference(SHIPPED_DEMOS))
        passed = record["exit_code"] == 0 and len(results) == 83 and shipped == 8 and additional == 75
        summary["profiles"][stage] = {
            "passed": passed, "cases": len(results), "shipped_equal": shipped, "additional_equal": additional,
            "failures": sorted(results.keys() - equal), "exit_code": record["exit_code"],
            "receipt": str(receipt) if receipt.is_file() else None, "log": record["log"],
        }
        write_json(summary_path, summary)
        print(f"{stage}: {shipped}/8 shipped, {additional}/75 additional", flush=True)
    passed = all(result["passed"] for result in summary["profiles"].values())
    # The canonical replays exercise every simulated tic in both profiles.
    # A missing marker also fails the stage, so an unchecked build cannot pass.
    summary["world_extensions"] = {}
    for profile in ("debug", "release"):
        replay_dir = output / profile
        logs = sorted(replay_dir.glob("*/port.log"))
        failures = []
        for log in logs:
            data = log.read_bytes()
            if b"1994 world invariant enabled" not in data or b"1994 world invariant: " in data:
                failures.append(log.parent.name)
        stage_passed = len(logs) == 83 and not failures
        summary["world_extensions"][profile] = {
            "passed": stage_passed, "cases": len(logs), "failures": failures,
        }
        passed &= stage_passed
        print(f"{profile} world extensions: {len(logs) - len(failures)}/83 passed", flush=True)
    write_json(summary_path, summary)
    fixture = ROOT / "tools/lameduke/fixtures/can-shot.DMO"
    summary["presentation_fixtures"] = {}
    for mode in ("classic", "polymost"):
        stage = f"can-shot-{mode}"
        target = output / stage
        command = [sys.executable, "-B", str(ROOT / "tools/lameduke/replay_shared.py"),
                   "--port", builds["release"]["path"], "--oracle", builds["oracle"]["path"],
                   "--assets", str(assets), "--reference-work", str(reference_work),
                   "--output", str(target), "--recording", str(fixture), "--discard-traces",
                   "--presentation", "--mode", mode]
        record = run_logged(command, ROOT, output / "logs" / f"{stage}.log", 2 * 180 + 60,
                            check_world_extensions=True)
        receipt = target / "results.json"
        stage_passed = record["exit_code"] == 0
        summary["presentation_fixtures"][stage] = {
            "passed": stage_passed, "exit_code": record["exit_code"],
            "receipt": str(receipt) if receipt.is_file() else None, "log": record["log"],
        }
        passed &= stage_passed
        write_json(summary_path, summary)
        print(f"{stage}: {'passed' if stage_passed else 'failed'}", flush=True)
    if args.framebuffer_check:
        summary["framebuffers"] = {"oracle": framebuffer_oracle, "profiles": {}}
        for profile in ("debug", "release"):
            target = output / "framebuffers" / profile
            command = [sys.executable, "-B", str(ROOT / "tools/lameduke/compare_framebuffers.py"),
                       "--port", builds[profile]["path"], "--oracle", framebuffer_oracle["path"],
                       "--assets", str(assets), "--capture-root", str(capture_root),
                       "--output", str(target), "--jobs", str(args.jobs)]
            expected = 8
            if profile == "release":
                command.append("--all")
                expected = 83
            for flag, path in (("--allowlist", args.framebuffer_allowlist),
                               ("--regions", args.framebuffer_regions)):
                if path:
                    command.extend((flag, str(path.resolve())))
            record = run_logged(command, ROOT, output / "logs" / f"framebuffer-{profile}.log",
                                expected * 2 * 180 + 60, check_world_extensions=True)
            receipt = target / "results.json"
            outcomes = load_json(receipt) if receipt.is_file() else {}
            failures = sorted(name for name, result in outcomes.items() if result["status"] != "pass")
            stage_passed = record["exit_code"] == 0 and len(outcomes) == expected and not failures
            summary["framebuffers"]["profiles"][profile] = {
                "passed": stage_passed, "cases": len(outcomes), "failures": failures,
                "exit_code": record["exit_code"], "receipt": str(receipt) if receipt.is_file() else None,
                "log": record["log"],
            }
            passed &= stage_passed
            write_json(summary_path, summary)
            print(f"{profile} framebuffers: {len(outcomes) - len(failures)}/{expected} passed", flush=True)
    if args.live_diff:
        live_output = output / "live"
        command = [sys.executable, "-B", str(ROOT / "tools/lameduke/live_diff.py"),
                   "--port", builds["debug"]["path"], "--reference", builds["oracle"]["path"],
                   "--assets", str(assets), "--output", str(live_output)]
        record = run_logged(command, ROOT, output / "logs" / "live.log", 1800,
                            check_world_extensions=True)
        receipt = live_output / "results.json"
        results = load_json(receipt) if receipt.is_file() else {}
        live_passed = record["exit_code"] == 0 and results.get("status") == "equal"
        summary["live"] = {"passed": live_passed, "exit_code": record["exit_code"],
                           "status": results.get("status"), "counts": results.get("counts"),
                           "receipt": str(receipt) if receipt.is_file() else None, "log": record["log"]}
        passed &= live_passed
    summary["status"] = "complete" if passed else "failed"
    write_json(summary_path, summary)
    print(summary_path, flush=True)
    return 0 if passed else 1


def heightmap_main(argv) -> int:
    from generate_heightmap_fixtures import FIXTURES, MAPS, stage_assets

    parser = argparse.ArgumentParser(description="Gate the DOS-recorded v5 heightmap fixtures.")
    parser.add_argument("--port", type=Path, default=ROOT / "lameduke32.exe")
    parser.add_argument("--oracle", type=Path, default=ROOT / "lameduke32-reference.exe")
    parser.add_argument("--assets", type=Path, default=DEFAULT_ASSETS)
    parser.add_argument("--output-root", type=Path, required=True)
    args = parser.parse_args(argv)
    output = args.output_root.resolve()
    assets = args.assets.resolve()
    if not assets.is_dir() or overlaps(output, assets):
        parser.error("--assets must exist and be separate from --output-root")
    if output.exists() and (not output.is_dir() or any(output.iterdir())):
        parser.error("--output-root must be fresh or empty")
    for path in (args.port, args.oracle):
        if not path.is_file():
            parser.error(f"missing executable: {path}")

    summary = {"format": "LameDuke32 heightmap checkpoint v1", "status": "running", "maps": {}}
    summary_path = output / "summary.json"
    write_json(summary_path, summary)
    passed = True
    for name in MAPS:
        data = output / "assets" / name
        stage_assets(assets, data, name)
        common = ["--port", str(args.port.resolve()), "--oracle", str(args.oracle.resolve()),
                  "--assets", str(data), "--recording", str(FIXTURES / f"{name}.DMO"), "--jobs", "1"]
        results = summary["maps"][name] = {}
        for stage, tool, extra, status in (
            ("presentation", "replay_shared.py",
             ["--reference-work", str(DEFAULT_ADDITIONAL_REFERENCE), "--discard-traces",
              "--presentation", "--mode", "classic"], "equal"),
            ("framebuffer", "compare_framebuffers.py", ["--baseline", str(FIXTURES / "baseline.json")], "pass"),
        ):
            target = output / stage / name
            command = [sys.executable, "-B", str(ROOT / "tools/lameduke" / tool),
                       *common, "--output", str(target), *extra]
            record = run_logged(command, ROOT, output / "logs" / f"{name}-{stage}.log", 420)
            receipt = target / "results.json"
            outcomes = load_json(receipt) if receipt.is_file() else {}
            result = outcomes.get(name, {})
            stage_passed = (record["exit_code"] == 0 and result.get("status") == status
                            and (stage != "presentation" or result.get("schedule_bytes_equal") is True))
            results[stage] = {"passed": stage_passed, "exit_code": record["exit_code"],
                              "receipt": str(receipt) if receipt.is_file() else None, "log": record["log"]}
            passed &= stage_passed
            write_json(summary_path, summary)
            print(f"{name} {stage}: {'passed' if stage_passed else 'failed'}", flush=True)
    summary["status"] = "complete" if passed else "failed"
    write_json(summary_path, summary)
    return 0 if passed else 1


def main() -> int:
    if sys.argv[1:2] == ["module"]:
        return module_main(sys.argv[2:])
    if sys.argv[1:2] == ["--heightmap-check"]:
        return heightmap_main(sys.argv[2:])
    parser = argparse.ArgumentParser(description=__doc__,
                                     epilog="Use 'module --help' or '--heightmap-check --help' for focused gates.")
    parser.add_argument("--label", required=True, help="checkpoint label used in output paths")
    parser.add_argument("--output-root", type=Path, required=True,
                        help="fresh or empty directory for raw captures, logs and summary.json")
    parser.add_argument("--debug-exe", type=Path, required=True)
    parser.add_argument("--release-exe", type=Path, required=True)
    parser.add_argument("--x64-debug-exe", type=Path)
    parser.add_argument("--x64-release-exe", type=Path)
    parser.add_argument("--canonical-proof", action="store_true",
                        help="require byte-identical conversion from LDV0001 and its provenance companion")
    parser.add_argument("--assets", type=Path, default=DEFAULT_ASSETS)
    parser.add_argument("--shipped-reference-work", type=Path, default=DEFAULT_SHIPPED_REFERENCE)
    parser.add_argument("--additional-reference-work", type=Path, default=DEFAULT_ADDITIONAL_REFERENCE)
    parser.add_argument("--baseline-label", default="con-emission",
                        help="label of the preceding checkpoint's archived executables and suites")
    parser.add_argument("--baseline-root", type=Path, default=DEFAULT_BASELINE_ROOT,
                        help="obj/lameduke containing preceding checkpoint receipts and executables")
    parser.add_argument("--demo-timeout", type=int, default=120)
    parser.add_argument("--additional-timeout", type=int, default=120)
    parser.add_argument("--comparison-timeout", type=int, default=120)
    parser.add_argument("--map-timeout", type=int, default=300)
    args = parser.parse_args()

    if not re.fullmatch(r"[A-Za-z0-9._-]+", args.label):
        parser.error("--label may contain only letters, numbers, dot, underscore and dash")
    for name in ("demo_timeout", "additional_timeout", "comparison_timeout", "map_timeout"):
        if getattr(args, name) < 1:
            parser.error(f"--{name.replace('_', '-')} must be positive")
    assets = args.assets.resolve()
    shipped_reference = args.shipped_reference_work.resolve()
    additional_reference = args.additional_reference_work.resolve()
    baseline_root = args.baseline_root.resolve()
    output = args.output_root.resolve()
    executables = {"debug": args.debug_exe.resolve(), "release": args.release_exe.resolve()}
    if bool(args.x64_debug_exe) != bool(args.x64_release_exe):
        parser.error("--x64-debug-exe and --x64-release-exe must be supplied together")
    peers = ({"debug": args.x64_debug_exe.resolve(), "release": args.x64_release_exe.resolve()}
             if args.x64_debug_exe else {})
    for profile, executable in peers.items():
        if not executable.is_file():
            parser.error(f"{profile} cross-architecture executable does not exist: {executable}")
    trace_options = ["--canonical-out"] if peers or args.canonical_proof else []
    if args.canonical_proof:
        trace_options.append("--provenance-out")
    if not assets.is_dir() or not shipped_reference.is_dir() or not additional_reference.is_dir():
        parser.error("assets or reference-work directory does not exist")
    if not baseline_root.is_dir():
        parser.error(f"preceding checkpoint root does not exist: {baseline_root}")
    for profile, executable in executables.items():
        if not executable.is_file():
            parser.error(f"{profile} candidate executable does not exist: {executable}")
    if output.exists() and (not output.is_dir() or any(output.iterdir())):
        parser.error(f"--output-root must be fresh or empty: {output}")
    if any(overlaps(output, path) for path in
           (assets, shipped_reference, additional_reference, baseline_root)):
        parser.error("--output-root must not overlap assets, DOS references, or the preceding checkpoint")

    replay_root = additional_reference / "replay"
    shipped_ids = [f"cert{i}" for i in range(8)]
    additional_ids = sorted((path.name for path in replay_root.iterdir()
                             if path.is_dir() and path.name.startswith("cert")
                             and path.name not in shipped_ids), key=str.casefold)
    if len(additional_ids) != 76:
        parser.error(f"canonical additional corpus must select 76 cert IDs, found {len(additional_ids)}")
    output.mkdir(parents=True, exist_ok=True)

    summary_path = output / "summary.json"
    started = time.monotonic()
    summary = {
        "format": "LameDuke32 checkpoint summary v1", "label": args.label,
        "status": "running", "started_utc": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),
        "output_root": str(output), "runtime_seconds": None, "errors": [], "commands": [],
        "inputs": {"assets": str(assets), "shipped_reference_work": str(shipped_reference),
                   "additional_reference_work": str(additional_reference),
                   "additional_capture_ids": additional_ids,
                   "additional_selected_count": len(additional_ids),
                   "additional_unique_expected": 75},
        "builds": {}, "dos_script_address_evidence": None, "profiles": {},
        "map_sweep": None, "comparator_controls": None,
    }

    for profile, executable in executables.items():
        baseline_exe = baseline_root / f"lameduke32-{args.baseline_label}-{profile}.exe"
        if not baseline_exe.is_file():
            add_error(summary, f"missing preceding {profile} baseline executable: {baseline_exe}")
            continue
        try:
            baseline_shipped, baseline_additional = baseline_receipts(baseline_root, args.baseline_label, profile)
        except ValueError as error:
            add_error(summary, str(error))
            continue
        build_receipt = baseline_root / f"build-{args.baseline_label}-{profile}.json"
        summary["builds"][profile] = {
            "candidate": {"path": str(executable), "sha256": sha256(executable)},
            "preceding_baseline": {"path": str(baseline_exe), "sha256": sha256(baseline_exe)},
            "preceding_shipped_receipt": str(baseline_shipped),
            "preceding_additional_receipt": str(baseline_additional),
            "preceding_build_receipt": {"path": str(build_receipt.resolve()),
                                         "sha256": sha256(build_receipt) if build_receipt.is_file() else None},
        }
        old_shipped = load_json(baseline_shipped)
        old_additional = load_json(baseline_additional)
        expected_hash = sha256(baseline_exe)
        if old_shipped.get("executable_sha256") != expected_hash or old_additional.get("executable_sha256") != expected_hash:
            add_error(summary, f"preceding {profile} receipts do not match baseline executable hash {expected_hash}")

    try:
        summary["dos_script_address_evidence"] = verify_dos_script_addresses(
            shipped_reference, additional_reference, additional_ids)
    except Exception as error:
        add_error(summary, f"DOS script-address calibration failed: {type(error).__name__}: {error}")
    write_json(summary_path, summary)

    for profile, executable in executables.items():
        if profile not in summary["builds"]:
            continue
        profile_result = {"shipped": None, "additional": None, "native_cross": None}
        summary["profiles"][profile] = profile_result
        shipped_out = output / f"shipped-{args.label}-{profile}"
        additional_out = output / f"additional-{args.label}-{profile}"
        cross_out = output / f"native-cross-{args.label}-{profile}"

        shipped_cmd = [sys.executable, "-B", str(ROOT / "tools" / "lameduke" / "run_demo_suite.py"),
                       "--exe", str(executable), "--assets", str(assets), "--output", str(shipped_out),
                       "--reference-work", str(shipped_reference), "--timeout", str(args.demo_timeout),
                       "--allow-cosmetic", *trace_options]
        record = run_logged(shipped_cmd, ROOT, output / "logs" / f"shipped-{profile}.log", 8 * args.demo_timeout + 30)
        summary["commands"].append(record)
        write_json(summary_path, summary)
        shipped_receipt = shipped_out / "suite.json"
        if shipped_receipt.is_file():
            try:
                profile_result["shipped"] = inspect_shipped(shipped_receipt)
            except Exception as error:
                add_error(summary, f"{profile} shipped receipt audit failed: {type(error).__name__}: {error}")
        if record.get("exit_code") != 0:
            add_error(summary, f"{profile} shipped runner exited {record.get('exit_code')}")

        additional_cmd = [sys.executable, "-B", str(ROOT / "tools" / "lameduke" / "run_additional_recordings.py"),
                          "--exe", str(executable), "--assets", str(assets),
                          "--reference-work", str(additional_reference), "--output", str(additional_out),
                          "--timeout", str(args.additional_timeout), "--allow-cosmetic", *trace_options]
        for capture_id in additional_ids:
            additional_cmd.extend(("--capture", capture_id))
        record = run_logged(additional_cmd, ROOT, output / "logs" / f"additional-{profile}.log",
                            len(additional_ids) * args.additional_timeout + 60)
        summary["commands"].append(record)
        write_json(summary_path, summary)
        additional_receipt = additional_out / "additional-recordings.json"
        if additional_receipt.is_file():
            try:
                profile_result["additional"] = inspect_additional(additional_receipt, additional_ids)
            except Exception as error:
                add_error(summary, f"{profile} additional receipt audit failed: {type(error).__name__}: {error}")
        if record.get("exit_code") not in (0, 1):
            add_error(summary, f"{profile} additional runner exited unexpectedly: {record.get('exit_code')}")

        baseline_shipped = summary["builds"][profile]["preceding_shipped_receipt"]
        baseline_additional = summary["builds"][profile]["preceding_additional_receipt"]
        cross_cmd = [sys.executable, "-B", str(ROOT / "tools" / "lameduke" / "compare_native_build_suites.py"),
                     "--left-shipped", str(baseline_shipped), "--right-shipped", str(shipped_receipt),
                     "--left-additional", str(baseline_additional), "--right-additional", str(additional_receipt),
                     "--reference-work", str(additional_reference), "--output", str(cross_out),
                     "--timeout", str(args.comparison_timeout)]
        record = run_logged(cross_cmd, ROOT, output / "logs" / f"native-cross-{profile}.log",
                            83 * args.comparison_timeout + 60)
        summary["commands"].append(record)
        write_json(summary_path, summary)
        cross_receipt = cross_out / "native-build-suite-comparison.json"
        if cross_receipt.is_file():
            try:
                profile_result["native_cross"] = inspect_native_cross(cross_receipt)
            except Exception as error:
                add_error(summary, f"{profile} native-cross receipt audit failed: {type(error).__name__}: {error}")
        if record.get("exit_code") != 0:
            add_error(summary, f"{profile} native-cross runner exited {record.get('exit_code')}")

        if trace_options:
            canonical_out = output / f"canonical-{args.label}-{profile}"
            canonical_cmd = [sys.executable, "-B", str(ROOT / "tools/lameduke/run_canonical_suite.py"),
                             "--left-shipped", str(shipped_receipt), "--left-additional", str(additional_receipt),
                             "--reference-work", str(additional_reference), "--output", str(canonical_out),
                             "--timeout", str(max(args.demo_timeout, args.additional_timeout))]
            if peers:
                canonical_cmd += ["--right-exe", str(peers[profile])]
            if args.canonical_proof:
                canonical_cmd.append("--verify-conversion")
            record = run_logged(canonical_cmd, ROOT, output / "logs" / f"canonical-{profile}.log",
                                83 * (max(args.demo_timeout, args.additional_timeout) + args.comparison_timeout) + 60)
            summary["commands"].append(record)
            canonical_receipt = canonical_out / "canonical-suite.json"
            if canonical_receipt.is_file():
                result = load_json(canonical_receipt)
                profile_result["canonical"] = {"receipt": str(canonical_receipt), **result["summary"]}
            if (record.get("exit_code") != 0 or not canonical_receipt.is_file()
                    or profile_result["canonical"]["passed"] != 83):
                add_error(summary, f"{profile} canonical stage did not pass all 83 recordings")

        expected_shipped = profile_result.get("shipped")
        if expected_shipped and (expected_shipped["strict_status_counts"] != {"divergent": 7, "equal": 1}
                                 or expected_shipped["classification_counts"] != {"cosmetic_only": 7, "equal": 1}
                                 or expected_shipped["input_match_count"] != 8
                                 or expected_shipped["frame_clock_schedule_match_count"] != 8):
            add_error(summary, f"{profile} shipped DOS result deviates from expected 1 strict / 7 cosmetic with exact schedules")
        expected_additional = profile_result.get("additional")
        if expected_additional and (expected_additional["unique_recordings"] != 75
                                    or expected_additional["strict_status_counts"] != {"divergent": 23, "equal": 52}
                                    or expected_additional["classification_counts"] != {"cosmetic_only": 18, "equal": 52, "unexplained": 5}
                                    or expected_additional["duplicate_map"] != {"certsample": "certN2.route"}
                                    or expected_additional["native_completed_count"] != 75
                                    or expected_additional["documented_ub_first_differences"] !=
                                       {key: list(value) for key, value in sorted(EXPECTED_UB.items())}
                                    or expected_additional["input_match_count"] != 75
                                    or expected_additional["frame_clock_schedule_match_count"] != 75):
            add_error(summary, f"{profile} additional DOS result deviates from expected 52/18/5 or exact schedules")
        expected_cross = profile_result.get("native_cross")
        if expected_cross and (expected_cross["status"] != "complete"
                               or expected_cross["comparisons"] != 83 or expected_cross["equal"] != 83
                               or expected_cross["divergent"] or expected_cross["incomplete"]
                               or expected_cross["input_match_count"] != 83
                               or expected_cross["frame_clock_schedule_match_count"] != 83):
            add_error(summary, f"{profile} native cross comparison is not exact 83/83")
        write_json(summary_path, summary)

    if "debug" in summary["profiles"]:
        debug_shipped = output / f"shipped-{args.label}-debug" / "suite.json"
        if debug_shipped.is_file():
            receipt = load_json(debug_shipped)
            demo = next((case for case in receipt.get("demos", []) if case.get("name") == "MYDEMO_0.DMO"), None)
            if demo:
                trace = Path(demo["state"])
                control_out = output / f"comparator-controls-{args.label}-debug"
                control_cmd = [sys.executable, "-B", str(ROOT / "tools" / "lameduke" / "test_compare_native_builds.py"),
                               "--trace", str(trace), "--demo", str(assets / "MYDEMO_0.DMO"),
                               "--schedule", str(Path(demo["command"][demo["command"].index("--schedule-out") + 1])),
                               "--reference-work", str(additional_reference), "--output", str(control_out)]
                control_record = run_logged(control_cmd, ROOT, output / "logs" / "comparator-controls.log", 600)
                summary["commands"].append(control_record)
                control_receipt = control_out / "controls.json"
                if control_receipt.is_file():
                    summary["comparator_controls"] = load_json(control_receipt)
                if control_record.get("exit_code") != 0 or not (summary.get("comparator_controls") or {}).get("passed"):
                    add_error(summary, "native comparator negative controls failed")
            else:
                add_error(summary, "debug shipped receipt has no MYDEMO_0.DMO case for comparator controls")

    release_exe = executables["release"]
    map_out = output / f"maps-{args.label}-release"
    map_cmd = [sys.executable, "-B", str(ROOT / "tools" / "lameduke" / "run_map_sweep.py"),
               "--exe", str(release_exe), "--assets", str(assets), "--output", str(map_out)]
    map_record = run_logged(map_cmd, ROOT, output / "logs" / "map-sweep.log", args.map_timeout)
    summary["commands"].append(map_record)
    map_receipt = map_out / "map-sweep.json"
    if map_receipt.is_file():
        summary["map_sweep"] = load_json(map_receipt)
    if (map_record.get("exit_code") != 0 or not summary.get("map_sweep")
            or summary["map_sweep"].get("maps_completed") != 29
            or summary["map_sweep"].get("passed") != 29):
        add_error(summary, "29-map sweep did not pass completely")

    summary["runtime_seconds"] = round(time.monotonic() - started, 3)
    summary["status"] = "failed" if summary["errors"] else "complete"
    write_json(summary_path, summary)
    print(json.dumps({"summary": str(summary_path), "status": summary["status"],
                      "runtime_seconds": summary["runtime_seconds"], "errors": summary["errors"]}, indent=2))
    return 0 if summary["status"] == "complete" else 1


if __name__ == "__main__":
    raise SystemExit(main())
