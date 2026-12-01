#!/usr/bin/env python3
"""Capture deterministic LameDuke32 visual-review scenes and build a contact sheet.

Legacy executables use --steps/--screenshot. New executables can expose
--resolution, --fov, and --screenshot-at without changing the catalogue.
"""
from __future__ import annotations

import argparse
import hashlib
import html
import json
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import zlib

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
CATALOGUE = HERE / "capture_scenes.json"
DEFAULT_EXE = Path(r"D:\Prog\LameDuke32\obj\lameduke\lameduke32-visibility-release.exe")
DEFAULT_ASSETS = Path(r"D:\Prog\lameduke_recon\assets")
DEFAULT_SUMMARY = Path(r"D:\Prog\LameDuke32\obj\checkpoints\visibility\summary.json")
DEFAULT_FIXTURE_PLAN = Path(r"D:\Prog\LameDuke32\obj\lameduke\native32\release\configuration.json")
DEFAULT_OUTPUT = ROOT / "obj/lameduke/captures-classic"


def sha(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for block in iter(lambda: f.read(1024 * 1024), b""):
            h.update(block)
    return h.hexdigest()


def png_rgb(width: int, height: int, pixels: bytes) -> bytes:
    if len(pixels) != width * height * 3:
        raise ValueError("PPM pixel byte count does not match dimensions")

    def chunk(kind: bytes, data: bytes) -> bytes:
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))

    rows = b"".join(b"\0" + pixels[y * width * 3:(y + 1) * width * 3] for y in range(height))
    return (b"\x89PNG\r\n\x1a\n" +
            chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)) +
            chunk(b"IDAT", zlib.compress(rows, 9)) + chunk(b"IEND", b""))


def ppm_to_png(source: Path, target: Path) -> tuple[int, int]:
    raw = source.read_bytes()
    magic, dims, maximum, pixels = raw.split(b"\n", 3)
    width, height = map(int, dims.split())
    if magic != b"P6" or maximum != b"255":
        raise ValueError(f"unsupported screenshot format in {source}")
    target.write_bytes(png_rgb(width, height, pixels))
    return width, height


def parse_resolution(value: str) -> tuple[int, int]:
    match = re.fullmatch(r"(\d+)[xX](\d+)", value)
    if not match:
        raise argparse.ArgumentTypeError("resolution must be WIDTHxHEIGHT")
    width, height = map(int, match.groups())
    if width < 1 or height < 1:
        raise argparse.ArgumentTypeError("resolution dimensions must be positive")
    return width, height


def corpus_recordings(summary_path: Path, capture_ids: set[str]) -> dict[str, Path]:
    summary = json.loads(summary_path.read_text(encoding="utf-8"))
    reference = Path(summary["inputs"]["additional_reference_work"])
    additional_root = Path(summary["output_root"]) / "additional-visibility-release"
    report_path = additional_root / "additional-recordings.json"
    if not report_path.exists():
        # The source corpus is stable even when the checkpoint was made from another profile.
        report_path = reference / "replay"
        paths = {}
        for capture_id in capture_ids:
            candidate = report_path / capture_id / "o" / "overlay" / "MYDEMO_1.DMO"
            if candidate.is_file():
                paths[capture_id] = candidate
        missing = capture_ids - paths.keys()
        if missing:
            raise FileNotFoundError("corpus recordings not found: " + ", ".join(sorted(missing)))
        return paths
    report = json.loads(report_path.read_text(encoding="utf-8"))
    paths: dict[str, Path] = {}
    for case in report.get("cases", []):
        capture_id = case.get("capture_id")
        dmo = case.get("dmo", {}).get("path")
        if capture_id in capture_ids and dmo and Path(dmo).is_file():
            paths[capture_id] = Path(dmo)
    missing = capture_ids - paths.keys()
    if missing:
        # Some records are listed by the run but did not produce the release replay receipt.
        for capture_id in list(missing):
            candidate = reference / "replay" / capture_id / "o" / "overlay" / "MYDEMO_1.DMO"
            if candidate.is_file():
                paths[capture_id] = candidate
        missing = capture_ids - paths.keys()
    if missing:
        raise FileNotFoundError("corpus recordings not found: " + ", ".join(sorted(missing)))
    return paths


