"""Generate the v5 boards and original indexed test tiles."""
import argparse
import os
from pathlib import Path
import shlex
import shutil
import struct
import subprocess


ROOT = Path(__file__).resolve().parents[2]
FIXTURES = ROOT / "tools/lameduke/fixtures/heightmap"
MAPS = ("HM1", "HM2", "HM3")
ART = "TILES007.ART"
FIRST_TILE = 1748


def hill(x, y):
    distance = max(abs(x - 37), abs(y - 32))
    return max(0, 28 - (distance // 3) * 7)


def steps(x, y):
    return (5, 12, 21, 29)[(x // 5 + y // 9) % 4]


def ridge(x, y):
    return 56 if 33 <= x < 47 else 0


def surface(x, y):
    # Large regions and an asymmetric grid make orientation and clipping visible.
    return (80, 84, 88, 92)[(x // 4 + 2 * (y // 4)) % 4] if x % 8 and y % 8 else 67


def make_art():
    tiles = (hill, steps, ridge, surface)
    header = struct.pack("<4i", 1, 1530, FIRST_TILE, FIRST_TILE + len(tiles) - 1)
    # The last tile still has 4096 bytes. Non-square metadata detects renderers
    # that use the tile dimensions in place of the historical 64-byte stride.
    dimensions = struct.pack("<8h", 64, 64, 64, 32, 64, 64, 64, 128)
    return (header + dimensions + bytes(4 * len(tiles))
            + b"".join(bytes(tile(x, y) for x in range(64) for y in range(64)) for tile in tiles))


def unpack_art(raw):
    version, total, first, last = struct.unpack_from("<4i", raw)
    if version != 1 or not 0 <= first <= last < 4096:
        raise ValueError("invalid ART header")
    count = last - first + 1
    sizes = struct.unpack_from(f"<{count * 2}H", raw, 16)
    animations = struct.unpack_from(f"<{count}I", raw, 16 + 4 * count)
    pos = 16 + 8 * count
    tiles = {}
    for i, (width, height, animation) in enumerate(zip(sizes[:count], sizes[count:], animations)):
        end = pos + width * height
        tiles[i + first] = width, height, animation, raw[pos:end]
        pos = end
    if pos != len(raw):
        raise ValueError("invalid ART pixel extent")
    return total, first, last, tiles


def overlay_art(stock, fixture):
    """Insert the fixture into verified empty slots in a private TILES007 copy."""
    total, first, last, tiles = unpack_art(stock)
    _, _, _, replacements = unpack_art(fixture)
    if any(tiles.get(index) != (0, 0, 0, b"") for index in replacements):
        raise ValueError("fixture ART slots are missing or in use")
    tiles.update(replacements)
    ordered = [tiles[index] for index in range(first, last + 1)]
    return (struct.pack("<4i", 1, total, first, last)
            + b"".join(struct.pack("<h", tile[field]) for field in (0, 1) for tile in ordered)
            + b"".join(struct.pack("<I", tile[2]) for tile in ordered)
            + b"".join(tile[3] for tile in ordered))


def stage_assets(assets, destination, name):
    destination.mkdir(parents=True)
    for item in assets.iterdir():
        if item.is_file() and item.suffix.lower() != ".zip" and item.name.upper() not in (ART, "L1.MAP"):
            shutil.copyfile(item, destination / item.name)
    (destination / ART).write_bytes(overlay_art((assets / ART).read_bytes(), (FIXTURES / ART).read_bytes()))
    shutil.copyfile(FIXTURES / f"{name}.MAP", destination / "L1.MAP")
    # Chained VGA and disabled audio/network match the original recording setup.
    setup_path = destination / "SETUP.DAT"
    setup = bytearray(setup_path.read_bytes())
    setup[0] = 1
    setup[1:3] = bytes(2)
    setup[4] = 0
    setup_path.write_bytes(setup)


def build_writer(toolchain, work):
    env = dict(os.environ, PATH=str(toolchain) + os.pathsep + os.environ.get("PATH", ""))
    make = [str(toolchain / "mingw32-make.exe"), "lameduke", "SHELL=cmd.exe", "HAVE_SH=0",
            f"CC={(toolchain / 'gcc.exe').as_posix()}", f"CXX={(toolchain / 'g++.exe').as_posix()}"]
    subprocess.run([*make, "-j8"], cwd=ROOT, env=env, check=True)
    recipe = subprocess.check_output([*make, "-n", "-W", "obj/lameduke/game.o"],
                                     cwd=ROOT, env=env, text=True)
    line = next(line for line in recipe.splitlines() if " -o lameduke32.exe " in line)
    link = shlex.split(line)
    temp = link.index("-save-temps=obj")
    del link[temp:temp + 3]
    obj = work / "heightmap_boards.o"
    exe = work / "heightmap-boards.exe"
    link[link.index("-o") + 1] = str(exe)
    subprocess.run(
        [link[0], "-std=gnu++14", "-funsigned-char", "-DNOASM", "-DRENDERTYPESDL=1",
         "-DSDL_TARGET=2", "-Iplatform/Windows/include", "-Iplatform/Windows/include/SDL2",
         "-Isource/build/include", "-Isource/glad/include",
         "-c", "tools/lameduke/heightmap_boards.cpp", "-o", str(obj)],
        cwd=ROOT, env=env, check=True)
    subprocess.run([*link, "-Wl,--wrap=main", str(obj)], cwd=ROOT, env=env, check=True)
    return exe, env


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--toolchain", type=Path, default=Path("C:/msys64/mingw64/bin"))
    parser.add_argument("--output", type=Path, default=FIXTURES)
    args = parser.parse_args()
    work = ROOT / "obj/lameduke/heightmap-generator"
    work.mkdir(parents=True, exist_ok=True)
    exe, env = build_writer(args.toolchain.resolve(), work)
    args.output.mkdir(parents=True, exist_ok=True)
    maps = [args.output.resolve() / f"{name}.MAP" for name in MAPS]
    subprocess.run([str(exe), *map(str, maps)], env=env, check=True)
    if not all(path.is_file() for path in maps):
        raise RuntimeError("shared writer did not produce all three MAPs")
    (args.output / ART).write_bytes(make_art())


if __name__ == "__main__":
    main()
