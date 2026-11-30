"""Replay selected exeval/f2 DOS recordings against their original captures.

The reference tree is read-only.  This runner copies recorded alias files and
SETUP.DAT into each fresh native writable user directory and writes all other
output under --output.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import time

from replay_schedule import read as read_schedule


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def text_output(value):
    if value is None:
        return ""
    if isinstance(value, bytes):
        return value.decode("utf-8", errors="replace")
    return str(value)


def file_record(path: Path):
    return {"path": str(path.resolve()), "exists": path.is_file(),
            "sha256": sha256(path) if path.is_file() else None,
            "bytes": path.stat().st_size if path.is_file() else 0}


def overlaps(left: Path, right: Path) -> bool:
    """Whether either resolved directory contains the other (Windows-safe)."""
    left_s, right_s = os.path.normcase(str(left)), os.path.normcase(str(right))
    try:
        common = os.path.commonpath((left_s, right_s))
    except ValueError:
        return False
    return common == left_s or common == right_s


def write_receipt(path: Path, receipt):
    temp = path.with_suffix(".json.tmp")
    temp.write_text(json.dumps(receipt, indent=2) + "\n", encoding="utf-8")
    # Windows scanners/readers can briefly deny replacing a closed JSON file.
    # Preserve both the previous receipt and this complete candidate on failure.
    for attempt in range(7):
        try:
            temp.replace(path)
            return
        except PermissionError as error:
            if getattr(error, "winerror", None) not in (5, 32, 33) or attempt == 6:
                raise
            time.sleep(0.025 * (2 ** attempt))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", type=Path, required=True)
    parser.add_argument("--assets", type=Path, required=True,
                        help="read-only base game assets matching capture inputs.json")
    parser.add_argument("--reference-work", type=Path, required=True,
                        help="exeval/f2 work root containing replay/<capture-id>/o")
    parser.add_argument("--output", type=Path, required=True,
                        help="new directory for traces, logs and aggregate receipt")
    parser.add_argument("--capture", action="append", required=True, dest="captures",
                        help="capture id; repeat to select multiple recordings")
    parser.add_argument("--timeout", type=int, default=120)
    parser.add_argument("--canonical-out", action="store_true", help="capture state.ldc for each recording")
    parser.add_argument("--provenance-out", action="store_true", help="capture state.ldt for each recording")
    parser.add_argument("--allow-cosmetic", action="store_true",
                        help="opt in to the current narrow hidden-LASERSITE cosmetic classification")
    args = parser.parse_args()

    exe, assets = args.exe.resolve(), args.assets.resolve()
    reference_work, output = args.reference_work.resolve(), args.output.resolve()
    if args.timeout < 1:
        parser.error("--timeout must be positive")
    if len(set(args.captures)) != len(args.captures):
        parser.error("capture ids must be unique")
    if any(Path(name).name != name or name in (".", "..") for name in args.captures):
        parser.error("capture ids must be single directory names")
    if not exe.is_file():
        parser.error(f"native executable does not exist: {exe}")
    if not assets.is_dir():
        parser.error(f"asset directory does not exist: {assets}")
    if not reference_work.is_dir():
        parser.error(f"reference work directory does not exist: {reference_work}")
    if overlaps(output, assets) or overlaps(output, reference_work):
        parser.error("--output must not equal, contain, or be inside --assets or --reference-work")
    if output.exists() and (not output.is_dir() or any(output.iterdir())):
        parser.error(f"--output must be a fresh or empty directory: {output}")
    output.mkdir(parents=True, exist_ok=True)

    receipt = {
        "format": "LameDuke32 additional recording validation v2",
        "status": "running",
        "executable": str(exe), "executable_sha256": sha256(exe),
        "assets": str(assets), "reference_work": str(reference_work),
        "comparison_policy": "allow-hidden-lasersite-cosmetic" if args.allow_cosmetic else "strict",
        "timeout_seconds_per_process": args.timeout,
        "selected_capture_ids": list(args.captures),
        "validation_tool_sources": {
            name: {"path": str((Path(__file__).with_name(name)).resolve()),
                  "sha256": sha256(Path(__file__).with_name(name))}
            for name in ("run_additional_recordings.py", "compare_native.py",
                         "dos_trace.py", "replay_schedule.py")
        },
        "cases": [], "deduplicates": [],
    }
    receipt_path = output / "additional-recordings.json"

    def save_receipt():
        write_receipt(receipt_path, receipt)

    save_receipt()

    seen_signatures = {}
    for capture_id in args.captures:
        case = {"capture_id": capture_id, "status": "running", "errors": []}
        receipt["cases"].append(case)
        save_receipt()
        capture_root = reference_work / "replay" / capture_id / "o"
        inputs_path = capture_root / "inputs.json"
        dos_steps = capture_root / "steps.bin"
        dos_schedule = capture_root / "schedule.tsv"
        dos_observer_config = capture_root / "observer.cfg"
        try:
            case["dos_capture"] = str(capture_root)
            case["inputs"] = file_record(inputs_path)
            case["dos_steps"] = file_record(dos_steps)
            case["dos_schedule"] = file_record(dos_schedule)
            case["dos_observer_config"] = file_record(dos_observer_config)
            if (not inputs_path.is_file() or not dos_steps.is_file()
                    or not dos_schedule.is_file() or not dos_observer_config.is_file()):
                raise ValueError("capture is missing inputs.json, steps.bin, schedule.tsv, or observer.cfg")
            metadata = json.loads(inputs_path.read_text(encoding="utf-8"))
            case["capture_args"] = metadata.get("args")
            if metadata.get("side") != "original":
                raise ValueError(f"inputs.json side is not original: {metadata.get('side')!r}")
            if metadata.get("host_exit") != 0:
                raise ValueError(f"original capture host_exit is {metadata.get('host_exit')!r}")

            overlay = capture_root / "overlay"
            aliases = metadata.get("aliases")
            overlay_files = metadata.get("overlay_files")
            if not isinstance(aliases, dict) or not aliases:
                raise ValueError("inputs.json has no DMO alias/hash")
            if not isinstance(overlay_files, dict):
                raise ValueError("inputs.json has no overlay_files hash map")
            alias_records = []
            for name, expected_hash in sorted(aliases.items()):
                if (not isinstance(name, str) or not name or name in (".", "..")
                        or Path(name).name != name or "/" in name or "\\" in name or ":" in name):
                    raise ValueError(f"unsafe recorded alias filename: {name!r}")
                if not isinstance(expected_hash, str) or len(expected_hash) != 64:
                    raise ValueError(f"invalid SHA-256 for alias {name!r}")
                expected_overlay_hash = overlay_files.get(name)
                alias_path = overlay / name
                if expected_overlay_hash != expected_hash:
                    raise ValueError(f"alias and overlay hashes disagree for {name!r}")
                if not alias_path.is_file() or sha256(alias_path) != expected_hash:
                    raise ValueError(f"overlay alias is missing or hash-mismatched: {name}")
                alias_records.append({"name": name, **file_record(alias_path)})
            case["aliases"] = alias_records
            dmo_names = [name for name in aliases if name.upper().endswith(".DMO")]
            if len(dmo_names) != 1:
                raise ValueError(f"expected exactly one DMO alias, found {dmo_names!r}")
            dmo_name = dmo_names[0]
            dmo = overlay / dmo_name
            case["dmo"] = file_record(dmo)
            expected_dmo_hash = aliases[dmo_name]

            setup = overlay / "SETUP.DAT"
            expected_setup_hash = overlay_files.get("SETUP.DAT")
            if not expected_setup_hash or not setup.is_file() or sha256(setup) != expected_setup_hash:
                raise ValueError("SETUP.DAT is missing or does not match its recorded overlay hash")
            setup_hex = metadata.get("setup")
            try:
                recorded_setup = bytes.fromhex(setup_hex) if isinstance(setup_hex, str) else None
            except ValueError as error:
                raise ValueError("inputs.json setup field is not valid hex") from error
            if recorded_setup is None or recorded_setup != setup.read_bytes():
                raise ValueError("SETUP.DAT bytes do not match inputs.json setup field")
            case["setup"] = file_record(setup)

            # Verify all captured base assets before launching. The list is part
            # of the original recorder's before/after inventory.
            base_hashes = metadata.get("scratch_game_sha256_before_and_after")
            if not isinstance(base_hashes, dict) or not base_hashes:
                raise ValueError("inputs.json has no base-asset hash inventory")
            asset_mismatches = []
            for name, expected in sorted(base_hashes.items()):
                asset = assets / name
                actual = sha256(asset) if asset.is_file() else None
                if actual != expected:
                    asset_mismatches.append({"name": name, "expected": expected,
                                             "actual": actual, "path": str(asset)})
            case["base_asset_count"] = len(base_hashes)
            case["base_asset_mismatches"] = asset_mismatches
            if asset_mismatches:
                raise ValueError(f"{len(asset_mismatches)} base assets differ from capture inputs.json")

            signature_obj = {"args": metadata.get("args"), "setup": metadata.get("setup"),
                             "aliases": sorted(aliases.items()),
                             "dos_steps_sha256": case["dos_steps"]["sha256"],
                             "dos_schedule_sha256": case["dos_schedule"]["sha256"],
                             "observer_cfg_sha256": case["dos_observer_config"]["sha256"]}
            signature = json.dumps(signature_obj, sort_keys=True, separators=(",", ":"))
            previous = seen_signatures.get(signature)
            case["replay_signature"] = signature_obj
            if previous is not None:
                case["status"] = "duplicate"
                case["duplicate_of"] = previous
                receipt["deduplicates"].append({"capture_id": capture_id,
                                                "duplicate_of": previous,
                                                "signature": signature_obj})
                save_receipt()
                continue
            seen_signatures[signature] = capture_id

            # Inputs.json records accepted /d runs as a string. Refuse unknown
            # switches rather than quietly changing the native startup config.
            raw_args = metadata.get("args", "")
            recorded_args = raw_args.split() if isinstance(raw_args, str) else raw_args
            if not isinstance(recorded_args, list) or any(arg.lower() != "/d" for arg in recorded_args):
                raise ValueError(f"unsupported original startup arguments: {raw_args!r}")
            debug = "/d" in [arg.lower() for arg in recorded_args]

            target = output / capture_id
            userdir = target / "user"
            userdir.mkdir(parents=True, exist_ok=True)
            native_aliases = []
            for alias in alias_records:
                source = overlay / alias["name"]
                destination = userdir / alias["name"]
                shutil.copyfile(source, destination)
                copied = file_record(destination)
                if copied["sha256"] != alias["sha256"]:
                    raise ValueError(f"copied alias failed its SHA-256 check: {alias['name']}")
                native_aliases.append({"name": alias["name"], **copied})
            case["native_aliases"] = native_aliases
            native_setup = userdir / "SETUP.DAT"
            shutil.copyfile(setup, native_setup)
            case["native_setup"] = file_record(native_setup)
            if sha256(native_setup) != expected_setup_hash:
                raise ValueError("copied native SETUP.DAT failed its SHA-256 check")

            state = userdir / "state.ldv"
            schedule = userdir / "schedule.tsv"
            comparison_path = target / "comparison.json"
            extra = {flag: userdir / filename for flag, filename, enabled in (
                ("--canonical-out", "state.ldc", args.canonical_out),
                ("--provenance-out", "state.ldt", args.provenance_out)) if enabled}
            for stale in (state, schedule, comparison_path, *extra.values()):
                stale.unlink(missing_ok=True)
            command = [str(exe), "--headless", "--demo", str(dmo),
                       "--state-out", str(state), "--data", str(assets),
                       "--userdir", str(userdir), "--schedule-out", str(schedule)]
            for flag, path in extra.items():
                command += [flag, str(path)]
            if debug:
                command.append("--debug")
            case["native_command"] = command
            try:
                run = subprocess.run(command, capture_output=True, text=True,
                                     timeout=args.timeout)
                case["native_run"] = {"exit_code": run.returncode,
                                      "ok": run.returncode == 0,
                                      "stdout": run.stdout, "stderr": run.stderr}
            except subprocess.TimeoutExpired as error:
                case["native_run"] = {"exit_code": None, "ok": False, "timed_out": True,
                                      "stdout": text_output(error.stdout),
                                      "stderr": text_output(error.stderr)}
            except OSError as error:
                case["native_run"] = {"exit_code": None, "ok": False,
                                      "launch_error": str(error), "stdout": "", "stderr": ""}
            case["native_state"] = file_record(state)
            case["native_schedule"] = file_record(schedule)
            for flag, path in extra.items():
                case[flag.removeprefix("--").removesuffix("-out")] = file_record(path)
                if not path.is_file() or not path.stat().st_size:
                    case["errors"].append(f"{path.name} is missing or empty")
            if not case["native_run"]["ok"]:
                case["errors"].append("native replay failed")
            if not state.is_file() or not state.stat().st_size:
                case["errors"].append("native state trace is missing or empty")

            if state.is_file() and state.stat().st_size:
                compare_command = [sys.executable, "-B", str(Path(__file__).with_name("compare_native.py")),
                                   str(state), str(dmo), str(capture_root),
                                   "--reference-work", str(reference_work),
                                   "--output", str(comparison_path)]
                if args.allow_cosmetic:
                    compare_command.append("--allow-cosmetic")
                case["compare_command"] = compare_command
                try:
                    compared = subprocess.run(compare_command, capture_output=True, text=True,
                                              timeout=args.timeout, env={**os.environ,
                                                                         "PYTHONDONTWRITEBYTECODE": "1"})
                    comparison_result = {"exit_code": compared.returncode,
                                         "stdout": compared.stdout, "stderr": compared.stderr,
                                         "report": str(comparison_path)}
                except subprocess.TimeoutExpired as error:
                    comparison_result = {"exit_code": None, "timed_out": True,
                                         "stdout": text_output(error.stdout),
                                         "stderr": text_output(error.stderr),
                                         "report": str(comparison_path)}
                except OSError as error:
                    comparison_result = {"exit_code": None, "launch_error": str(error),
                                         "stdout": "", "stderr": "",
                                         "report": str(comparison_path)}
                if comparison_path.is_file():
                    try:
                        decoded = json.loads(comparison_path.read_text(encoding="utf-8"))
                        for key in ("status", "strict_status", "classification", "native_steps",
                                    "reference_steps", "paired_steps", "first_difference",
                                    "first_unexplained_difference", "first_cosmetic_difference",
                                    "decode_error", "observed_steps", "expected_steps"):
                            if key in decoded:
                                comparison_result[key] = decoded[key]
                        observed = decoded.get("observed_steps", {})
                        complete_comparison = (
                            decoded.get("decode_error") is None
                            and decoded.get("status") != "incomplete"
                            and observed.get("native") == observed.get("reference")
                            and observed.get("paired") == observed.get("native")
                        )
                        comparison_result["complete"] = bool(complete_comparison)
                        comparison_result["policy_pass"] = (
                            comparison_result.get("exit_code") == 0 and complete_comparison
                            and decoded.get("classification") in ("equal", "cosmetic_only")
                        )
                    except (OSError, ValueError) as error:
                        comparison_result["report_error"] = str(error)
                case["comparison"] = comparison_result
                if (comparison_result.get("exit_code") != 0
                        or not comparison_result.get("complete")
                        or not comparison_result.get("policy_pass")):
                    case["errors"].append("state comparison did not pass the selected policy")
            else:
                case["comparison"] = {"status": "incomplete", "exit_code": None,
                                       "error": "not run because native state trace is absent"}

            try:
                native_rows, reference_rows = read_schedule(schedule), read_schedule(dos_schedule)
                case["schedule"] = {"equal": native_rows == reference_rows,
                                    "native_frames": len(native_rows),
                                    "reference_frames": len(reference_rows),
                                    "native_final_cursor": native_rows[-1]["cursor"],
                                    "reference_final_cursor": reference_rows[-1]["cursor"]}
                if native_rows != reference_rows:
                    case["errors"].append("native and DOS parsed frame schedules differ")
            except Exception as error:
                case["schedule"] = {"equal": False, "error": f"{type(error).__name__}: {error}"}
                case["errors"].append("frame schedule missing, malformed, or divergent")

        except Exception as error:
            case["errors"].append(f"{type(error).__name__}: {error}")

        case["status"] = "failed" if case["errors"] else "complete"
        save_receipt()

    receipt["status"] = "failed" if any(case["status"] not in ("complete", "duplicate")
                                          for case in receipt["cases"]) else "complete"
    receipt["case_count"] = len(receipt["cases"])
    receipt["completed_case_count"] = sum(case["status"] == "complete" for case in receipt["cases"])
    receipt["duplicate_case_count"] = sum(case["status"] == "duplicate" for case in receipt["cases"])
    save_receipt()
    print(receipt_path)
    if receipt["status"] != "complete":
        raise SystemExit(1)


if __name__ == "__main__":
    main()
