"""Compare 83 canonical traces with a second build and/or prove x86 conversion."""
from __future__ import annotations

import argparse
from concurrent.futures import ThreadPoolExecutor
import filecmp
from pathlib import Path
import shutil
import struct
import subprocess
import sys

sys.dont_write_bytecode = True

from compare_canonical import compare
from compare_native_build_suites import command_value
from compare_native_builds import load_fields
from ldv_to_canonical import convert
from run_checkpoint import load_json, sha256, write_json


def corpus(shipped_path, additional_path):
    shipped, additional = load_json(shipped_path), load_json(additional_path)
    if shipped["executable_sha256"] != additional["executable_sha256"]:
        raise ValueError("receipts describe different left builds")
    if shipped["assets"] != additional["assets"]:
        raise ValueError("receipts use different asset directories")
    cases = []
    for case in shipped["demos"]:
        if case["run"]["exit_code"] != 0:
            raise ValueError(f"left replay failed for {case['name']}")
        command = case["command"]
        cases.append({"name": case["name"], "kind": "shipped", "command": command,
                      "demo_sha256": case["sha256"], "overlays": []})
    if {case["name"] for case in cases} != {f"MYDEMO_{n}.DMO" for n in range(8)} or len(cases) != 8:
        raise ValueError("expected the eight distinct shipped demo receipts")
    duplicates = {item["capture_id"]: item["duplicate_of"] for item in additional["deduplicates"]}
    if duplicates != {"certsample": "certN2.route"}:
        raise ValueError(f"unexpected additional recording duplicates: {duplicates}")
    for case in additional["cases"]:
        if case["capture_id"] in duplicates:
            continue
        if case.get("native_run", {}).get("exit_code") != 0:
            raise ValueError(f"left replay failed for {case['capture_id']}")
        cases.append({"name": case["capture_id"], "kind": "additional", "command": case["native_command"],
                      "demo_sha256": case["dmo"]["sha256"], "overlays": [*case["aliases"], case["setup"]]})
    if len(cases) != 83 or len({(case["kind"], case["name"]) for case in cases}) != 83:
        raise ValueError("expected 83 distinct recordings")
    return cases, shipped["executable_sha256"]


def replay(case, executable, demo, target, timeout):
    userdir = target / "user"
    userdir.mkdir()
    for overlay in case["overlays"]:
        source = Path(overlay["path"])
        if sha256(source) != overlay["sha256"]:
            raise ValueError(f"overlay hash changed: {source}")
        shutil.copyfile(source, userdir / source.name)
    trace, schedule = target / "state.ldc", target / "schedule.tsv"
    command = [str(executable), "--headless", "--demo", str(demo), "--data",
               str(command_value(case["command"], "--data")), "--userdir", str(userdir),
               "--canonical-out", str(trace), "--schedule-out", str(schedule)]
    if "--debug" in case["command"]:
        command.append("--debug")
    with (target / "replay.log").open("wb") as log:
        process = subprocess.run(command, stdout=log, stderr=subprocess.STDOUT, timeout=timeout)
    if process.returncode:
        raise ValueError(f"replay returned {process.returncode}, see {target / 'replay.log'}")
    return trace, schedule, command


def run_case(case, output, right_exe, proof, timeout, fields):
    result = {"name": case["name"], "kind": case["kind"], "passed": False}
    try:
        command = case["command"]
        demo = command_value(command, "--demo")
        if sha256(demo) != case["demo_sha256"] or "--steps" in command:
            raise ValueError(f"incorrect or partial replay input: {demo}")
        trace, schedule = (command_value(command, flag) for flag in ("--canonical-out", "--schedule-out"))
        target = output / f"{case['kind']}-{case['name']}"
        target.mkdir()
        if proof:
            converted = target / "converted.ldc"
            raw, tags = (command_value(command, flag) for flag in ("--state-out", "--provenance-out"))
            steps = convert(raw, tags, demo, converted)
            equal = filecmp.cmp(converted, trace, shallow=False)
            result["conversion"] = {"byte_identical": equal, "steps": steps, "sha256": sha256(converted),
                                    "raw": str(raw), "provenance": str(tags), "native": str(trace),
                                    "converted": str(converted)}
            if not equal:
                result["conversion"]["difference"] = compare(converted, trace, demo, schedule, schedule, fields)
        if right_exe:
            other, other_schedule, cmd = replay(case, right_exe, demo, target, timeout)
            comparison = compare(trace, other, demo, schedule, other_schedule, fields)
            write_json(target / "comparison.json", {**comparison, "right_command": cmd,
                                                    "left_trace": str(trace), "right_trace": str(other)})
            result["comparison"] = {key: comparison[key] for key in
                                    ("status", "steps", "first_difference", "first_schedule_difference", "decode_error")}
        elif proof and result["conversion"]["byte_identical"]:
            # A proof-only run still requires a complete trace and a valid native schedule.
            result["comparison"] = compare(trace, trace, demo, schedule, schedule, fields)
        result["passed"] = ((not proof or result["conversion"]["byte_identical"])
                            and result["comparison"]["status"] == "equal")
    except (KeyError, OSError, ValueError, struct.error, subprocess.TimeoutExpired) as error:
        result["error"] = str(error)
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--left-shipped", type=Path, required=True)
    parser.add_argument("--left-additional", type=Path, required=True)
    parser.add_argument("--right-exe", type=Path, help="build providing --canonical-out")
    parser.add_argument("--verify-conversion", action="store_true")
    parser.add_argument("--reference-work", type=Path, required=True, help="field catalogue location")
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--timeout", type=int, default=120, help="seconds per peer replay")
    parser.add_argument("--jobs", type=int, default=4)
    args = parser.parse_args()
    if not (args.right_exe or args.verify_conversion) or min(args.timeout, args.jobs) < 1:
        parser.error("choose at least one check and specify positive timeout and job counts")
    output = args.output.resolve()
    if output.exists() and (not output.is_dir() or any(output.iterdir())):
        parser.error(f"--output must be fresh or empty: {output}")
    output.mkdir(parents=True, exist_ok=True)
    right_exe = args.right_exe.resolve(strict=True) if args.right_exe else None
    cases, left_hash = corpus(args.left_shipped, args.left_additional)
    fields = load_fields(args.reference_work.resolve())
    summary = {"expected": 83, "passed": 0, "converted_byte_identical": 0, "equal_with_schedule": 0}
    receipt = {"format": "LameDuke canonical suite v1", "summary": summary, "cases": [],
               "left_executable_sha256": left_hash, "right_executable": str(right_exe) if right_exe else None,
               "right_executable_sha256": sha256(right_exe) if right_exe else None}
    with ThreadPoolExecutor(max_workers=args.jobs) as jobs:
        for index, result in enumerate(jobs.map(lambda case: run_case(
            case, output, right_exe, args.verify_conversion, args.timeout, fields), cases), 1):
            receipt["cases"].append(result)
            summary["passed"] += result["passed"]
            summary["converted_byte_identical"] += result.get("conversion", {}).get("byte_identical", False)
            summary["equal_with_schedule"] += bool(right_exe and result.get("comparison", {}).get("status") == "equal")
            write_json(output / "canonical-suite.json", receipt)
            print(f"[{index}/83] {result['name']}: {'passed' if result['passed'] else 'failed'}", flush=True)
    return 0 if summary["passed"] == 83 else 1


if __name__ == "__main__":
    raise SystemExit(main())
