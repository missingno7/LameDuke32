"""Check v5 material boundaries, grid registration and sprite motion across targets."""
from __future__ import annotations

import argparse
from concurrent.futures import ThreadPoolExecutor
import json
from math import cos, pi, sin
from pathlib import Path
import shutil
import struct
import subprocess

from render_fixtures import record
from run_checkpoint import DEFAULT_ASSETS, overlaps, sha256

CLASSIC = (320, 200)
SIZES = (CLASSIC, (1280, 960), (1600, 1200), (1280, 720), (2560, 1080))
YAWS = (-24, 0, 24, 48, 72)
EYE = (73, 151, -8192)
FRONT = 4096
MATERIALS = ("wall", "ceiling", "floor", "face-sprite", "wall-sprite",
             "floor-sprite", "heightmap")
WALL, CEILING, FLOOR, FACE, WALL_SPRITE, FLOOR_SPRITE, HEIGHTMAP = range(1, 8)
FIRST_TILE = 3990
SPRITES = (
    (FACE, 2464, -1000, -6500, 0, 48, 64),
    (WALL_SPRITE, 3344, 348, -6150, 16, 80, 64),
    (FLOOR_SPRITE, 1816, 650, -3800, 32, 16, 128),
)
PORTAL_Y = 1392


def board(yaw):
    # The right-hand portal exposes a second room with a raised height grid.
    rooms = (
        ((-3072, -3000), (FRONT, -3000), (FRONT, PORTAL_Y), (1000, PORTAL_Y), (-3072, PORTAL_Y)),
        ((1000, PORTAL_Y), (FRONT, PORTAL_Y), (FRONT, 7800), (1000, 7800)),
    )
    portal = {2: (1, 5), 5: (0, 2)}
    sectors, walls, sprites = [], [], []
    for i, points in enumerate(rooms):
        start = len(walls)
        sectors.append(record("sector", wallptr=start, wallnum=len(points),
                              ceilingz=-16384, floorz=0, extra=-1,
                              ceilingpicnum=FIRST_TILE + CEILING,
                              floorpicnum=FIRST_TILE + (HEIGHTMAP if i else FLOOR),
                              floorstat=2 if i else 0, floorheinum=FIRST_TILE if i else 0))
        for j, (x, y) in enumerate(points):
            other_sector, other_wall = portal.get(start + j, (-1, -1))
            walls.append(record("wall", x=x, y=y, point2=start + (j + 1) % len(points),
                                picnum=FIRST_TILE + WALL, xrepeat=8, yrepeat=8, extra=-1,
                                nextsector1=other_sector, nextwall1=other_wall,
                                nextsector2=-1, nextwall2=-1))
    for material, x, y, z, cstat, repeat, _ in SPRITES:
        sprites.append(record("sprite", x=x, y=y, z=z, picnum=FIRST_TILE + material,
                              xrepeat=repeat, yrepeat=repeat, ang=0, cstat=cstat, owner=-1))
    # Level reset adds 256 to the eye angle from the first RNG call (seed 17).
    header = struct.pack("<iiiihh", 5, *EYE, (yaw - 256) & 2047, 0)
    return header + b"".join(struct.pack("<H", len(records)) + b"".join(records)
                             for records in (sectors, walls, sprites, ()))