def executable_flags(exe: Path) -> set[str]:
    result = subprocess.run([str(exe), "--help"], capture_output=True, text=True, timeout=20)
    return set(re.findall(r"--[a-z][a-z0-9-]*", result.stdout + result.stderr))


def write_heightmap_fixture(directory: Path, assets: Path) -> tuple[Path, Path]:
    # Reuse the canonical fixture board generator; keep import independent of build tools.
    if str(HERE) not in sys.path:
        sys.path.insert(0, str(HERE))
    import render_fixtures
    user = directory / "fixture-user"
    user.mkdir(parents=True, exist_ok=True)
    render_fixtures.overlay(user, assets, scene="heightmap")
    demo = directory / "heightmap-fixture.dmo"
    render_fixtures.demo(demo)
    return user, demo


def write_effect_fixture(directory: Path, assets: Path, fixture: str) -> tuple[Path, Path]:
    if str(HERE) not in sys.path:
        sys.path.insert(0, str(HERE))
    import render_fixtures
    user = directory / f"{fixture}-user"
    render_scene = {"mirror-water": "mirrors"}.get(fixture, "base")
    render_fixtures.overlay(user, assets, scene=render_scene)
    # The v5 MAP header is 22 bytes; the sector's floorpicnum follows wallptr,
    # wallnum and ceilingpicnum. Tile 572 is the authored reflective marker.
    board = bytearray((user / "L1.MAP").read_bytes())
    if fixture == "mirror-water":
        board[16:18] = struct.pack("<h", 512)
    if fixture in ("camera-screen", "forcefield"):
        board[16:18] = struct.pack("<h", 0 if fixture == "camera-screen" else 256)
        sector_size = len(render_fixtures.record("sector"))
        wall_size = len(render_fixtures.record("wall"))
        wall_start = 22 + sector_size + 2
        index, tile = (1, 1408) if fixture == "camera-screen" else (2, 1184)
        picnum = wall_start + index * wall_size + 10
        board[picnum:picnum + 2] = struct.pack("<h", tile)
    floor_tile = {"mirror-water": 572, "water": 49}.get(fixture)
    if floor_tile is not None:
        board[28:30] = struct.pack("<h", floor_tile)
    (user / "L1.MAP").write_bytes(board)
    demo = directory / f"{fixture}-fixture.dmo"
    render_fixtures.demo(demo)
    return user, demo


def build_statusbar_fixture(plan_path: Path, output: Path) -> Path:
    if str(HERE) not in sys.path:
        sys.path.insert(0, str(HERE))
    import render_fixtures
    context = render_fixtures.load_plan(plan_path)
    plan = context["plan"]
    source = ROOT / "tools/lameduke/oracle/tests/capture_statusbar_fixture.c"
    build = output / "fixture-build"
    build.mkdir(parents=True, exist_ok=True)
    obj = build / "capture_statusbar_fixture.o"
    exe = build / "capture-statusbar-fixture.exe"
    data = context["reference"]
    prefix = plan["compilers"]["CC"]["command"]
    compile_args = list(data["compile_c"])
    if compile_args[:len(prefix)] != prefix:
        raise ValueError("fixture plan C command does not match its compiler")
    compile_args = [*context["compilers"]["CC"], *compile_args[len(prefix):],
                    "-c", str(source), "-o", str(obj)]
    cleaned = []
    i = 0
    while i < len(compile_args):
        if compile_args[i] in ("-MP", "-MMD"):
            i += 1
        elif compile_args[i] in ("-MF", "-MT"):
            i += 2
        else:
            cleaned.append(compile_args[i])
            i += 1
    compile_args = cleaned
    objects = [p for p in context["objects"] if p.name != "main.o"]
    link_args = [*context["compilers"]["CXX"], str(obj), *map(str, objects),
                 "-o", str(exe), *context["link_flags"]]
    receipt = []
    for command in (compile_args, link_args):
        process = subprocess.run(command, cwd=context["cwd"], env=context["env"],
                                 capture_output=True, text=True)
        receipt.append({"command": command, "exit_code": process.returncode,
                        "stdout": process.stdout, "stderr": process.stderr})
        (build / "build.json").write_text(json.dumps(receipt, indent=2) + "\n", encoding="utf-8")
        if process.returncode:
            raise RuntimeError("statusbar fixture build failed:\n" + process.stderr)
    return exe


