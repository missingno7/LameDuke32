#!/usr/bin/env python3
"""Replay a moving door and walking Troop in both renderers at 180 Hz phases."""

import argparse
import json
from pathlib import Path
import struct
import subprocess

from compare_presentation import MODES, compare_interpolated, frames
from render_fixtures import record


def create_scene(root):
    user = root / "user"
    user.mkdir()
    rooms = [(-4096, 0), (0, 1024), (1024, 4096)]
    portals = {1: (1, 7), 7: (0, 1), 5: (2, 11), 11: (1, 5)}
    sectors, walls = [], []
    for i, (left, right) in enumerate(rooms):
        door = i == 1
        sectors.append(record("sector", wallptr=i * 4, wallnum=4, ceilingpicnum=0, floorpicnum=183,
                              ceilingz=-2048 if door else -16384, floorz=0, lotag=20 if door else 0,
                              extra=128 if door else -1))
        for j, (x, y) in enumerate(((left, -2048), (right, -2048), (right, 2048), (left, 2048))):
            neighbor, wall = portals.get(i * 4 + j, (-1, -1))
            walls.append(record("wall", x=x, y=y, point2=i * 4 + (j + 1) % 4, picnum=819,
                                xrepeat=8, yrepeat=8, nextsector1=neighbor, nextwall1=wall,
                                nextsector2=-1, nextwall2=-1, extra=-1))
    troop = record("sprite", x=-1600, y=640, z=-1024, picnum=1536, ang=1024, xrepeat=32, yrepeat=32,
                   owner=-1, sectnum=0, statnum=0, extra=100)
    (user / "L1.MAP").write_bytes(struct.pack("<iiiihhH", 5, -3200, 0, -8192, 0, 0, len(sectors)) +
                                  b"".join(sectors) + struct.pack("<H", len(walls)) + b"".join(walls) +
                                  struct.pack("<H", 1) + troop + struct.pack("<H", 0))
    count = 80
    commands = [0] * count
    commands[10] = 0x800000  # Original debug Open All Doors command.
    demo = root / "door-actor.dmo"
    demo.write_bytes(struct.pack("<BBBI", 0, 0, 1, count) + bytes(count * 3) +
                     bytes([4] * count) + struct.pack("<" + "I" * count, *commands))
    return user, demo


def read_motion(trace):
    _, rows = list(frames(trace))[-1]
    # Two plane coordinates per sector, so ID 2 is the ceiling of the door.
    door, = (values[1] for kind, values in rows if kind == 12 and values[0] == 2)
    actor, = (values[5:8] for kind, values in rows if kind == 4 and values[0] == 0)
    return (door, *actor)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", type=Path, required=True)
    parser.add_argument("--assets", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    root = args.output.resolve()
    root.mkdir(parents=True, exist_ok=True)
    user, demo = create_scene(root)
    selected_frame = 17
    phases = [65536 * i // 6 for i in range(7)]
    reports = {}
    for mode in MODES:
        traces, motion = [], []
        folder = root / mode
        folder.mkdir()
        for i, ratio in enumerate(phases):
            path = folder / f"{i}.ldp"
            command = [str(args.port.resolve()), "--headless", "--debug", f"--{mode}", "--data",
                       str(args.assets.resolve()), "--userdir", str(user), "--demo", str(demo),
                       "--smoothratio", str(ratio), "--presentation-out", str(path),
                       "--screenshot-at", str(selected_frame - 1), str(folder / f"{i}.ppm")]
            with (folder / f"{i}.log").open("wb") as log:
                subprocess.run(command, stdout=log, stderr=subprocess.STDOUT, timeout=90, check=True)
            traces.append(path)
            motion.append(read_motion(path))
        samples = [compare_interpolated(trace, traces[0], traces[-1], [selected_frame])
                   for trace in traces[1:-1]]
        if any(sample["status"] != "equal" for sample in samples):
            raise RuntimeError(f"{mode} has a draw record outside its interpolation span: {samples}")
        if len({pose[0] for pose in motion}) != len(phases) or len({pose[1:3] for pose in motion}) != len(phases):
            raise RuntimeError(f"{mode} has repeated door or actor positions: {motion}")
        for pose, ratio in zip(motion, phases):
            expected = tuple(start + ((end - start) * ratio >> 16) for start, end in zip(motion[0], motion[-1]))
            if pose != expected:
                raise RuntimeError(f"{mode} did not interpolate door and actor at {ratio}: {pose} != {expected}")
        reports[mode] = {"ratios": phases, "ceiling_and_actor_xyz": motion, "samples": samples}
        print(f"{mode}: five strict interior samples at 180 Hz phases, {len(motion)} distinct door and actor poses")
    (root / "results.json").write_text(json.dumps(reports, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
