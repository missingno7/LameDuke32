"""Compare shared Build LameDuke replays with the standalone oracle."""
import argparse
from concurrent.futures import ThreadPoolExecutor
from hashlib import sha256
import json
from pathlib import Path
import shutil
import subprocess
import sys

from compare_canonical import compare, load_fields


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", type=Path, default=Path("lameduke-spike.exe"))
    parser.add_argument("--oracle", type=Path, required=True)
    parser.add_argument("--assets", type=Path, required=True)
    parser.add_argument("--reference-work", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--demo", action="append", type=int, choices=range(8))
    parser.add_argument("--capture-list", type=Path,
                        help="text file listing the additional recording IDs, one per line")
    parser.add_argument("--capture-root", type=Path, help="root of the original capture replay tree")
    parser.add_argument("--capture", action="append", help="select IDs from the additional receipt")
    parser.add_argument("--jobs", type=int, default=3)
    parser.add_argument("--discard-traces", action="store_true")
    parser.add_argument("--reuse-oracle", action="store_true",
                        help="reuse successful oracle output from an earlier run with identical inputs")
    args = parser.parse_args()
    assets = args.assets.resolve()
    fields = load_fields(args.reference_work.resolve())
    out = args.output.resolve()
    cases = []
    if args.capture_list:
        if not args.capture_root or args.demo:
            parser.error("additional replay requires --capture-root")
        names = args.capture_list.read_text(encoding="utf-8-sig").splitlines()
        if args.capture and set(args.capture) - set(names):
            parser.error("unknown capture ID")
        for name in names:
            if args.capture and name not in args.capture:
                continue
            if not name or Path(name).name != name or name in (".", ".."):
                parser.error(f"invalid capture ID {name!r}")
            original = args.capture_root.resolve() / name / "o"
            inputs = json.loads((original / "inputs.json").read_text(encoding="utf-8"))
            alias, = (alias for alias in inputs["aliases"] if alias.upper().endswith(".DMO"))
            overlay = original / "overlay"
            staged = (*inputs["aliases"], "SETUP.DAT")
            for filename in staged:
                if Path(filename).name != filename or filename in (".", ".."):
                    parser.error(f"invalid overlay name {filename!r}")
                if sha256((overlay / filename).read_bytes()).hexdigest() != inputs["overlay_files"][filename]:
                    parser.error(f"overlay hash mismatch for {name}/{filename}")
            switches = inputs["args"].lower().split()
            if set(switches) - {"/d"}:
                parser.error(f"unsupported startup switches for {name}: {switches}")
            cases.append((name, overlay / alias, staged, "/d" in switches))
    else:
        for number in args.demo or range(8):
            name = f"MYDEMO_{number}"
            cases.append((name, assets / f"{name}.DMO", (), False))

    def run(case):
        name, demo, aliases, debug = case
        root = out / name
        root.mkdir(parents=True, exist_ok=True)
        traces = [root / f"{side}.ldc" for side in ("port", "oracle")]
        schedules = [root / f"{side}.tsv" for side in ("port", "oracle")]
        report = {"status": "incomplete"}
        try:
            for side, exe, trace, schedule in zip(("port", "oracle"),
                                                  (args.port, args.oracle), traces, schedules):
                marker = root / "oracle.ok"
                if side == "oracle" and args.reuse_oracle and all(
                    path.is_file() for path in (marker, trace, schedule)
                ):
                    continue
                if side == "oracle":
                    marker.unlink(missing_ok=True)
                user = root / f"{side}-user"
                user.mkdir(exist_ok=True)
                for alias in aliases:
                    shutil.copyfile(demo.parent / alias, user / alias)
                for path in (trace, schedule):
                    path.unlink(missing_ok=True)
                command = [str(exe.resolve()), "--headless", "--data", str(assets),
                           "--demo", str(user / demo.name if aliases else demo),
                           "--userdir", str(user), "--canonical-out", str(trace),
                           "--schedule-out", str(schedule)]
                if debug:
                    command.append("--debug")
                with (root / f"{side}.log").open("wb") as log:
                    subprocess.run(command, stdout=log, stderr=subprocess.STDOUT,
                                   timeout=180, check=True)
                if side == "oracle":
                    marker.touch()
            report = compare(*traces, demo, *schedules, fields)
            report["schedule_bytes_equal"] = schedules[0].read_bytes() == schedules[1].read_bytes()
        except (OSError, ValueError, subprocess.SubprocessError) as error:
            report["error"] = str(error)
        finally:
            if args.discard_traces:
                for trace in traces:
                    trace.unlink(missing_ok=True)
        (root / "compare.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
        print(name, report["status"], report.get("first_difference") or report.get("error") or "",
              flush=True)
        return name, report

    with ThreadPoolExecutor(max_workers=args.jobs) as pool:
        results = dict(pool.map(run, cases))
    (out / "results.json").write_text(json.dumps(results, indent=2) + "\n", encoding="utf-8")
    return int(any(report["status"] != "equal" for report in results.values()))


if __name__ == "__main__":
    sys.exit(main())
