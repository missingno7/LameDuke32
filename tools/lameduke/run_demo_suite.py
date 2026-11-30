"""Run the eight shipped demos through the native deterministic replay CLI."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import sys

from replay_schedule import read as read_schedule


def text_output(value):
    if value is None:
        return ""
    if isinstance(value, bytes):
        return value.decode("utf-8", errors="replace")
    return str(value)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--exe", type=Path, required=True)
    p.add_argument("--assets", type=Path, required=True)
    p.add_argument("--output", type=Path, required=True)
    p.add_argument("--reference-work", type=Path,
                   help="read-only reconstruction EXE work root with cal/ and replay/cert0..7")
    p.add_argument("--timeout", type=int, default=15, help="seconds allowed per demo process")
    p.add_argument("--canonical-out", action="store_true", help="capture state.ldc for each demo")
    p.add_argument("--provenance-out", action="store_true", help="capture state.ldt for each demo")
    p.add_argument("--steps", type=int,
                   help="limit each replay to a prefix of this many simulation steps")
    p.add_argument("--allow-cosmetic", action="store_true",
                   help="accept complete traces whose only differences are hidden LASERSITE x/y/z/repeats; default remains strict")
    a = p.parse_args()
    exe, assets, output = a.exe.resolve(), a.assets.resolve(), a.output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    if a.timeout < 1:
        p.error("--timeout must be positive")
    receipt = {"executable": str(exe), "executable_sha256": hashlib.sha256(exe.read_bytes()).hexdigest(),
               "assets": str(assets), "status": "running",
               "comparison_policy": "allow-hidden-lasersite-cosmetic" if a.allow_cosmetic else "strict",
               "demos": []}
    out_receipt = output / "suite.json"

    def save_receipt():
        out_receipt.write_text(json.dumps(receipt, indent=2) + "\n", encoding="utf-8")

    save_receipt()
    if a.steps is not None and a.steps < 1:
        p.error("--steps must be positive")
    for n in range(8):
        demo = assets / f"MYDEMO_{n}.DMO"
        if not demo.is_file():
            p.error(f"missing shipped demo: {demo}")
        target = output / f"demo-{n}"
        target.mkdir(parents=True, exist_ok=True)
        userdir = target / "user"
        userdir.mkdir(parents=True, exist_ok=True)
        state = userdir / "state.ldv"
        schedule = userdir / "schedule.tsv"
        compare_out = target / "comparison.json"
        extra = {flag: userdir / filename for flag, filename, enabled in (
            ("--canonical-out", "state.ldc", a.canonical_out),
            ("--provenance-out", "state.ldt", a.provenance_out)) if enabled}
        for stale in (state, schedule, compare_out, *extra.values()):
            stale.unlink(missing_ok=True)
        cmd = [str(exe), "--headless", "--demo", str(demo), "--state-out", str(state),
               "--data", str(assets), "--userdir", str(userdir), "--debug"]
        cmd += ["--schedule-out", str(schedule)]
        for flag, path in extra.items():
            cmd += [flag, str(path)]
        if a.steps is not None:
            cmd += ["--steps", str(a.steps)]
        try:
            run = subprocess.run(cmd, capture_output=True, text=True, timeout=a.timeout)
        except subprocess.TimeoutExpired as error:
            run = None
            run_record = {"exit_code": None, "ok": False, "timed_out": True,
                          "stdout": text_output(error.stdout), "stderr": text_output(error.stderr)}
        except OSError as error:
            run = None
            run_record = {"exit_code": None, "ok": False, "launch_error": str(error),
                          "stdout": "", "stderr": ""}
        if run is not None:
            run_record = {"exit_code": run.returncode, "ok": run.returncode == 0,
                          "stdout": run.stdout, "stderr": run.stderr}
        if not state.is_file() or not state.stat().st_size:
            run_record.update({"ok": False, "state": str(state)})
        else:
            run_record.update({"state": str(state),
                          "bytes": state.stat().st_size}
            )
        case = {"name": demo.name, "sha256": hashlib.sha256(demo.read_bytes()).hexdigest(),
                                "state": str(state), "bytes": state.stat().st_size if state.is_file() else 0,
                                "command": cmd, "run": run_record}
        for flag, path in extra.items():
            case[flag.removeprefix("--").removesuffix("-out")] = str(path)
            if not path.is_file() or not path.stat().st_size:
                run_record["ok"] = False
        if a.reference_work and state.is_file():
            reference_work = a.reference_work.resolve()
            reference_root = reference_work / "replay" / f"cert{n}" / "o"
            compare_cmd = [sys.executable, "-B", str(Path(__file__).with_name("compare_native.py")),
                           str(state), str(demo), str(reference_root), "--reference-work",
                           str(reference_work), "--output", str(compare_out)]
            if a.allow_cosmetic:
                compare_cmd.append("--allow-cosmetic")
            try:
                comparison = subprocess.run(compare_cmd, capture_output=True, text=True,
                                            timeout=a.timeout)
                case["comparison"] = {"exit_code": comparison.returncode,
                                      "first_difference_report": str(compare_out),
                                      "stdout": comparison.stdout, "stderr": comparison.stderr}
            except subprocess.TimeoutExpired as error:
                case["comparison"] = {"exit_code": None, "timed_out": True,
                                      "stdout": text_output(error.stdout),
                                      "stderr": text_output(error.stderr)}
            except OSError as error:
                case["comparison"] = {"exit_code": None, "launch_error": str(error),
                                      "stdout": "", "stderr": ""}
            if compare_out.is_file():
                try:
                    decoded = json.loads(compare_out.read_text(encoding="utf-8"))
                    case["comparison"]["status"] = decoded.get("status")
                    case["comparison"]["strict_status"] = decoded.get("strict_status")
                    case["comparison"]["classification"] = decoded.get("classification")
                    case["comparison"]["first_difference"] = decoded.get("first_difference")
                    case["comparison"]["first_unexplained_difference"] = decoded.get("first_unexplained_difference")
                    case["comparison"]["first_cosmetic_difference"] = decoded.get("first_cosmetic_difference")
                    case["comparison"]["decode_error"] = decoded.get("decode_error")
                except (OSError, ValueError) as error:
                    case["comparison"]["report_error"] = str(error)
            schedule_ref = reference_root / "schedule.tsv"
            try:
                if schedule.is_file() and schedule_ref.is_file():
                    native_rows, reference_rows = read_schedule(schedule), read_schedule(schedule_ref)
                    case["schedule_equal"] = native_rows == reference_rows
                    case["schedule_frames"] = [len(native_rows), len(reference_rows)]
                else:
                    case["schedule_equal"] = False
                    case["schedule_error"] = "one or both schedule.tsv files are missing"
            except Exception as error:
                case["schedule_equal"] = False
                case["schedule_error"] = str(error)
        receipt["demos"].append(case)
        save_receipt()
    print(out_receipt)
    failed = any(not item["run"]["ok"] or
           ("comparison" in item and item["comparison"]["exit_code"] != 0) or
           ("schedule_equal" in item and not item["schedule_equal"])
           for item in receipt["demos"])
    receipt["status"] = "failed" if failed else "complete"
    save_receipt()
    if failed:
        raise SystemExit(1)


if __name__ == "__main__":
    main()
