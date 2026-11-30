"""Check canonical demo state, frame schedules and classic visibility."""
from __future__ import annotations

import argparse
from concurrent.futures import ThreadPoolExecutor, as_completed
import json
from pathlib import Path
import re
import shutil
import subprocess

from replay_schedule import read as read_schedule
from run_checkpoint import DEFAULT_ASSETS, DEFAULT_BASELINE_ROOT, baseline_receipts, overlaps, sha256
from test_render_effects import PROFILES, Recording, demo_args, option, run


VARIANTS = {
    "normal": (),
    "extra-1": ("--present-extra", "1"),
    "extra-3": ("--present-extra", "3"),
    "skip-2": ("--present-skip", "2"),
    "skip-5": ("--present-skip", "5"),
    "window-inset": ("--present-window", "32,16,287,167"),
    "window-wide": ("--present-window", "4,36,311,183"),
    "visibility": ("--verify-visibility",),
}
PROOF = re.compile(r"^Visibility proof: frames=(\d+) views=(\d+)$", re.MULTILINE)


def corpus(baseline: Path, label: str = "effects") -> list[Recording]:
    shipped, additional = baseline_receipts(baseline, label, "debug")
    recordings = []
    for case in json.loads(shipped.read_text(encoding="utf-8"))["demos"]:
        command = case["command"]
        demo = option(command, "--demo")
        if sha256(demo) != case["sha256"]:
            raise ValueError(f"{demo}: shipped DMO hash differs from effects")
        recordings.append(Recording(demo.stem, demo, "--debug" in command,
                                    option(command, "--schedule-out")))
    shipped_count = len(recordings)
    for case in json.loads(additional.read_text(encoding="utf-8"))["cases"]:
        if case["status"] == "duplicate":
            continue
        command = case["native_command"]
        overlay = []
        for asset in [case["setup"], *case["aliases"]]:
            path = Path(asset["path"])
            if sha256(path) != asset["sha256"]:
                raise ValueError(f"{path}: overlay hash differs from effects")
            overlay.append(path)
        recordings.append(Recording(case["capture_id"], option(command, "--demo"),
                                    "--debug" in command, option(command, "--schedule-out"),
                                    tuple(overlay)))
    if shipped_count != 8 or len(recordings) != 83 or len({r.name for r in recordings}) != 83:
        raise ValueError("expected eight shipped and 75 unique additional recordings")
    return recordings


def verify_recording(exe, assets, target, recording, timeout, variants=VARIANTS):
    expected_schedule = read_schedule(recording.schedule)
    normal_trace = target / "normal" / "state.ldc"
    result = {}
    for name, flags in variants.items():
        directory = target / name
        userdir = directory / "user"
        try:
            userdir.mkdir(parents=True)
            for source in recording.overlay:
                shutil.copyfile(source, userdir / source.name)
            trace = directory / "state.ldc"
            schedule = directory / "schedule.tsv"
            output = run(exe, assets, userdir, [
                *demo_args(recording), "--canonical-out", trace, "--schedule-out", schedule,
                *flags,
            ], timeout)
            (directory / "run.log").write_text(output, encoding="utf-8")
            with trace.open("rb") as stream:
                if stream.read(8) != b"LDC0001\0":
                    raise ValueError("invalid LDC0001 trace header")
            digest = sha256(trace)
            if name != "normal" and digest != result["normal"].get("sha256"):
                raise ValueError("LDC0001 trace differs from the normal run")
            if read_schedule(schedule) != expected_schedule:
                raise ValueError("frame/clock schedule differs from effects")
            outcome = {"sha256": digest, "frames": len(expected_schedule)}
            if name == "visibility":
                proof = PROOF.search(output)
                if not proof:
                    raise ValueError("missing visibility proof")
                frames, views = map(int, proof.groups())
                if frames != len(expected_schedule) or not views:
                    raise ValueError(f"incomplete visibility proof ({frames} frames, {views} views)")
                outcome["views"] = views
            result[name] = outcome
            if name != "normal":
                trace.unlink()
        except (ValueError, OSError, subprocess.TimeoutExpired) as error:
            result[name] = {"error": str(error)}
            if name == "normal":
                break
    if all("error" not in case for case in result.values()):
        normal_trace.unlink()
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for profile in PROFILES:
        parser.add_argument(f"--{profile}-exe", type=Path)
    parser.add_argument("--assets", type=Path, default=DEFAULT_ASSETS)
    parser.add_argument("--baseline-root", type=Path, default=DEFAULT_BASELINE_ROOT)
    parser.add_argument("--baseline-label", default="effects")
    parser.add_argument("--resolution", action="append", default=[], metavar="WxH",
                        help="compare each listed target with classic on every recording")
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--jobs", type=int, default=8)
    parser.add_argument("--timeout", type=int, default=120)
    args = parser.parse_args()
    output, assets, baseline = args.output.resolve(), args.assets.resolve(), args.baseline_root.resolve()
    if args.jobs < 1 or args.timeout < 1:
        parser.error("--jobs and --timeout must be positive")
    if overlaps(output, baseline) or overlaps(output, assets):
        parser.error("--output must be separate from the baseline and assets")
    if output.exists() and any(output.iterdir()):
        parser.error("--output must be fresh or empty")

    products = {}
    for profile in PROFILES:
        executable = getattr(args, profile.replace("-", "_") + "_exe")
        if executable:
            products[profile] = executable.resolve()
    if not products or (not args.resolution and len(products) != len(PROFILES)):
        parser.error("supply all four executable profiles for the classic suite or at least one for resolutions")
    if any(not re.fullmatch(r"[0-9]+[xX][0-9]+", size) for size in args.resolution):
        parser.error("--resolution must be WxH")
    variants = {"normal": (), **{size: ("--resolution", size) for size in args.resolution}}
    if not args.resolution:
        variants = VARIANTS
    recordings = corpus(baseline, args.baseline_label)
    results = {p: {"exe": str(exe), "sha256": sha256(exe), "recordings": {}}
               for p, exe in products.items()}
    with ThreadPoolExecutor(max_workers=args.jobs) as pool:
        jobs = {pool.submit(verify_recording, products[p], assets, output / p / r.name,
                            r, args.timeout, variants): (p, r.name)
                for p in products for r in recordings}
        for completed in as_completed(jobs):
            profile, name = jobs[completed]
            variants = completed.result()
            results[profile]["recordings"][name] = variants
            for variant, case in variants.items():
                if "error" in case:
                    print(f"{profile} {name} {variant}: {case['error']}", flush=True)

    failed = False
    for profile, result in results.items():
        cases = result["recordings"].values()
        result["passed"] = sum(len(case) == len(variants) and
                               all("error" not in v for v in case.values()) for case in cases)
        result["frames"] = sum(case.get("visibility", {}).get("frames", 0) for case in cases)
        result["views"] = sum(case.get("visibility", {}).get("views", 0) for case in cases)
        failed |= result["passed"] != len(recordings)
        for name, case in result["recordings"].items():
            reference = results[next(iter(products))]["recordings"][name]["normal"].get("sha256")
            if case["normal"].get("sha256") != reference:
                print(f"{profile} {name}: canonical trace differs from x86 debug", flush=True)
                failed = True
        print(f"{profile}: {result['passed']}/{len(recordings)}, "
              f"{result['frames']} proof frames, {result['views']} 3D views", flush=True)
    receipt = {"status": "failed" if failed else "complete", "profiles": results}
    (output / "summary.json").write_text(json.dumps(receipt, indent=2) + "\n", encoding="utf-8")
    return int(failed)


if __name__ == "__main__":
    raise SystemExit(main())
