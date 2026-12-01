"""Record the common make graph; never compile or choose product sources here."""
from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import shlex
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[2]
BUILD_TOOLS = [ROOT / name for name in (
    "GNUmakefile", "Common.mak", "tools/lameduke/oracle/Makefile",
    "tools/lameduke/build_metadata.py")]


def sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def write_json(path: Path, record: dict) -> None:
    text = json.dumps(record, indent=2, sort_keys=True) + "\n"
    if path.exists() and path.read_text(encoding="utf-8") == text:
        return
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = path.with_suffix(path.suffix + ".tmp")
    temporary.write_text(text, encoding="utf-8")
    temporary.replace(path)


def configuration() -> dict:
    components = {}
    for name in os.environ["LD_BUILD_COMPONENTS"].split():
        prefix = "LD_COMPONENT_" + name
        sources = shlex.split(os.environ[prefix + "_SOURCES"])
        objects = shlex.split(os.environ[prefix + "_OBJECTS"])
        if len(sources) != len(objects):
            raise ValueError("source/object membership differs for " + name)
        components[name] = {
            "sources": sources, "objects": objects,
            "compile_c": shlex.split(os.environ[prefix + "_COMPILE_C"]),
            "compile_cxx": shlex.split(os.environ[prefix + "_COMPILE_CXX"]),
        }
    compilers = {}
    for key in ("CC", "CXX"):
        command = shlex.split(os.environ["LD_BUILD_" + key])
        compilers[key] = {
            "command": command,
            "version": subprocess.check_output(command + ["--version"], text=True).splitlines()[0],
            "machine": subprocess.check_output(command + ["-dumpmachine"], text=True).strip(),
        }
    return {"format": "LameDuke32 common make configuration v2",
            "components": components, "compilers": compilers,
            "link_command": shlex.split(os.environ["LD_BUILD_LINK"]),
            "build_tools": {p.relative_to(ROOT).as_posix(): sha256(p) for p in BUILD_TOOLS}}


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    for name in ("configure", "receipt", "publish", "clean"):
        mode.add_argument("--" + name, action="store_true")
    args = parser.parse_args()
    if args.clean:
        targets = [ROOT / "obj" / "lameduke" / "reference" / name for name in ("native32", "native64")]
        # Check all final absolute targets before deleting either tree. Old raw
        # captures, archived binaries and validation receipts are not targets.
        for target in targets:
            if target.resolve() != target:
                raise ValueError("unexpected resolved clean target: " + str(target))
        for target in targets:
            if target.exists():
                shutil.rmtree(target)
        return 0
    build_root = (ROOT / os.environ["LD_BUILD_ROOT"]).resolve()
    if not build_root.is_relative_to(ROOT / "obj" / "lameduke" / "reference"):
        raise ValueError("build metadata outside LameDuke object directory")
    dump = build_root / "lameduke32-reference_dump"
    if dump.resolve() != dump:
        raise ValueError("unexpected resolved linker temporary directory")
    output = (ROOT / os.environ["LD_BUILD_OUTPUT"]).resolve()
    if output.parent != build_root:
        raise ValueError("product outside its build profile")
    if args.publish:
        record = json.loads((build_root / "build.json").read_text(encoding="utf-8"))
        if sha256(output) != record["executable_sha256"]:
            raise ValueError("product does not match build receipt")
        destination = ROOT / "lameduke32-reference.exe"
        if not destination.exists() or sha256(destination) != record["executable_sha256"]:
            shutil.copy2(output, destination)
        write_json(ROOT / "obj" / "lameduke" / "reference" / "build.json", record)
        return 0
    record = configuration()
    if args.configure:
        write_json(build_root / "configuration.json", record)
        return 0
    if json.loads((build_root / "configuration.json").read_text(encoding="utf-8")) != record:
        raise ValueError("configuration changed during the build")
    sources = [p for c in record["components"].values() for p in c["sources"]]
    objects = [p for c in record["components"].values() for p in c["objects"]]
    headers = []
    for directory in ("tools/lameduke/oracle", "source/build/include", "source/audiolib"):
        headers += [p for p in (ROOT / directory).rglob("*") if p.is_file()
                    and p.suffix.lower() in {".h", ".hh", ".hpp", ".inl", ".inc"}]
    headers += [ROOT / "source/lameduke/src/ld_v5_wire.h",
                ROOT / "source/lameduke/src/presentation_writer.h"]
    record.update({"format": "LameDuke32 common make build receipt v2",
                   "machine": record["compilers"]["CC"]["machine"],
                   "compiler": record["compilers"]["CC"]["version"],
                   "sources": {p: sha256(ROOT / p) for p in sources},
                   "objects": {p: sha256(ROOT / p) for p in objects},
                   "headers": {p.relative_to(ROOT).as_posix(): sha256(p) for p in sorted(headers)},
                   "executable_sha256": sha256(output)})
    write_json(build_root / "build.json", record)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
