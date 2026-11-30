"""Invoke the reference make build and consume its component/configuration plan."""
from __future__ import annotations

import json
import os
from pathlib import Path
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[2]


def build(compiler: str, release: bool, jobs: int, target: str = "lameduke-reference",
          make_options: dict[str, str] | None = None) -> dict:
    cc = Path(compiler).resolve()
    cxx = cc.with_name("g++.exe" if os.name == "nt" else "g++")
    # Make runs on the host; it need not have the target compiler's bitness.
    configured = os.environ.get("LAMEDUKE_MAKE")
    make = Path(configured) if configured else (
        Path(os.sys.executable).with_name("mingw32-make.exe") if os.name == "nt" else None)
    if make is None or not make.is_file():
        found = shutil.which("mingw32-make" if os.name == "nt" else "make")
        if not found:
            raise RuntimeError("GNU make not found")
        make = Path(found)
    command = [str(make), "-j" + str(max(1, jobs)), target,
               "CC=" + cc.as_posix(), "CXX=" + cxx.as_posix(),
               "PYTHON=" + Path(os.sys.executable).as_posix(),
               "RELEASE=" + str(int(release))]
    if os.name == "nt":
        # Use the existing Common.mak native-cmd recipes. They do not require
        # an MSYS POSIX process or its shared-memory namespace.
        command += ["SHELL=cmd.exe", "HAVE_SH=0"]
    command += [name + "=" + value for name, value in (make_options or {}).items()]
    environment = os.environ.copy()
    environment["PATH"] = str(cc.parent) + os.pathsep + environment.get("PATH", "")
    subprocess.run(command, cwd=ROOT, env=environment, check=True)
    if target == "cleanlameduke-reference":
        return {}
    machine = subprocess.check_output([str(cc), "-dumpmachine"], text=True, env=environment).strip()
    bits = 64 if machine.startswith("x86_64") else 32
    build_root = ROOT / "obj" / "lameduke" / "reference" / f"native{bits}" / ("release" if release else "debug")
    return json.loads((build_root / "configuration.json").read_text(encoding="utf-8"))


def objects(plan: dict, names: tuple[str, ...] | None = None) -> list[Path]:
    components = plan["components"]
    return [ROOT / item for name in (names or tuple(components))
            for item in components[name]["objects"]]


def link_flags(plan: dict) -> list[str]:
    command = plan["link_command"][1:]
    output = command.index("-o")
    command = command[:output] + command[output + 2:]
    products = {p.relative_to(ROOT).as_posix() for p in objects(plan)}
    return [argument for argument in command if argument not in products]
