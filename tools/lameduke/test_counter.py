"""Check real shared WIN/SDL2 counters through the common make graph."""
from __future__ import annotations
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import tempfile

import native_build

ROOT = native_build.ROOT


def sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cc", default="C:/msys64/mingw32/bin/gcc.exe")
    parser.add_argument("--release", action="store_true")
    args = parser.parse_args()
    os.environ["PATH"] = str(Path(args.cc).resolve().parent) + os.pathsep + os.environ.get("PATH", "")
    parent = ROOT / "obj" / "lameduke" / "shared-counter"
    parent.mkdir(parents=True, exist_ok=True)
    output = Path(tempfile.mkdtemp(prefix="check-", dir=parent))
    source = ROOT / "source/build/tests/timer_counter.cpp"
    receipt = {"source_sha256": sha256(source), "status": "running", "cases": []}
    try:
        for backend in ("WIN", "SDL"):
            plan = native_build.build(args.cc, args.release, 8, "lameduke-reference-host",
                                      {"RENDERTYPE": backend})
            component = plan["components"]["counter"]
            exe = output / (backend.lower() + ".exe")
            command = [*component["compile_cxx"], str(source),
                       *(str(p) for p in native_build.objects(plan, ("counter",))),
                       "-o", str(exe), *native_build.link_flags(plan)]
            subprocess.run(command, cwd=ROOT, check=True)
            result = subprocess.run([str(exe)], cwd=ROOT, capture_output=True, text=True, timeout=15)
            case = {"backend": backend, "configuration": plan, "command": command,
                    "executable_sha256": sha256(exe), "exit_code": result.returncode,
                    "counter_object_sha256": sha256(ROOT / component["objects"][0]),
                    "counter_source_sha256": sha256(ROOT / component["sources"][0]),
                    "counter_header_sha256": sha256(ROOT / "source/build/include/timer_counter.h"),
                    "stdout": result.stdout, "stderr": result.stderr}
            receipt["cases"].append(case)
            if result.returncode:
                raise RuntimeError(backend + " counter check failed: " + result.stderr)
            clock_source = ROOT / "source/build/tests/timer_clock.cpp"
            clock_exe = output / (backend.lower() + "-clock.exe")
            clock_command = [*component["compile_cxx"], str(clock_source),
                             "source/build/src/timer.cpp", "source/build/src/enet.cpp",
                             *(str(p) for p in native_build.objects(plan, ("host", "startup", "counter"))),
                             "-o", str(clock_exe), *native_build.link_flags(plan)]
            subprocess.run(clock_command, cwd=ROOT, check=True)
            clock_result = subprocess.run([str(clock_exe)], cwd=ROOT, capture_output=True, text=True, timeout=15)
            case["modern_clock"] = {"command": clock_command, "executable_sha256": sha256(clock_exe),
                                    "source_sha256": sha256(clock_source),
                                    "timer_source_sha256": sha256(ROOT / "source/build/src/timer.cpp"),
                                    "enet_source_sha256": sha256(ROOT / "source/build/src/enet.cpp"),
                                    "timer_header_sha256": sha256(ROOT / "source/build/include/timer.h"),
                                    "exit_code": clock_result.returncode,
                                    "stdout": clock_result.stdout, "stderr": clock_result.stderr}
            if clock_result.returncode:
                raise RuntimeError(backend + " modern clock check failed: " + clock_result.stderr)
        receipt["status"] = "passed"
    except Exception as error:
        receipt["status"] = "failed"
        receipt["error"] = str(error)
        raise
    finally:
        # Leave the regular product's declared profile selected, without
        # publishing or rebuilding the game during a service-only test.
        native_build.build(args.cc, args.release, 8, "lameduke-reference-counter")
        (output / "receipt.json").write_text(json.dumps(receipt, indent=2) + "\n", encoding="utf-8")
        print(output / "receipt.json", flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
