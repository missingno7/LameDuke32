#!/usr/bin/env python3
"""Check v5 sprite palettes after a level change and on the first live draw."""

import argparse
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from render_fixtures import record


def arena(path, water):
    sectors, walls = [], []
    for i, (left, right) in enumerate(((-2048, 1024), (1024, 6144))):
        sectors.append(record("sector", wallptr=i * 4, wallnum=4, ceilingpicnum=0, floorpicnum=0,
                              ceilingz=-24576, floorz=0, lotag=2 if i and water else 0, extra=-1))
        vertices = ((left, -2048), (right, -2048), (right, 2048), (left, 2048))
        for j, (x, y) in enumerate(vertices):
            neighbor, peer = {(0, 1): (1, 7), (1, 3): (0, 1)}.get((i, j), (-1, -1))
            walls.append(record("wall", x=x, y=y, point2=i * 4 + (j + 1) % 4, picnum=0,
                                xrepeat=8, yrepeat=8, nextsector1=neighbor, nextwall1=peer,
                                nextsector2=-1, nextwall2=-1, extra=-1))
    path.write_bytes(struct.pack("<iiiihhH", 5, 0, 0, -10240, 0, 0, 2) + b"".join(sectors)
                     + struct.pack("<H", len(walls)) + b"".join(walls) + bytes(4))


def probe(request):
    import gdb

    def integer(expr):
        return int(gdb.parse_and_eval(expr))

    class PresentedSprite(gdb.Breakpoint):
        def stop(self):
            frame = gdb.newest_frame()
            row = gdb.parse_and_eval("tspriteptr[snum]").dereference()
            if int(row["picnum"]) != request["tile"] or not int(row["xrepeat"]):
                return False
            while frame and "::drawPass" not in (frame.name() or ""):
                frame = frame.older()
            if frame is None:
                return False
            owner = int(row["owner"])
            self.result = {"sprite": owner, "sector": int(row["sectnum"]), "palette": int(row["pal"]),
                           "raw_palette": integer(f"((uspritetype *)sprite)[{owner}].pal"),
                           "interpolate": integer("lameduke::r_interpolate")}
            return True

    try:
        gdb.execute("set confirm off")
        entry = gdb.Breakpoint("lameduke::lameduke_run_game")
        gdb.execute("run")
        entry.delete()
        gdb.execute("set variable lameduke::ld_live_script_enabled = 1")
        if request.get("level_change"):
            # The shipped L6 gives slot 172 palette 1 through its sector. N1 leaves that slot free.
            gdb.Breakpoint("lameduke::getinput")
            gdb.execute("continue")
            row = "((uspritetype *)sprite)[172]"
            l6_palette = integer(f"{row}.pal")
            gdb.parse_and_eval('(void) OSD_Dispatch("warp 3 1 2", false)')
            gdb.execute("continue")
            result = {"l6_palette": l6_palette, "n1_palette": integer(f"{row}.pal"),
                      "n1_free": integer(f"{row}.statnum") == 1024,
                      "n1_volume": integer("lameduke::ps[0].volume"),
                      "n1_level": integer("lameduke::ps[0].level")}
        else:
            spawned = gdb.Breakpoint("lameduke::spawn_pistol_tracer")
            gdb.execute("continue")
            spawned.delete()
            if request["raw_palette"] or request["tile"] != 214:
                # Exercise the draw fallback independently of the allocation reset.
                gdb.execute("finish")
                slot = integer("headspritestat[5]")
                row = f"((uspritetype *)sprite)[{slot}]"
                gdb.execute(f"set variable {row}.pal = {request['raw_palette']}")
                gdb.execute(f"set variable {row}.picnum = {request['tile']}")
            draw = PresentedSprite("classicDrawSprite")
            gdb.execute("continue")
            result = draw.result
        Path(request["output"]).write_text(json.dumps(result, indent=2) + "\n")
    finally:
        if gdb.selected_inferior().pid:
            gdb.execute("kill")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", type=Path, required=True, help="debug module executable")
    parser.add_argument("--assets", type=Path, required=True)
    parser.add_argument("--con", type=Path, help="optional GAME.CON override")
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--gdb", default="C:/msys64/mingw64/bin/gdb.exe")
    args = parser.parse_args()
    root = args.output.resolve()
    assets = args.assets.resolve()
    if root.is_relative_to(assets):
        parser.error("--output must be outside --assets")
    root.mkdir(parents=True)
    if args.con:
        profile_assets = root / "assets"
        shutil.copytree(assets, profile_assets, ignore=shutil.ignore_patterns("*.zip"))
        shutil.copyfile(args.con, profile_assets / "GAME.CON")
        assets = profile_assets

    results = {}
    cases = (("dry", 0, 0, 214), ("underwater", 1, 0, 214), ("dry-dirty-laser", 0, 1, 214),
             ("dry-dirty-shell", 0, 1, 1165), ("underwater-shell", 1, 0, 1165),
             ("stock-level-change", 0, 0, None))
    for label, palette, raw, tile in cases:
        user = root / label
        user.mkdir()
        if tile is not None:
            arena(user / "L1.MAP", water=bool(palette))
        script = user / "startup.cfg"
        level = 6 if tile is None else 1
        script.write_text(f"r_interpolate 0\nr_maxfps 0\nr_vsync 0\nwarp 1 {level} 2\n", encoding="ascii")
        profile = bytearray((assets / "USERDEFS.TMP").read_bytes())
        profile[5:7] = b"\0\0"
        (user / "userdefs.tmp").write_bytes(profile)
        receipt = user / "draw.json"
        request = json.dumps({"output": str(receipt), "raw_palette": raw, "tile": tile,
                              "level_change": tile is None})
        env = dict(os.environ, LD_LASER_PALETTE_CHECK=request, SDL_AUDIODRIVER="dummy",
                   PYTHONDONTWRITEBYTECODE="1")
        if raw:
            # The draw probe deliberately violates the world invariant.
            env.pop("LD_CHECK_WORLD_EXTENSIONS", None)
        command = [args.gdb, "-q", "-nx", "-batch", "-ex", f"source {Path(__file__).resolve().as_posix()}",
                   "--args", str(args.port.resolve()), "--data", str(assets), "--userdir", str(user),
                   "--windowed", "--classic", "--no-setup", "--exec", str(script)]
        with (user / "host.log").open("wb") as log:
            subprocess.run(command, env=env, stdout=log, stderr=subprocess.STDOUT, timeout=40, check=True)
        sample = json.loads(receipt.read_text())
        if tile is None:
            expected = {"l6_palette": 0, "n1_palette": 0, "n1_free": True, "n1_volume": 2, "n1_level": 0}
            passed = sample == expected
            print(f'{label}: slot 172 palette {sample["l6_palette"]} to {sample["n1_palette"]}')
        else:
            passed = (sample["sector"] == 1 and sample["palette"] == palette and
                      sample["raw_palette"] == raw and sample["interpolate"] == 0)
            print(f'{label}: sector {sample["sector"]}, palette {sample["palette"]}, expected {palette}')
        results[label] = {**sample, "passed": passed}
    (root / "results.json").write_text(json.dumps(results, indent=2) + "\n")
    return not all(sample["passed"] for sample in results.values())


if "LD_LASER_PALETTE_CHECK" in os.environ:
    probe(json.loads(os.environ["LD_LASER_PALETTE_CHECK"]))
elif __name__ == "__main__":
    sys.exit(main())
