#!/usr/bin/env python3
"""Build and exercise real shared Build VFS sources in an isolated x86 pilot."""

from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
import zipfile


ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / "obj" / "lameduke" / "shared-vfs" / "pilot"
VFS_SOURCE = ROOT / "source" / "build" / "src"
BUILD_INCLUDE = ROOT / "source" / "build" / "include"
HARNESS = ROOT / "source" / "lameduke" / "reference" / "tests" / "vfs_pilot.cpp"

HOST_SOURCES = (
    "compat.cpp",
    "divsupport.cpp",
    "loguru.cpp",
    "mutex.cpp",
    "smmalloc.cpp",
    "smmalloc_generic.cpp",
    "smmalloc_tls.cpp",
)
COMPONENT_SOURCES = (
    VFS_SOURCE / "vfs.cpp",
    VFS_SOURCE / "klzw.cpp",
    VFS_SOURCE / "kplib.cpp",
    VFS_SOURCE / "lz4.c",
    HARNESS,
    *(VFS_SOURCE / name for name in HOST_SOURCES),
)
COMPONENT_HEADERS = tuple(sorted(
    path for path in BUILD_INCLUDE.rglob("*")
    if path.is_file() and path.suffix.lower() in {".h", ".hh", ".hpp", ".inl", ".inc"}
))


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def source_digest(paths: tuple[Path, ...] | list[Path]) -> str:
    digest = hashlib.sha256()
    for path in sorted(paths):
        digest.update(path.relative_to(ROOT).as_posix().encode("utf-8"))
        digest.update(b"\0")
        digest.update(path.read_bytes())
        digest.update(b"\0")
    return digest.hexdigest()


def compiler() -> tuple[Path, Path]:
    directories: list[Path] = []
    configured = os.environ.get("MINGW32_BIN")
    if configured:
        directories.append(Path(configured))
    directories.append(Path(r"C:\msys64\mingw32\bin"))

    for directory in directories:
        cxx, cc = directory / "g++.exe", directory / "gcc.exe"
        if cxx.is_file() and cc.is_file():
            target = subprocess.check_output([str(cxx), "-dumpmachine"], text=True).strip()
            if target.startswith(("i686-", "i586-")):
                return cxx, cc

    for name in ("i686-w64-mingw32-g++", "g++"):
        found = shutil.which(name)
        if found:
            cxx = Path(found)
            cc = cxx.with_name("gcc.exe")
            target = subprocess.check_output([str(cxx), "-dumpmachine"], text=True).strip()
            if cc.is_file() and target.startswith(("i686-", "i586-")):
                return cxx, cc

    raise RuntimeError("32-bit MinGW g++/gcc not found; set MINGW32_BIN")


def run(command: list[str | Path], log_path: Path, label: str) -> None:
    with log_path.open("a", encoding="utf-8") as log:
        log.write("$ " + " ".join(str(part) for part in command) + "\n")
        result = subprocess.run(
            [str(part) for part in command], cwd=ROOT, text=True,
            stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
        )
        log.write(result.stdout)
        if result.returncode:
            raise RuntimeError(f"{label} failed with status {result.returncode}; see {log_path}")