def run_capture(exe: Path, assets: Path, userdir: Path, scene: dict,
                resolution: tuple[int, int], fov: float, output_ppm: Path,
                corpus: dict[str, Path], flags: set[str], timeout: int,
                fixture_demo: Path | None = None,
                fixture_exe: Path | None = None) -> list[str]:
    reach = scene["reach"]
    command = [str(exe), "--data", str(assets), "--userdir", str(userdir)]
    if "--resolution" in flags:
        command += ["--resolution", f"{resolution[0]}x{resolution[1]}"]
    if "--fov" in flags:
        command += ["--fov", str(fov)]
    if reach["kind"] == "demo":
        demo = corpus[reach["capture_id"]]
        command += ["--demo", str(demo)]
        if "--screenshot-at" in flags:
            command += ["--headless", "--screenshot-at", str(reach["cursor"]), str(output_ppm)]
        else:
            # --steps bounds demo simulation steps. The final saved framebuffer is the
            # most recent display frame reached by this deterministic replay prefix.
            command += ["--headless", "--debug", "--steps", str(max(1, reach["cursor"] + 1)),
                        "--screenshot", str(output_ppm)]
    elif reach["kind"] == "fixture":
        if reach["fixture"] in ("statusbar", "turret", "camera-screen", "menu"):
            command = [str(fixture_exe), str(assets), str(userdir), str(output_ppm), reach["fixture"]]
        else:
            if "--resolution" in flags:
                command += ["--resolution", f"{resolution[0]}x{resolution[1]}"]
            if "--fov" in flags:
                command += ["--fov", str(fov)]
            command += ["--demo", str(fixture_demo)]
            if "--screenshot-at" in flags:
                command += ["--headless", "--screenshot-at", str(reach.get("cursor", 0)), str(output_ppm)]
            else:
                command += ["--headless", "--debug", "--steps", str(reach.get("cursor", 0) + 1),
                            "--screenshot", str(output_ppm)]
    elif reach["kind"] == "attract":
        if "--live-test" in flags:
            command.append("--live-test")
        if "--resolution" in flags:
            command += ["--resolution", f"{resolution[0]}x{resolution[1]}"]
        if "--fov" in flags:
            command += ["--fov", str(fov)]
        command += ["--headless", "--steps", str(reach["cursor"]), "--screenshot", str(output_ppm)]
    else:
        raise ValueError(f"unknown reach kind {reach['kind']}")
    process = subprocess.run(command, capture_output=True, text=True, timeout=timeout, cwd=ROOT)
    if process.returncode != 0:
        raise RuntimeError(f"capture failed for {scene['id']} ({process.returncode})\n{process.stdout}\n{process.stderr}\ncommand: {command}")
    if not output_ppm.exists():
        raise RuntimeError(f"executable did not create screenshot: {output_ppm}\n{process.stdout}\n{process.stderr}")
    return command


