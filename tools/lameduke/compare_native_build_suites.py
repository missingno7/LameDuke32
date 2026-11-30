"""Compare matching shipped-demo and additional-recording LDV suites from two builds."""
from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys

sys.dont_write_bytecode = True
from run_additional_recordings import write_receipt


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def load(path: Path):
    return json.loads(path.read_text(encoding="utf-8"))


def command_value(command, flag):
    try:
        return Path(command[command.index(flag) + 1])
    except (ValueError, IndexError) as error:
        raise ValueError(f"case command does not include {flag}") from error


def normalized_path(value):
    """Compare Windows receipt paths independent of slash direction/case."""
    path = str(value).replace("\\", "/").rstrip("/")
    return path.casefold() if os.name == "nt" else path


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--left-shipped", type=Path, required=True,
                        help="left build's run_demo_suite.py suite.json")
    parser.add_argument("--right-shipped", type=Path, required=True)
    parser.add_argument("--left-additional", type=Path, required=True,
                        help="left build's run_additional_recordings.py receipt")
    parser.add_argument("--right-additional", type=Path, required=True)
    parser.add_argument("--reference-work", type=Path, required=True,
                        help="read-only reconstruction work tree with fields.py")
    parser.add_argument("--output", type=Path, required=True,
                        help="fresh directory for 83 per-case comparisons and aggregate")
    parser.add_argument("--timeout", type=int, default=120)
    args = parser.parse_args()

    if args.timeout < 1:
        parser.error("--timeout must be positive")
    output = args.output.resolve()
    if output.exists() and (not output.is_dir() or any(output.iterdir())):
        parser.error(f"--output must be fresh or empty: {output}")
    output.mkdir(parents=True, exist_ok=True)

    left_shipped = load(args.left_shipped.resolve())
    right_shipped = load(args.right_shipped.resolve())
    left_additional = load(args.left_additional.resolve())
    right_additional = load(args.right_additional.resolve())
    for name, receipt in (("left shipped", left_shipped), ("right shipped", right_shipped),
                          ("left additional", left_additional),
                          ("right additional", right_additional)):
        if receipt.get("status") not in {"complete", "failed"}:
            parser.error(f"{name} receipt is not final: {receipt.get('status')}")

    if len(left_shipped.get("demos", [])) != 8 or len(right_shipped.get("demos", [])) != 8:
        parser.error("both shipped receipts must contain all eight demos")
    for side, shipped, additional in (("left", left_shipped, left_additional),
                                      ("right", right_shipped, right_additional)):
        if shipped.get("executable_sha256") != additional.get("executable_sha256"):
            parser.error(f"{side} shipped and additional receipts name different executable hashes")
        for receipt in (shipped, additional):
            exe_path = receipt.get("executable")
            exe_hash = receipt.get("executable_sha256")
            if exe_path and Path(exe_path).is_file() and sha256(Path(exe_path)) != exe_hash:
                parser.error(f"{side} executable hash no longer matches its receipt")
    if normalized_path(left_additional.get("assets", "")) != normalized_path(right_additional.get("assets", "")):
        parser.error("left and right receipts use different base asset directories")
    if normalized_path(left_additional.get("reference_work", "")) != normalized_path(right_additional.get("reference_work", "")):
        parser.error("left and right receipts use different DOS reference roots")
    if left_additional.get("selected_capture_ids") is None:
        parser.error("additional receipts omit selected_capture_ids")
    if right_additional.get("selected_capture_ids") is None:
        parser.error("right additional receipt omits selected_capture_ids")
    if (len(left_additional["selected_capture_ids"]) != len(right_additional["selected_capture_ids"])
            or set(left_additional["selected_capture_ids"]) != set(right_additional["selected_capture_ids"])):
        parser.error("additional receipts selected different capture ID sets")
    left_ids = {case["capture_id"] for case in left_additional.get("cases", [])}
    right_ids = {case["capture_id"] for case in right_additional.get("cases", [])}
    if left_ids != right_ids or len(left_ids) != len(left_additional["selected_capture_ids"]):
        parser.error("additional receipts do not contain one final case for every selected ID")

    left_add_cases = {case["capture_id"]: case for case in left_additional["cases"]}
    right_add_cases = {case["capture_id"]: case for case in right_additional["cases"]}
    left_duplicates = {case["capture_id"]: case.get("duplicate_of")
                       for case in left_additional.get("deduplicates", [])}
    right_duplicates = {case["capture_id"]: case.get("duplicate_of")
                        for case in right_additional.get("deduplicates", [])}
    if left_duplicates != right_duplicates:
        parser.error("additional receipts have different duplicate mappings")
    unique_ids = [capture for capture in left_additional["selected_capture_ids"]
                  if capture not in left_duplicates]
    if len(unique_ids) != 75:
        parser.error(f"expected 75 unique additional recordings, found {len(unique_ids)}")

    left_demos = {case["name"]: case for case in left_shipped["demos"]}
    right_demos = {case["name"]: case for case in right_shipped["demos"]}
    if set(left_demos) != set(right_demos):
        parser.error("shipped receipts contain different demo names")
    if any(left_demos[name]["sha256"] != right_demos[name]["sha256"]
           for name in left_demos):
        parser.error("shipped demo hashes differ between suite receipts")

    receipt_path = output / "native-build-suite-comparison.json"
    receipt = {
        "format": "LameDuke32 native build suite comparison v1",
        "status": "running",
        "comparison_basis": "all audited state extents; canonical typed-pointer normalization only",
        "comparison_tool": str(Path(__file__).with_name("compare_native_builds.py").resolve()),
        "comparison_tool_sha256": sha256(Path(__file__).with_name("compare_native_builds.py")),
        "suite_tool": str(Path(__file__).resolve()),
        "suite_tool_sha256": sha256(Path(__file__).resolve()),
        "left": {"shipped_receipt": {"path": str(args.left_shipped.resolve()),
                                      "sha256": sha256(args.left_shipped.resolve())},
                 "additional_receipt": {"path": str(args.left_additional.resolve()),
                                        "sha256": sha256(args.left_additional.resolve())},
                 "executable": left_additional.get("executable"),
                 "executable_sha256": left_additional.get("executable_sha256")},
        "right": {"shipped_receipt": {"path": str(args.right_shipped.resolve()),
                                       "sha256": sha256(args.right_shipped.resolve())},
                  "additional_receipt": {"path": str(args.right_additional.resolve()),
                                         "sha256": sha256(args.right_additional.resolve())},
                  "executable": right_additional.get("executable"),
                  "executable_sha256": right_additional.get("executable_sha256")},
        "selected_additional_ids": left_additional["selected_capture_ids"],
        "expected_comparisons": 8 + len(unique_ids),
        "cases": [],
    }
    write_receipt(receipt_path, receipt)

    cases = []
    for demo_name in sorted(left_demos):
        left_case, right_case = left_demos[demo_name], right_demos[demo_name]
        demo_path = command_value(left_case["command"], "--demo")
        if not demo_path.is_file():
            raise ValueError(f"shipped demo missing: {demo_path}")
        cases.append({"kind": "shipped", "case_id": demo_name,
                      "left_trace": Path(left_case["state"]),
                      "right_trace": Path(right_case["state"]),
                      "demo": demo_path,
                      "left_schedule": command_value(left_case["command"], "--schedule-out"),
                      "right_schedule": command_value(right_case["command"], "--schedule-out")})
    for capture_id in unique_ids:
        left_case, right_case = left_add_cases[capture_id], right_add_cases[capture_id]
        if left_case.get("native_run", {}).get("exit_code") != 0:
            raise ValueError(f"left native replay did not complete: {capture_id}")
        if right_case.get("native_run", {}).get("exit_code") != 0:
            raise ValueError(f"right native replay did not complete: {capture_id}")
        if left_case["dmo"]["sha256"] != right_case["dmo"]["sha256"]:
            raise ValueError(f"captured DMO differs between receipts: {capture_id}")
        cases.append({"kind": "additional", "case_id": capture_id,
                      "left_trace": Path(left_case["native_state"]["path"]),
                      "right_trace": Path(right_case["native_state"]["path"]),
                      "demo": Path(left_case["dmo"]["path"]),
                      "left_schedule": Path(left_case["native_schedule"]["path"]),
                      "right_schedule": Path(right_case["native_schedule"]["path"])})

    tool = Path(__file__).with_name("compare_native_builds.py").resolve()
    for index, case in enumerate(cases, 1):
        case_dir = output / f"{case['kind']}-{case['case_id']}"
        case_dir.mkdir()
        report_path = case_dir / "comparison.json"
        command = [sys.executable, "-B", str(tool), str(case["left_trace"]),
                   str(case["right_trace"]), str(case["demo"]),
                   "--reference-work", str(args.reference_work.resolve()),
                   "--left-schedule", str(case["left_schedule"]),
                   "--right-schedule", str(case["right_schedule"]),
                   "--left-exe", str(left_additional["executable"]),
                   "--right-exe", str(right_additional["executable"]),
                   "--output", str(report_path)]
        try:
            process = subprocess.run(command, capture_output=True, text=True,
                                     timeout=args.timeout)
            report = load(report_path) if report_path.is_file() else None
            case_result = {"kind": case["kind"], "case_id": case["case_id"],
                           "status": report.get("status") if report else "no-report",
                           "exit_code": process.returncode, "command": command,
                           "report": str(report_path.resolve()),
                           "first_difference": report.get("first_difference") if report else None,
                           "first_raw_difference": report.get("first_raw_difference") if report else None,
                           "first_schedule_difference": report.get("first_schedule_difference") if report else None,
                           "decode_error": report.get("decode_error") if report else process.stderr}
        except subprocess.TimeoutExpired as error:
            case_result = {"kind": case["kind"], "case_id": case["case_id"],
                           "status": "timeout", "exit_code": None, "command": command,
                           "report": str(report_path.resolve()),
                           "decode_error": str(error)}
        receipt["cases"].append(case_result)
        receipt["completed_comparisons"] = len(receipt["cases"])
        write_receipt(receipt_path, receipt)
        print(f"[{index}/{len(cases)}] {case['kind']} {case['case_id']}: {case_result['status']}",
              flush=True)

    receipt["status"] = "complete" if len(receipt["cases"]) == len(cases) else "incomplete"
    receipt["equal_count"] = sum(case["status"] == "equal" for case in receipt["cases"])
    receipt["divergent_count"] = sum(case["status"] == "divergent" for case in receipt["cases"])
    receipt["incomplete_count"] = sum(case["status"] not in {"equal", "divergent"}
                                      for case in receipt["cases"])
    write_receipt(receipt_path, receipt)
    print(str(receipt_path.resolve()))
    return 0 if receipt["status"] == "complete" and receipt["incomplete_count"] == 0 else 2


if __name__ == "__main__":
    raise SystemExit(main())