def write_fixtures(fixtures: Path) -> None:
    primary = fixtures / "primary"
    secondary = fixtures / "secondary"
    case_root = fixtures / "case-root"
    (primary / "listing").mkdir(parents=True)
    (secondary / "listing").mkdir(parents=True)
    (case_root / "Nested").mkdir(parents=True)

    (primary / "precedence.txt").write_bytes(b"first\n")
    (secondary / "precedence.txt").write_bytes(b"second\n")
    (primary / "listing" / "FIRST.VOC").write_bytes(b"one")
    (secondary / "listing" / "SECOND.VOC").write_bytes(b"two")
    (case_root / "Nested" / "MiXeD.VoC").write_bytes(b"case-match\n")

    grp_payload = b"grp-payload\n"
    grp_name = b"VFS_GRP.TXT".ljust(12, b"\0")
    grp_index = grp_name + struct.pack("<I", len(grp_payload))
    grp_header = b"KenSilverman" + struct.pack("<I", 1)
    (secondary / "probe.grp").write_bytes(grp_header + grp_index + grp_payload)
    with zipfile.ZipFile(secondary / "probe.zip", "w", compression=zipfile.ZIP_STORED) as archive:
        archive.writestr("ZIP_MEMBER.TXT", b"zip-payload\n")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--assets", required=True, type=Path,
                        help="read-only directory containing GAME.CON, L1.MAP, and ELEV1.VOC")
    args = parser.parse_args()

    run_dir: Path | None = None
    receipt_path: Path | None = None
    receipt: dict[str, object] = {"component": "shared Build VFS (filesystem + GRP/SSI, no cache1d/renderer/world)",
                                 "status": "failed:probe did not complete"}
    try:
        assets = args.assets.resolve(strict=True)
        out_root = OUT.resolve()
        if assets == out_root or assets in out_root.parents or out_root in assets.parents:
            raise RuntimeError(f"assets/output overlap is forbidden: assets={assets} output={out_root}")
        required_assets = ("GAME.CON", "L1.MAP", "ELEV1.VOC")
        missing = [name for name in required_assets if not (assets / name).is_file()]
        if missing:
            raise RuntimeError(f"missing required original assets: {', '.join(missing)}")

        OUT.mkdir(parents=True, exist_ok=True)
        run_dir = Path(tempfile.mkdtemp(prefix="run-", dir=OUT))
        receipt_path = run_dir / "receipt.json"
        fixtures = run_dir / "fixtures"
        write_fixtures(fixtures)

        cxx, cc = compiler()
        os.environ["PATH"] = str(cxx.parent) + os.pathsep + os.environ.get("PATH", "")
        target = subprocess.check_output([str(cxx), "-dumpmachine"], text=True).strip()
        version = subprocess.check_output([str(cxx), "--version"], text=True).splitlines()[0]

        original_asset_hashes_before = {name: sha256(assets / name) for name in required_assets}
        sources_to_hash = [*COMPONENT_SOURCES, *COMPONENT_HEADERS, Path(__file__).resolve()]
        receipt.update({"run_directory": run_dir.relative_to(ROOT).as_posix(),
                        "assets": {"directory": str(assets), "sha256_before": original_asset_hashes_before},
                        "compiler": version, "target": target,
                        "sources_sha256": {path.relative_to(ROOT).as_posix(): sha256(path)
                                           for path in COMPONENT_SOURCES},
                        "headers_sha256": {path.relative_to(ROOT).as_posix(): sha256(path)
                                           for path in COMPONENT_HEADERS},
                        "probe_sha256": sha256(Path(__file__).resolve()),
                        "source_sha256": source_digest(sources_to_hash)})
        results: dict[str, dict[str, object]] = {}
        for mode, optimization in (("o0", "-O0"), ("o2", "-O2")):
            build_dir = run_dir / mode
            build_dir.mkdir(parents=True, exist_ok=True)
            log_path = build_dir / "build.log"
            log_path.write_text("", encoding="utf-8")

            defines = ["-D_WIN32", "-DWIN32", "-DRENDERTYPEWIN"]
            includes = [
                "-I", ROOT / "source/build/include",
                "-I", ROOT / "source/build/src",
            ]
            common = [
                "-g", optimization, "-fno-exceptions", "-fno-rtti", "-funsigned-char",
                "-ffunction-sections", "-fdata-sections", *defines, *includes,
            ]

            objects: list[Path] = []
            cpp_sources = (
                VFS_SOURCE / "vfs.cpp",
                VFS_SOURCE / "klzw.cpp",
                VFS_SOURCE / "kplib.cpp",
                *(VFS_SOURCE / name for name in HOST_SOURCES),
                HARNESS,
            )
            for source in cpp_sources:
                obj = build_dir / f"{source.stem}.o"
                run([cxx, "-std=gnu++17", *common, "-c", source, "-o", obj], log_path,
                    f"compile {source.relative_to(ROOT)} ({mode})")
                objects.append(obj)

            lz4_obj = build_dir / "lz4.o"
            run([cc, "-std=gnu99", "-g", optimization, "-funsigned-char", "-ffunction-sections",
                 "-fdata-sections", *defines, *includes, "-c", VFS_SOURCE / "lz4.c", "-o", lz4_obj],
                log_path, f"compile lz4.c ({mode})")
            objects.append(lz4_obj)

            executable = build_dir / "vfs-pilot.exe"
            run([cxx, "-Wl,--gc-sections", *objects, "-luser32", "-lshell32", "-o", executable],
                log_path, f"link VFS pilot ({mode})")

            exercise = subprocess.run(
                [str(executable), str(assets), str(fixtures)], cwd=ROOT,
                env=os.environ.copy(), text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                timeout=30,
            )
            exercise_path = build_dir / "exercise.log"
            exercise_path.write_text(exercise.stdout, encoding="utf-8")
            print(f"{mode}: {exercise.returncode}")
            print(exercise.stdout, end="")
            if exercise.returncode:
                raise RuntimeError(f"VFS exercise failed in {mode}; see {exercise_path}")

            results[mode] = {
                "executable": executable.relative_to(ROOT).as_posix(),
                "executable_sha256": sha256(executable),
                "build_log": log_path.relative_to(ROOT).as_posix(),
                "exercise_log": exercise_path.relative_to(ROOT).as_posix(),
                "exercise_returncode": exercise.returncode,
                "statuses": exercise.stdout.splitlines(),
            }
            receipt["modes"] = results
            receipt["status"] = f"running:{mode} complete"
            receipt_path.write_text(json.dumps(receipt, indent=2) + "\n", encoding="utf-8")

        original_asset_hashes_after = {name: sha256(assets / name) for name in required_assets}
        originals_unchanged = original_asset_hashes_before == original_asset_hashes_after
        receipt.update({
            "flags": {
                "common": ["-std=gnu++17", "-g", "-fno-exceptions", "-fno-rtti", "-funsigned-char",
                           "-ffunction-sections", "-fdata-sections", "-D_WIN32", "-DWIN32", "-DRENDERTYPEWIN"],
                "optimizations": {"o0": "-O0", "o2": "-O2"},
                "vfs_defines": ["USE_PHYSFS not defined", "WITHKPLIB defined by compat.h"],
            },
            "sources": [path.relative_to(ROOT).as_posix() for path in COMPONENT_SOURCES],
            "host_services": [f"source/build/src/{name}" for name in HOST_SOURCES],
            "assets": {
                **receipt["assets"],
                "sha256_after": original_asset_hashes_after,
                "unchanged": originals_unchanged,
            },
            "fixture_directory": fixtures.relative_to(ROOT).as_posix(),
            "modes": results,
            "status": "passed" if originals_unchanged else "failed:original assets changed",
        })
        receipt_path.write_text(json.dumps(receipt, indent=2) + "\n", encoding="utf-8")
        print(f"receipt: {receipt_path.relative_to(ROOT)}")
        if not originals_unchanged:
            return 2
        return 0
    except (OSError, subprocess.CalledProcessError, RuntimeError, subprocess.TimeoutExpired) as exc:
        receipt["error"] = str(exc)
        receipt["status"] = "failed"
        if run_dir is not None and receipt_path is not None:
            if isinstance(exc, subprocess.TimeoutExpired):
                captured = exc.stdout or b""
                if isinstance(captured, bytes):
                    captured = captured.decode(errors="replace")
                timeout_log = run_dir / "timeout.log"
                timeout_log.write_text(str(captured), encoding="utf-8")
                receipt["timeout_log"] = timeout_log.relative_to(ROOT).as_posix()
            receipt_path.write_text(json.dumps(receipt, indent=2) + "\n", encoding="utf-8")
            print(f"failed receipt: {receipt_path.relative_to(ROOT)}", file=sys.stderr)
        print(f"VFS pilot failed: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