def fixture_data():
    dimensions = [64] * (len(MATERIALS) + 1)
    dimensions[FLOOR_SPRITE] = SPRITES[-1][-1]
    # The height tile and its color tile are independently sampled by grouvline.
    tiles = [bytes(12 if (x // 12 + y // 12) & 1 else 0
                   for x in range(64) for y in range(64))]
    colors = bytes(range(256))
    palette = bytearray(768)
    for material, size in enumerate(dimensions[1:], 1):
        field, line = material * 2, material * 2 + 1
        for index, level in ((field, 28), (line, 63)):
            palette[index * 3:index * 3 + 3] = bytes(level if material & bit else 0
                                                      for bit in (1, 2, 4))
        tiles.append(bytes(line if (x < 8 or y < 8) else field
                           for x in range(size) for y in range(size)))
    # Identity shade rows make the color classes independent of distance shading.
    art = (struct.pack("<4i", 1, 4096, FIRST_TILE, FIRST_TILE + len(MATERIALS))
           + struct.pack(f"<{len(dimensions)}h", *dimensions) * 2
           + bytes(4 * len(dimensions)) + b"".join(tiles))
    return art, bytes(palette) + colors * 32


def sample_classic(path, size):
    magic, dimensions, depth, data = path.read_bytes().split(b"\n", 3)
    width, height = size
    if (magic, tuple(map(int, dimensions.split())), depth, len(data)) != (
            b"P6", size, b"255", width * height * 3):
        raise ValueError(f"Unexpected PPM format or size in {path}")
    # Classic pixels are 5:6. Take the center of each classic pixel in the
    # central 4:3 rectangle, using the native viewport's integer center.
    scale_x = 1 if size == CLASSIC else height / 240
    scale_y = height / 200
    columns = [int(width // 2 + (x + 0.5 - 160) * scale_x) * 3 for x in range(320)]
    pixels = []
    for y in range(200):
        row = int((y + 0.5) * scale_y) * width * 3
        for x in columns:
            r, g, b = data[row + x:row + x + 3]
            material = (r > 0) + 2 * (g > 0) + 4 * (b > 0)
            pixels.append(material * 2 + (max(r, g, b) > 160))
    return pixels


def render(exe, assets, root, size, yaw, timeout):
    width, height = size
    user = root / f"yaw{yaw:+03d}-{width}x{height}"
    user.mkdir(parents=True)
    art, palette = fixture_data()
    (user / "TILES008.ART").write_bytes(art)
    (user / "PALETTE.DAT").write_bytes(palette)
    board_path = user / "L1.MAP"
    board_path.write_bytes(board(yaw))
    if (assets / "SETUP.DAT").exists():
        shutil.copyfile(assets / "SETUP.DAT", user / "SETUP.DAT")
    image = user / "room.ppm"
    command = [str(exe), "--headless", "--data", str(assets), "--userdir", str(user),
               "--load-map", str(board_path), "--validate-map", "--screenshot", str(image)]
    if size != CLASSIC:
        command += ["--resolution", f"{width}x{height}"]
    result = subprocess.run(command, capture_output=True, text=True, timeout=timeout)
    (user / "render.log").write_text(result.stdout + result.stderr, encoding="utf-8")
    result.check_returncode()
    return sample_classic(image, size)


def compare(reference, actual):
    # Use an edge tolerance for classic raster rounding and report each material
    # in both directions, so missing coverage cannot hide in a larger surface.
    stats = {}
    for m, name in enumerate(MATERIALS, 1):
        expected = {i for i, p in enumerate(reference) if p // 2 == m}
        observed = {i for i, p in enumerate(actual) if p // 2 == m}
        if min(len(expected), len(observed)) < 40:
            stats[name] = {"classic_pixels": len(expected), "native_pixels": len(observed),
                           "error": "material missing"}
            continue
        def agreement(source, target):
            return sum(any(i + dx + dy * 320 in target
                           for dy in (-1, 0, 1) for dx in (-1, 0, 1)
                           if 0 <= i % 320 + dx < 320)
                       for i in source) / len(source)
        stats[name] = {"classic_pixels": len(expected), "native_pixels": len(observed),
                       "material_agreement": min(agreement(expected, observed),
                                                 agreement(observed, expected))}
        if m in (FLOOR, CEILING, WALL):
            # Grid edges must match inside the same material, away from silhouettes.
            interior = [i for i in expected & observed if 2 <= i % 320 < 318
                        and all(i + k in expected and i + k in observed
                                for k in (-2, 2, -640, 640))]
            def grid_agreement(source, target):
                lines = [i for i in interior if source[i] & 1]
                matches = sum(any(target[i + dx + 320 * dy] == source[i]
                                  for dy in (-1, 0, 1) for dx in (-1, 0, 1))
                              for i in lines)
                return matches / len(lines) if lines else 0
            stats[name]["grid_agreement"] = min(grid_agreement(reference, actual),
                                                 grid_agreement(actual, reference))
    return stats


def anchors(pixels, yaw):
    # Sample the floor/wall join in columns that hit the front wall before
    # the side portal. Compare against the analytic v5 camera ray.
    angle = yaw * pi / 1024
    c, s = cos(angle), sin(angle)
    def project(x, y):
        dx, dy = x - EYE[0], y - EYE[1]
        return 160 + 160 * (dy * c - dx * s) / (dx * c + dy * s)

    points = {}
    for x in (72, 112, 152, 192):
        lateral = (x + 0.5 - 160) / 160
        ray_x, ray_y = c - lateral * s, s + lateral * c
        depth = (FRONT - EYE[0]) / ray_x
        if -2980 < EYE[1] + depth * ray_y < PORTAL_Y - 20:
            expected = 100 - 8 * EYE[2] / depth
            rows = [y for y in range(101, 180) if pixels[x + y * 320] // 2 == FLOOR]
            points[f"join-{x}"] = [rows[0] if rows else None, expected]
    for material, x, y, _, _, repeat, tile_size in SPRITES:
        columns = [i % 320 for i, color in enumerate(pixels) if color // 2 == material]
        expected = project(x, y)
        if material == FLOOR_SPRITE:
            # Perspective shifts the midpoint of the projected quad's extent.
            half_size = tile_size * repeat / 8
            corners = [project(x + dx, y + dy) for dx in (-half_size, half_size)
                       for dy in (-half_size, half_size)]
            expected = (min(corners) + max(corners)) / 2
        midpoint = (min(columns) + max(columns) + 1) / 2 if columns else None
        points[MATERIALS[material - 1]] = [midpoint, expected]
    return points


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", type=Path, required=True)
    parser.add_argument("--assets", type=Path, default=DEFAULT_ASSETS)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--timeout", type=int, default=60)
    args = parser.parse_args()
    exe, assets, output = (p.resolve() for p in (args.exe, args.assets, args.output))
    if overlaps(output, assets) or (output.exists() and any(output.iterdir())):
        parser.error("--output must be fresh or empty and separate from the assets")
    cases = [(size, yaw) for size in SIZES for yaw in YAWS]
    with ThreadPoolExecutor(max_workers=4) as pool:
        rasters = dict(zip(cases, pool.map(
            lambda case: render(exe, assets, output, *case, args.timeout), cases)))

    failed = False
    results = {}
    for size in SIZES:
        previous = {}
        for yaw in YAWS:
            actual = rasters[size, yaw]
            surface = compare(rasters[CLASSIC, yaw], actual)
            points = anchors(actual, yaw)
            errors = []
            for name, stats in surface.items():
                if stats.get("material_agreement", 0) < 0.99:
                    errors.append(f"{name} silhouette")
                if stats.get("grid_agreement", 1) < 0.98:
                    errors.append(f"{name} grid")
            motion = {}
            for name, (observed, expected) in points.items():
                if observed is None:
                    errors.append(f"{name} missing rotation anchor")
                    continue
                if abs(observed - expected) > 2:
                    errors.append(f"{name} position")
                if name in previous and previous[name][0] is not None:
                    old_observed, old_expected = previous[name]
                    motion[name] = (observed - old_observed) - (expected - old_expected)
                    if abs(motion[name]) > 2:
                        errors.append(f"{name} rotation")
            previous = points
            name = f"{size[0]}x{size[1]} yaw {yaw:+d}"
            results[name] = {"surfaces": surface, "anchors": points, "motion_error": motion,
                             "errors": errors}
            failed |= bool(errors)
            print(f"{name}: {', '.join(errors) if errors else 'pass'}", flush=True)
    status = "failed" if failed else "complete"
    receipt = {"status": status, "executable": str(exe), "sha256": sha256(exe), "cases": results}
    (output / "summary.json").write_text(json.dumps(receipt, indent=2) + "\n", encoding="utf-8")
    return int(failed)


if __name__ == "__main__":
    raise SystemExit(main())

