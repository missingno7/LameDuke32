"""Verify render effect replay, raster purity and classic framebuffer equality."""
from __future__ import annotations

import argparse
from concurrent.futures import ThreadPoolExecutor
from dataclasses import dataclass
import json
from pathlib import Path
import re
import shutil
import subprocess

from replay_schedule import read as read_schedule
from run_checkpoint import DEFAULT_ASSETS, baseline_receipts, overlaps, sha256
from run_map_sweep import MAPS


PROOF = re.compile(
    r"^Render effects proof: frames=(\d+) replay=(\d+) purity_passes=(\d+) "
    r"events=(\d+) rng_calls=(\d+) sprite_visits=(\d+) sound_requests=(\d+)$",
    re.MULTILINE,
)
COUNTS = ("frames", "replay", "purity_passes", "events", "rng_calls",
          "sprite_visits", "sound_requests")
PROFILES = ("debug", "release", "x64-debug", "x64-release")


@dataclass(frozen=True)
class Recording:
    name: str
    demo: Path
    debug: bool
    schedule: Path
    overlay: tuple[Path, ...] = ()


def option(command, flag):
    return Path(command[command.index(flag) + 1])


def corpus(baseline, label="portable"):
    shipped_receipt, additional_receipt = baseline_receipts(baseline, label, "debug")
    shipped = json.loads(shipped_receipt.read_text(encoding="utf-8"))
    additional = json.loads(additional_receipt.read_text(encoding="utf-8"))
    recordings = []
    for case in shipped["demos"]:
        command = case["command"]
        demo = option(command, "--demo")
        if sha256(demo) != case["sha256"]:
            raise ValueError(f"{demo}: shipped DMO hash differs")
        recordings.append(Recording(demo.stem, demo, "--debug" in command,
                                    option(command, "--schedule-out")))
    shipped_count = len(recordings)
    for case in additional["cases"]:
        if case["status"] == "duplicate":
            continue
        command = case["native_command"]
        sources = []
        for original in [case["setup"], *case["aliases"]]:
            source = Path(original["path"])
            if sha256(source) != original["sha256"]:
                raise ValueError(f"{source}: recorded overlay hash differs")
            sources.append(source)
        recordings.append(Recording(case["capture_id"], option(command, "--demo"),
                                    "--debug" in command, option(command, "--schedule-out"),
                                    tuple(sources)))
    if shipped_count != 8 or len(recordings) != 83 or len({r.name for r in recordings}) != 83:
        raise ValueError("expected eight shipped and 75 unique additional recordings")
    return recordings


def run(exe, assets, userdir, arguments, timeout):
    userdir.mkdir(parents=True, exist_ok=True)
    command = [str(exe), "--headless", "--data", str(assets), "--userdir", str(userdir),
               *map(str, arguments)]
    completed = subprocess.run(command, capture_output=True, text=True, timeout=timeout)
    if completed.returncode:
        raise ValueError(f"exit {completed.returncode}\n{completed.stdout}{completed.stderr}")
    return completed.stdout


def demo_args(recording):
    return ["--demo", recording.demo, *(["--debug"] if recording.debug else [])]


def verify_recording(exe, assets, target, recording, timeout):
    userdir = target / "user"
    userdir.mkdir(parents=True)
    for path in recording.overlay:
        shutil.copyfile(path, userdir / path.name)
    schedule = target / "schedule.tsv"
    output = run(exe, assets, userdir,
                 [*demo_args(recording), "--schedule-out", schedule,
                  "--verify-render-replay", "--verify-render-purity"], timeout)
    (target / "replay.log").write_text(output, encoding="utf-8")
    match = PROOF.search(output)
    if not match:
        raise ValueError("missing render effect counts")
    counts = dict(zip(COUNTS, map(int, match.groups())))
    actual = read_schedule(schedule)
    if actual != read_schedule(recording.schedule):
        raise ValueError("frame/clock schedule differs from portable")
    frames = len(actual)
    if not frames or (counts["frames"], counts["replay"], counts["purity_passes"]) != (
            frames, frames, 2 * frames):
        raise ValueError(f"incomplete proofs for {frames} frames: {counts}")
    return counts