def make_contact_sheet(manifest: dict, output: Path) -> None:
    sizes = manifest["resolutions"]
    columns = "".join(f'<th>{w}×{h}</th>' for w, h in sizes)
    body = []
    for scene in manifest["scenes"]:
        cells = []
        for w, h in sizes:
            item = next((i for i in scene["images"] if i["resolution"] == [w, h]), None)
            if item:
                cells.append(f'<td><img src="{html.escape(item["file"])}" width="{w}" height="{h}" style="aspect-ratio:{w}/{h}" alt="{html.escape(scene["title"])} at {w}×{h}"><small>{w}×{h}</small></td>')
            else:
                cells.append('<td class="missing">No capture</td>')
        body.append(f'<tr><th class="scene"><strong>{html.escape(scene["title"])}</strong><br><small>{html.escape(scene["map"])} · {html.escape(", ".join(scene["features"]))}</small><p>{html.escape(scene["why"])}</p></th>{"".join(cells)}</tr>')
    document = f'''<!doctype html><html><head><meta charset="utf-8"><title>LameDuke32 capture review</title>
<style>body{{font:14px system-ui,sans-serif;margin:1.5rem;background:#17191d;color:#eee}}h1{{font-size:1.4rem}}table{{border-collapse:collapse;width:100%;table-layout:fixed}}th,td{{border:1px solid #41454c;padding:.5rem;vertical-align:top}}thead th{{position:sticky;top:0;background:#252930}}th.scene{{width:18rem;text-align:left}}td img{{display:block;width:100%;height:auto;max-height:60vh;object-fit:contain;background:#000}}small{{color:#aeb5c0}}p{{font-weight:normal;color:#bfc5ce;margin:.5rem 0 0}}.missing{{color:#8b929d}}</style></head><body><h1>LameDuke32 visual review</h1><p>Images are scaled proportionally to their source aspect ratio. Executable SHA-256: <code>{manifest["executable_sha256"]}</code></p><table><thead><tr><th>Scene</th>{columns}</tr></thead><tbody>{"".join(body)}</tbody></table></body></html>'''
    (output / "index.html").write_text(document, encoding="utf-8")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", type=Path, default=DEFAULT_EXE)
    parser.add_argument("--assets", type=Path, default=DEFAULT_ASSETS)
    parser.add_argument("--summary", type=Path, default=DEFAULT_SUMMARY)
    parser.add_argument("--fixture-plan", type=Path, default=DEFAULT_FIXTURE_PLAN)
    parser.add_argument("--output", type=Path, default=DEFAULT_OUTPUT)
    parser.add_argument("--resolution", type=parse_resolution, action="append", dest="resolutions",
                        help="capture resolution WxH (repeatable; defaults to classic 320x200)")
    parser.add_argument("--fov", type=float, default=90.0)
    parser.add_argument("--scene", action="append", help="scene id to capture (repeatable)")
    parser.add_argument("--cursor", action="append", default=[], metavar="SCENE=INDEX",
                        help="override a scene cursor while tuning a capture")
    parser.add_argument("--recording", action="append", default=[], metavar="SCENE=CAPTURE_ID",
                        help="override a demo scene recording while tuning a capture")
    parser.add_argument("--timeout", type=int, default=120)
    args = parser.parse_args()
    args.exe = args.exe.resolve(strict=True)
    args.assets = args.assets.resolve(strict=True)
    args.output = args.output.resolve()
    args.output.mkdir(parents=True, exist_ok=True)
    catalogue = json.loads(CATALOGUE.read_text(encoding="utf-8"))
    scenes = catalogue["scenes"]
    if args.scene:
        requested = set(args.scene)
        unknown = requested - {s["id"] for s in scenes}
        if unknown:
            parser.error("unknown scene id(s): " + ", ".join(sorted(unknown)))
        scenes = [s for s in scenes if s["id"] in requested]
    for override in args.cursor:
        scene_id, separator, number = override.partition("=")
        if not separator or not number.isdigit():
            parser.error("--cursor must be SCENE=INDEX")
        selected = next((s for s in scenes if s["id"] == scene_id), None)
        if selected is None:
            parser.error(f"--cursor scene {scene_id!r} is not selected")
        selected["reach"]["cursor"] = int(number)
    for override in args.recording:
        scene_id, separator, capture_id = override.partition("=")
        if not separator or not capture_id:
            parser.error("--recording must be SCENE=CAPTURE_ID")
        selected = next((s for s in scenes if s["id"] == scene_id), None)
        if selected is None or selected["reach"]["kind"] != "demo":
            parser.error(f"--recording scene {scene_id!r} must be a selected demo scene")
        selected["reach"]["capture_id"] = capture_id
    resolutions = args.resolutions or [(320, 200)]
    if any(s.get("reach", {}).get("fixture") in ("statusbar", "turret", "menu") for s in scenes) and any(v != (320, 200) for v in resolutions):
        parser.error("statusbar, turret, and menu fixture harnesses currently capture classic 320x200 only")
    capture_ids = {s["reach"]["capture_id"] for s in scenes if s["reach"]["kind"] == "demo"}
    corpus = corpus_recordings(args.summary, capture_ids) if capture_ids else {}
    flags = executable_flags(args.exe)
    exe_hash = sha(args.exe)
    manifest = {"format": "LameDuke32 capture manifest v1", "executable": str(args.exe),
                "executable_sha256": exe_hash, "assets": str(args.assets),
                "fov_degrees": args.fov, "resolutions": [list(v) for v in resolutions],
                "scenes": []}
    with tempfile.TemporaryDirectory(prefix="ld-capture-scenes-") as temporary:
        scratch = Path(temporary)
        fixture_data = {}
        if any(s.get("reach", {}).get("fixture") == "heightmap" for s in scenes):
            fixture_data["heightmap"] = write_heightmap_fixture(scratch, args.assets)
        for fixture_name in ("camera-screen", "forcefield", "mirror-water", "water", "turret"):
            if any(s.get("reach", {}).get("fixture") == fixture_name for s in scenes):
                fixture_data[fixture_name] = write_effect_fixture(scratch, args.assets, fixture_name)
        fixture_exe = (build_statusbar_fixture(args.fixture_plan, args.output)
                       if any(s.get("reach", {}).get("fixture") in ("statusbar", "turret", "camera-screen", "menu") for s in scenes) else None)
        for scene in scenes:
            scene_result = {k: scene[k] for k in ("id", "title", "map", "why", "features", "reach")}
            scene_result["images"] = []
            fixture_demo = None
            if scene["reach"]["kind"] == "fixture":
                if scene["reach"]["fixture"] in ("statusbar", "menu"):
                    userdir = scratch / f'{scene["reach"]["fixture"]}-user'
                    userdir.mkdir(parents=True, exist_ok=True)
                    if (args.assets / "SETUP.DAT").exists():
                        shutil.copyfile(args.assets / "SETUP.DAT", userdir / "SETUP.DAT")
                    fixture_demo = None
                else:
                    userdir, fixture_demo = fixture_data[scene["reach"]["fixture"]]
            else:
                userdir = scratch / scene["id"] / "user"
                userdir.mkdir(parents=True, exist_ok=True)
                if (args.assets / "SETUP.DAT").exists():
                    shutil.copyfile(args.assets / "SETUP.DAT", userdir / "SETUP.DAT")
            for width, height in resolutions:
                stem = f'{scene["id"]}-{width}x{height}'
                ppm = scratch / f"{stem}.ppm"
                command = run_capture(args.exe, args.assets, userdir, scene, (width, height), args.fov,
                                      ppm, corpus, flags, args.timeout, fixture_demo, fixture_exe)
                png = args.output / f"{stem}.png"
                actual_width, actual_height = ppm_to_png(ppm, png)
                image_record = {"file": png.name, "resolution": [actual_width, actual_height],
                                "requested_resolution": [width, height], "fov_degrees": args.fov,
                                "cursor": scene["reach"].get("cursor", 0), "image_sha256": sha(png),
                                "command": command,
                                "capture_executable": command[0],
                                "capture_executable_sha256": sha(Path(command[0]))}
                if scene["reach"]["kind"] == "demo":
                    demo = corpus[scene["reach"]["capture_id"]]
                    image_record["recording"] = str(demo)
                    image_record["recording_sha256"] = sha(demo)
                scene_result["images"].append(image_record)
                print(f'{scene["id"]}: {actual_width}x{actual_height} -> {png}')
            manifest["scenes"].append(scene_result)
    manifest_path = args.output / "manifest.json"
    manifest_path.write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    make_contact_sheet(manifest, args.output)
    print(f"manifest: {manifest_path}")
    print(f"contact sheet: {args.output / 'index.html'}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
