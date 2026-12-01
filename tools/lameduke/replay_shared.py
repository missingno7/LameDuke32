"""Compare shared Build LameDuke replays with the reconstructed test oracle."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import filecmp
from hashlib import sha256
import json
import locale
import os
from pathlib import Path, PurePosixPath
import shutil
import subprocess
import sys

from compare_canonical import compare, load_fields
from compare_presentation import MODES, compare as compare_presentation, compare_interpolated


SHIPPED_DEMOS = tuple(f"MYDEMO_{number}" for number in range(8))


def add_recording_options(parser):
    parser.add_argument("--all", action="store_true",
                        help="replay all eight shipped demos and 75 unique additional recordings")
    parser.add_argument("--demo", action="append", type=int, choices=range(8))
    parser.add_argument("--capture-list", type=Path,
                        help="text file listing the additional recording IDs, one per line")
    parser.add_argument("--capture-root", type=Path, help="root of the original capture replay tree")
    parser.add_argument("--capture", action="append", help="select IDs from the additional receipt")
    parser.add_argument("--recording", type=Path, help="replay a standalone DMO without a capture overlay")


def recording_cases(parser, args, assets, capture_root):
    if args.recording:
        if args.all or args.demo or args.capture_list or args.capture:
            parser.error("--recording cannot be combined with demo or capture selection")
        recording = args.recording.resolve()
        if not recording.is_file():
            parser.error(f"recording does not exist: {recording}")
        return [(recording.stem, recording, (), False)]
    if args.all and (args.demo or args.capture or args.capture_list):
        parser.error("--all cannot be combined with demo or capture selection")
    if args.capture and not args.capture_list:
        parser.error("--capture requires --capture-list")
    if args.capture_list and (not args.capture_root or args.demo):
        parser.error("--capture-list requires --capture-root and selects only additional recordings")
    cases = []
    if args.all or not args.capture_list:
        for number in args.demo or range(len(SHIPPED_DEMOS)):
            name = SHIPPED_DEMOS[number]
            cases.append((name, assets / f"{name}.DMO", (), False))
    if args.all or args.capture_list:
        if args.all:
            # The original capture tree also contains the eight shipped demos
            # and certsample, a duplicate of certN2.route.
            excluded = {"certsample", *(f"cert{i}" for i in range(len(SHIPPED_DEMOS)))}
            names = sorted((path.name for path in capture_root.glob("cert*")
                            if path.is_dir() and path.name not in excluded), key=str.casefold)
            if len(names) != 75 or "certN2.route" not in names:
                parser.error(f"expected 75 unique additional recordings in {capture_root}, found {len(names)}")
        else:
            names = args.capture_list.read_text(encoding="utf-8-sig").splitlines()
        if len({name.casefold() for name in names}) != len(names):
            parser.error("capture IDs must be unique")
        if args.capture and set(args.capture) - set(names):
            parser.error("unknown capture ID")
        for name in names:
            if args.capture and name not in args.capture:
                continue
            if not name or Path(name).name != name or name in (".", ".."):
                parser.error(f"invalid capture ID {name!r}")
            original = capture_root / name / "o"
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
    if not cases:
        parser.error("no recordings selected")
    return cases


def replay_command(exe, assets, user, case, *, path_arg=str):
    _, demo, aliases, debug = case
    user.mkdir(parents=True, exist_ok=True)
    for alias in aliases:
        shutil.copyfile(demo.parent / alias, user / alias)
    command = [str(exe.resolve() if isinstance(exe, Path) else exe), "--headless",
               "--data", path_arg(assets), "--demo", path_arg(user / demo.name if aliases else demo),
               "--userdir", path_arg(user)]
    if debug:
        command.append("--debug")
    return command


def wsl_drive_mounts(wsl, paths):
    mounts = {}
    for drive in sorted({path.anchor for path in paths}):
        if not drive or drive.startswith("\\\\"):
            raise ValueError(f"expected a WSL-mounted Windows drive, got {drive!r}")
        result = subprocess.run([*wsl, "wslpath", "-u", Path(drive).as_posix()],
                                capture_output=True, timeout=30,
                                env={**os.environ, "WSL_UTF8": "1"})
        if result.returncode:
            message = (result.stderr or result.stdout).decode(locale.getpreferredencoding(False),
                                                            errors="replace").strip()
            raise ValueError(f"wslpath failed for {drive}: {message}")
        mount = PurePosixPath(result.stdout.decode("utf-8").strip())
        if not mount.is_absolute():
            raise ValueError(f"wslpath returned an invalid mount for {drive}: {mount}")
        mounts[drive] = mount
    return mounts


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", type=Path, default=Path("lameduke32.exe"))
    parser.add_argument("--oracle", type=Path)
    parser.add_argument("--wsl-port", type=PurePosixPath,
                        help="absolute Linux port path for an exact comparison with a Windows --oracle")
    parser.add_argument("--wsl-distro", default="Ubuntu", help="distribution for --wsl-port")
    parser.add_argument("--assets", type=Path, required=True)
    parser.add_argument("--reference-work", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    add_recording_options(parser)
    parser.add_argument("--no-debug", action="store_true",
                        help="force debug off for a standalone recording in both builds")
    parser.add_argument("--jobs", type=int, default=3)
    parser.add_argument("--discard-traces", action="store_true")
    parser.add_argument("--presentation", action="store_true",
                        help="compare LDP0003 draw records using instrumented executables")
    parser.add_argument("--mode", choices=MODES, default="classic", help="renderer for --presentation")
    parser.add_argument("--interpolated", action="store_true",
                        help="compare a half-tic sample against the port's two interpolation endpoints")
    parser.add_argument("--frame", action="append", type=int, default=[],
                        help="compare selected logical frames in --interpolated mode")
    parser.add_argument("--reuse-oracle", action="store_true",
                        help="reuse successful oracle output from an earlier run with identical inputs")
    args = parser.parse_args()
    assets = args.assets.resolve()
    reference_work = args.reference_work.resolve()
    out = args.output.resolve()
    if args.jobs < 1:
        parser.error("--jobs must be positive")
    if args.mode == "polymost" and not args.presentation:
        parser.error("--mode polymost requires --presentation")
    if args.interpolated and not args.presentation:
        parser.error("--interpolated requires --presentation")
    if args.frame and not args.interpolated:
        parser.error("--frame requires --interpolated")
    if args.no_debug and not args.recording:
        parser.error("--no-debug requires --recording")
    if not args.interpolated and args.oracle is None:
        parser.error("--oracle is required for baseline comparison")
    if args.wsl_port and (os.name != "nt" or not args.wsl_port.is_absolute()):
        parser.error("--wsl-port requires Windows Python and an absolute Linux executable path")
    if args.wsl_port and (args.interpolated or args.mode != "classic"):
        parser.error("--wsl-port supports exact canonical and Classic presentation comparisons")
    capture_root = (args.capture_root or reference_work / "replay").resolve()
    if any(out.is_relative_to(path) or path.is_relative_to(out)
           for path in (assets, reference_work, capture_root)):
        parser.error("--output must be separate from assets and reference work")
    fields = None if args.presentation else load_fields(reference_work)
    cases = recording_cases(parser, args, assets, capture_root)

    if args.wsl_port:
        # WSL_AUTOMOUNT paths can be configured per distro. Translate the drives
        # once, and share the Windows-staged overlays and output across both runs.
        wsl = ["wsl.exe", "-d", args.wsl_distro, "--exec"]
        try:
            mounts = wsl_drive_mounts(wsl, [assets, out, *(case[1] for case in cases)])
            subprocess.run([*wsl, "test", "-x", str(args.wsl_port)], timeout=30, check=True)
        except (OSError, ValueError, subprocess.SubprocessError) as error:
            parser.error(f"cannot run Linux port in {args.wsl_distro}: {error}")

        def linux_path(path):
            return str(mounts[path.anchor].joinpath(*path.parts[1:]))

    def run(case):
        name, demo, _, _ = case
        root = out / name
        root.mkdir(parents=True, exist_ok=True)
        extension = "ldp" if args.presentation else "ldc"
        runs = (("port", args.port, 32768), ("start", args.port, 0), ("end", args.port, 65536)) \
            if args.interpolated else (("port", args.port, None), ("oracle", args.oracle, None))
        traces = [root / f"{side}.{extension}" for side, _, _ in runs]
        schedules = [root / f"{side}.tsv" for side, _, _ in runs]
        report = {"status": "incomplete"}
        try:
            for (side, exe, ratio), trace, schedule in zip(runs, traces, schedules):
                marker = root / "oracle.ok"
                if side == "oracle" and args.reuse_oracle and all(
                    path.is_file() for path in (marker, trace, schedule)
                ):
                    continue
                if side == "oracle":
                    marker.unlink(missing_ok=True)
                for path in (trace, schedule):
                    path.unlink(missing_ok=True)
                user = root / f"{side}-user"
                linux = bool(args.wsl_port and side == "port")
                if linux:
                    port = replay_command(args.wsl_port, assets, user, case, path_arg=linux_path)
                    command = [*wsl, "timeout", "--kill-after=5s", "180s", *port]
                    trace_arg, schedule_arg = linux_path(trace), linux_path(schedule)
                else:
                    command = replay_command(exe, assets, user, case)
                    trace_arg, schedule_arg = str(trace), str(schedule)
                if args.no_debug:
                    # The older reference accepts the debug setting in its legacy profile.
                    profile = bytearray((assets / "USERDEFS.TMP").read_bytes())
                    profile[5:7] = b"\0\0"
                    (user / "userdefs.tmp").write_bytes(profile)
                command.extend(("--presentation-out" if args.presentation else "--canonical-out",
                                trace_arg, "--schedule-out", schedule_arg))
                if ratio is not None:
                    command.extend(("--smoothratio", str(ratio)))
                if side != "oracle" and args.mode == "polymost":
                    command.append("--polymost")
                with (root / f"{side}.log").open("wb") as log:
                    subprocess.run(command, stdout=log, stderr=subprocess.STDOUT,
                                   timeout=195 if linux else 180, check=True)
                if side == "oracle":
                    marker.touch()
            if args.interpolated:
                report = compare_interpolated(*traces, selected_frames=args.frame)
            elif args.presentation:
                report = compare_presentation(*traces, diagnostics=True, mode=args.mode)
            else:
                report = compare(*traces, demo, *schedules, fields)
            if args.wsl_port:
                report["trace_bytes_equal"] = filecmp.cmp(*traces, shallow=False)
                if report["status"] == "equal" and not report["trace_bytes_equal"]:
                    report["status"] = "divergent"
                    report["error"] = "trace bytes differ"
            expected_schedule = schedules[0].read_bytes()
            report["schedule_bytes_equal"] = all(path.read_bytes() == expected_schedule for path in schedules[1:])
            if report["status"] == "equal" and not report["schedule_bytes_equal"]:
                report["status"] = "divergent"
                report["error"] = "schedule bytes differ"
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