def verify_framebuffer(exe, portable, assets, target, arguments, timeout, candidate_args=()):
    screenshots = []
    for name, product, extra in (("portable", portable, ()), ("effects", exe, candidate_args)):
        screenshot = target / f"{name}.ppm"
        run(product, assets, target / name, [*arguments, *extra, "--screenshot", screenshot], timeout)
        screenshots.append(screenshot.read_bytes())
    if screenshots[0] != screenshots[1]:
        raise ValueError("classic framebuffer differs from portable")
    return {"bytes": len(screenshots[0]), "sha256": sha256(target / "effects.ppm")}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for profile in PROFILES:
        parser.add_argument(f"--{profile}-exe", type=Path, required=True)
    parser.add_argument("--assets", type=Path, default=DEFAULT_ASSETS)
    parser.add_argument("--baseline-root", type=Path, required=True,
                        help="portable executables and capture receipts in checkpoint layout")
    parser.add_argument("--original-water", action="store_true",
                        help="run the candidate with --original-water (exact original tile-572 compositor)")
    parser.add_argument("--baseline-label", default="portable",
                        help="label of the preceding archived executables and receipts")
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--jobs", type=int, default=4)
    parser.add_argument("--timeout", type=int, default=120)
    parser.add_argument("--framebuffers-only", action="store_true",
                        help="compare 29 initial map and eight demo ending frames per profile")
    args = parser.parse_args()
    output, assets, baseline = args.output.resolve(), args.assets.resolve(), args.baseline_root.resolve()
    if args.jobs < 1 or args.timeout < 1:
        parser.error("--jobs and --timeout must be positive")
    if overlaps(output, baseline) or overlaps(output, assets):
        parser.error("--output must be separate from the baseline and assets")
    if output.exists() and any(output.iterdir()):
        parser.error("--output must be fresh or empty")

    recordings = corpus(baseline, args.baseline_label)
    products = {profile: getattr(args, profile.replace("-", "_") + "_exe").resolve()
                for profile in PROFILES}
    if args.framebuffers_only:
        cases = {name: ["--load-map", assets / f"{name}.MAP", "--validate-map"] for name in MAPS}
        cases.update((r.name, demo_args(r)) for r in recordings[:8])
    else:
        cases = {recording.name: recording for recording in recordings}

    def verify(job):
        profile, name = job
        target = output / profile / name
        try:
            if args.framebuffers_only:
                portable = baseline / f"lameduke32-{args.baseline_label}-{profile}.exe"
                outcome = verify_framebuffer(products[profile], portable, assets, target,
                                             cases[name], args.timeout,
                                             ("--original-water",) if args.original_water else ())
            else:
                outcome = verify_recording(products[profile], assets, target, cases[name], args.timeout)
        except (ValueError, OSError, subprocess.TimeoutExpired) as error:
            return profile, name, {"error": str(error)}
        return profile, name, outcome

    results = {profile: {"executable": str(exe), "sha256": sha256(exe), "cases": {}}
               for profile, exe in products.items()}
    with ThreadPoolExecutor(max_workers=args.jobs) as pool:
        jobs = ((profile, name) for profile in PROFILES for name in cases)
        for profile, name, outcome in pool.map(verify, jobs):
            results[profile]["cases"][name] = outcome
            if "error" in outcome:
                print(f"{profile} {name}: {outcome['error']}", flush=True)

    failed = False
    for profile, result in results.items():
        items = result["cases"]
        result["passed"] = sum("error" not in outcome for outcome in items.values())
        failed |= result["passed"] != len(cases)
        print(f"{profile}: {result['passed']}/{len(cases)}", flush=True)
        if not args.framebuffers_only:
            result["counts"] = {key: sum(case.get(key, 0) for case in items.values()) for key in COUNTS}
            print(result["counts"], flush=True)
            if profile != "debug" and items != results["debug"]["cases"]:
                print(f"{profile}: proof results differ from x86 debug", flush=True)
                failed = True
    output.mkdir(parents=True, exist_ok=True)
    receipt = {"status": "failed" if failed else "complete", "profiles": results}
    (output / "summary.json").write_text(json.dumps(receipt, indent=2) + "\n", encoding="utf-8")
    return int(failed)


if __name__ == "__main__":
    raise SystemExit(main())
