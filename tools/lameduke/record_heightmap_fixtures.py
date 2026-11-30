"""Record original DOS heightmap sessions and retain matched VGA witnesses."""
import argparse
import json
import os
from pathlib import Path
import shutil
import struct
import sys

sys.dont_write_bytecode = True
from generate_heightmap_fixtures import FIXTURES, MAPS, stage_assets


VIEWS = {
    "HM1": {"start": 3350, "down": 4300},
    "HM2": {"start": 3350, "down": 4300, "portal": 5260},
    "HM3": {"start": 3350, "down": 4300, "inside": 5200, "across": 6150},
}
KEYS = {
    "HM1": [(3520, 3900, "pagedown")],
    "HM2": [(3520, 3900, "pagedown"), (4500, 4760, "up")],
    "HM3": [(3520, 3900, "pagedown"), (4500, 4660, "up"), (5350, 5670, "up")],
}


def record(name, root, assets, runtime, frame_ready, execute, calibrate, demo_info):
    data = root / name / "data"
    stage_assets(assets, data, name)
    trial = root / name / "dos"
    events = [(1950, "dump 0 600000 ram.bin"),
              (0, f"on_exec 150:{runtime['grouvline']:x} 3 dump {runtime['ps']:x} b0 grouvline")]
    for down, up, key in [*KEYS[name], (6520, 6660, "esc"), (6900, 7080, "q"),
                          (7300, 7500, "enter")]:
        events.extend(((down, f"keydown {key}"), (up, f"keyup {key}")))
    camera_fields = {"x": ("globalposx", "i"), "y": ("globalposy", "i"), "z": ("globalposz", "i"),
                     "angle": ("globalang", "h"), "horizon": ("dahorizbak", "i"), "sector": ("globalcursectnum", "h")}
    camera_start = min(runtime[symbol] for symbol, _ in camera_fields.values())
    camera_end = max(runtime[symbol] + struct.calcsize("<" + kind) for symbol, kind in camera_fields.values())
    for label, when in VIEWS[name].items():
        # Chained VGA is copied from a software buffer inside nextpage.
        # Observe A0000 after the copy so it belongs to this camera and cursor.
        site = f"on_exec 150:{frame_ready:x} 1 dump"
        events.extend(((when, f"{site} a0000 fa00 {label}-vga"),
                       (when, f"{site} {runtime['reccnt']:x} 4 {label}-count"),
                       (when, f"{site} {runtime['ps']:x} b0 {label}-player"),
                       (when, f"{site} {camera_start:x} {camera_end - camera_start:x} {label}-camera")))
    # One native screenshot supplies the VGA DAC palette for every timed frame.
    events.extend(((3350, "keydown f12"), (3500, "keyup f12")))
    execute(trial, "original", "/v1 /l1 /s2 /r /d",
            [f"{when} {event}" for when, event in sorted(events, key=lambda pair: pair[0])],
            7900, base_override=data, aliases={"SETUP.DAT": data / "SETUP.DAT"})
    _, calibrated, layout = calibrate("original", trial / "ram.bin")
    if layout["bases"] != {1: 0x1E7000, 2: 0x254000} or calibrated != runtime:
        raise ValueError("DOS LE relocation differs from the addresses armed for this trial")
    if not (trial / "grouvline.1.bin").is_file() or not (trial / "actions.log").read_text().splitlines()[-1].endswith(" exit"):
        raise ValueError("DOS run missed the heightmap renderer or its bounded exit")
    demo, = (trial / "overlay").glob("*.DMO")
    receipt = demo_info(demo)
    if [receipt[key] for key in ("volume", "level", "skill")] != [1, 1, 2]:
        raise ValueError(f"{name}: unexpected demo header {receipt}")
    pcx, = (trial / "overlay").glob("*.PCX")
    shutil.copyfile(pcx, trial / "palette.pcx")
    receipt["views"] = {}
    for label, when in VIEWS[name].items():
        for field in ("vga", "count", "player"):
            shutil.copyfile(trial / f"{label}-{field}.1.bin", trial / f"{label}.{field}")
        cursor, = struct.unpack("<I", (trial / f"{label}.count").read_bytes())
        if not 0 < cursor < receipt["count"]:
            raise ValueError(f"{name} {label}: invalid recorded cursor {cursor}")
        frame = json.loads((trial / f"{label}-vga.1.json").read_text(encoding="utf-8"))
        raw = (trial / f"{label}-camera.1.bin").read_bytes()
        camera = {key: struct.unpack_from("<" + kind, raw, runtime[symbol] - camera_start)[0]
                  for key, (symbol, kind) in camera_fields.items()}
        receipt["views"][label] = {"armed_ms": when, "emulated_ms": frame["emulated_ms"],
                                   "cursor": cursor, "camera": camera}
    shutil.copyfile(demo, root / name / f"{name}.DMO")
    (root / name / "record.json").write_text(json.dumps(receipt, indent=2) + "\n", encoding="utf-8")
    print(name, receipt, flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--recon", type=Path, default=Path(r"D:\Prog\lameduke_recon"))
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--map", choices=MAPS, action="append")
    parser.add_argument("--publish-demos", action="store_true", help="copy fresh native recordings into the fixture directory")
    args = parser.parse_args()
    root = args.output.resolve()
    root.mkdir(parents=True, exist_ok=True)
    recon = args.recon.resolve()
    os.environ["LAMEDUKE_EXE_WORK"] = str(root / "harness")
    sys.path.insert(0, str(recon / "tools/exe"))
    from calibrate import calibrate, saved_image
    from guest import execute
    from recording import demo_info

    _, image, symbols = saved_image("original")
    bases = {1: 0x1E7000, 2: 0x254000}
    runtime = {name: bases[obj] + offset for name, (obj, offset) in symbols.items() if obj in bases}
    obj, nextpage = symbols["nextpage"]
    # Pinned original nextpage's mode-1 copy to A0000 ends at +0xda.
    if image.obj(obj).data[nextpage + 0xd8:nextpage + 0xdb] != b"\xf3\xa5\xe9":
        raise ValueError("unexpected chained VGA copy signature")
    frame_ready = runtime["nextpage"] + 0xda
    for name in args.map or MAPS:
        record(name, root, recon / "assets", runtime, frame_ready, execute, calibrate, demo_info)
        if args.publish_demos:
            shutil.copyfile(root / name / f"{name}.DMO", FIXTURES / f"{name}.DMO")


if __name__ == "__main__":
    main()
