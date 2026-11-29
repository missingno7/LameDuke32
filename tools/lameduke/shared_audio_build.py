"""Build the shared AudioLib runtime without importing modern Build world state."""
from __future__ import annotations

import concurrent.futures
import hashlib
import json
from pathlib import Path
import subprocess

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / "obj" / "lameduke" / "shared-audio" / "runtime"


def build(compiler: str, release: bool, jobs: int):
    cxx = Path(compiler).resolve().with_name("g++.exe")
    ar = cxx.with_name("ar.exe")
    excluded = {"driver_alsa.cpp", "driver_sdl.cpp", "driver_sf2.cpp",
                "music_external.cpp", "fx_cvars.cpp"}
    audio = [p for p in sorted((ROOT / "source/audiolib/src").glob("*.cpp"))
             if p.name not in excluded]
    host = [ROOT / "source/build/src" / name for name in (
        "async_support.cpp", "compat.cpp", "fix16.cpp", "loguru.cpp",
        "mutex.cpp", "divsupport.cpp", "smmalloc.cpp", "smmalloc_generic.cpp",
        "smmalloc_tls.cpp", "winerror.cpp")]
    bridge = ROOT / "source/lameduke/platform/shared_audio.cpp"
    sources = audio + host + [bridge]
    headers = sorted((ROOT / "source/audiolib").rglob("*.h"))
    headers += sorted((ROOT / "source/build/include").rglob("*.h"))
    headers += [ROOT / "source/lameduke/include/ld_audio.h"]
    header_hashes = {str(p.relative_to(ROOT)): hashlib.sha256(p.read_bytes()).hexdigest()
                     for p in headers}
    header_digest = hashlib.sha256(json.dumps(header_hashes, sort_keys=True).encode()).hexdigest()
    flags = ["-std=gnu++17", "-g", "-O2" if release else "-O0",
             "-funsigned-char", "-fno-exceptions", "-fno-rtti",
             "-ffunction-sections", "-fdata-sections",
             "-DRENDERTYPEWIN=1", "-DAUDIOLIB_NO_SF2",
             *["-I" + str(ROOT / p) for p in (
                 "source/audiolib/include", "source/audiolib/src",
                 "source/build/include", "source/build/src",
                 "source/glad/include", "platform/Windows/include",
                 "source/lameduke/include")]]
    OUT.mkdir(parents=True, exist_ok=True)

    def compile_one(source):
        group = "audio" if source in audio else "host" if source in host else "bridge"
        obj = OUT / (group + "-" + source.stem + ".o")
        cmd = [str(cxx), *flags, "-c", str(source), "-o", str(obj)]
        digest = hashlib.sha256((json.dumps(cmd) + header_digest).encode() + source.read_bytes()).hexdigest()
        stamp = obj.with_suffix(".sha256")
        changed = not obj.exists() or not stamp.exists() or stamp.read_text() != digest
        if changed:
            result = subprocess.run(cmd, capture_output=True, text=True)
            print("CXX " + str(source.relative_to(ROOT)), flush=True)
            if result.stdout: print(result.stdout, end="")
            if result.stderr: print(result.stderr, end="")
            if result.returncode:
                raise RuntimeError("shared audio compile failed: " + str(source))
            stamp.write_text(digest)
        return obj, changed

    with concurrent.futures.ThreadPoolExecutor(max_workers=max(1, jobs)) as pool:
        compiled = list(pool.map(compile_one, sources))
    objects = [obj for obj, _ in compiled]
    archive = OUT / "libaudiolib.a"
    archive_stamp = OUT / "libaudiolib.sources.json"
    membership = json.dumps([str(p.relative_to(ROOT)) for p in audio])
    if (not archive.exists() or not archive_stamp.exists()
            or archive_stamp.read_text() != membership
            or any(changed for _, changed in compiled[:len(audio)])):
        # Recreate the archive so removed sources cannot leave stale members.
        archive.unlink(missing_ok=True)
        subprocess.run([str(ar), "rcs", str(archive),
                        *(str(obj) for obj in objects[:len(audio)])], check=True)
        archive_stamp.write_text(membership)
    link = [objects[-1], archive, *objects[len(audio):-1]]
    metadata = {"compiler": subprocess.check_output([str(cxx), "--version"], text=True).splitlines()[0],
                "flags": flags, "headers": header_hashes,
                "audio_sources": [str(p.relative_to(ROOT)) for p in audio],
                "host_sources": [str(p.relative_to(ROOT)) for p in host]}
    return str(cxx), link, sources, metadata


def link_flags():
    # Keep the executable usable without an MSYS2 runtime installation.
    return ["-static", "-Wl,--gc-sections", "-L" + str(ROOT / "platform/Windows/lib/32"),
            "-ldsound", "-ldxguid", "-lwinmm", "-lole32", "-luuid", "-lavrt",
            "-lgdi32", "-luser32", "-lm"]
