"""Script v5 editor keys, verify saved boards, and play them with -map.

Use symbol-bearing MinGW builds (make with STRIP=) and Python-enabled GDB.
"""
import argparse
import os
from pathlib import Path
import struct
import subprocess

from generate_heightmap_fixtures import stage_assets


class Board:
    def __init__(self, path):
        self.data = path.read_bytes()
        version, = struct.unpack_from("<I", self.data)
        assert version == 5
        self.sectors, offset = self.records(20, 37)
        self.walls, offset = self.records(offset, 35)
        _, offset = self.records(offset, 38)
        self.tail = self.data[offset:]

    def records(self, offset, width):
        count, = struct.unpack_from("<H", self.data, offset)
        offset += 2
        end = offset + count*width
        return [self.data[i:i+width] for i in range(offset, end, width)], end

    def alternate(self, wall):
        return struct.unpack_from("<hh", self.walls[wall], 25)

    def heightmap(self, sector):
        data = self.sectors[sector]
        ceiling, floor = struct.unpack_from("<hh", data, 8)
        return data[26] & 2, ceiling, data[27] & 2, floor

    def check_indices(self):
        owners = {}
        for i, record in enumerate(self.sectors):
            start, count = struct.unpack_from("<HH", record)
            for wall in range(start, start+count):
                assert wall not in owners
                owners[wall] = i
        assert len(owners) == len(self.walls)
        for i, record in enumerate(self.walls):
            point2, = struct.unpack_from("<h", record, 8)
            assert owners[i] == owners[point2]
            target_sector, target_wall = self.alternate(i)
            assert (target_sector, target_wall) == (-1, -1) or owners[target_wall] == target_sector


def fixture(source, destination, numbered_sectors, links):
    data = bytearray(source.read_bytes())
    sectors, = struct.unpack_from("<H", data, 20)
    for i, s in enumerate(numbered_sectors):
        offset = 22+s*37
        struct.pack_into("<hh", data, offset+8, 1750, 1748+i)
        data[offset+26] |= 2
        data[offset+27] |= 2
        struct.pack_into("<h", data, offset+35, i)
    first_wall = 24+sectors*37
    for wall, other_sector, other_wall in links:
        struct.pack_into("<hh", data, first_wall+wall*35+25, other_sector, other_wall)
    for wall, extra in ((0, 1), (4, 1), (59, 0)):
        struct.pack_into("<h", data, first_wall+wall*35+33, extra)
    assert data[-2:] == b"\0\0"
    # Two linked extras entries and an opaque suffix.
    data[-2:] = struct.pack("<H10h", 2, 271, 17, -8, 3, 1, 512, 256, 7, 9, -1) + b"\xa5\x00\xff"
    destination.write_bytes(data)


def launch(gdb, exe, assets, work, case, filename="", move=False):
    script = Path(__file__).with_name("editor_edits_gdb.py").resolve()
    env = dict(os.environ, M32_TEST_CASE=case, M32_TEST_ASSETS=str(assets),
               M32_TEST_MAP=filename, M32_TEST_MOVE=str(int(move)))
    log_path = work / f"{case}.log"
    with log_path.open("wb") as log:
        subprocess.run([gdb, "-q", "-nx", "-batch", exe, "-x", script], cwd=work, env=env,
                       stdout=log, stderr=subprocess.STDOUT, timeout=60, check=True)
    assert b"Editor edit validation passed" in log_path.read_bytes(), log_path


def editor_config(work, renderer=0):
    work.mkdir()
    (work / "lamemapster32.cfg").write_text(
        "forcesetup = 0\nusecwd = 1\nfullscreen = 0\nxdim = 960\nydim = 600\ngrid = 5\n"
        f"bpp = {32 if renderer else 8}\nrendmode = {renderer}\n", encoding="ascii")


def check_topology(paths):
    l1 = paths["l1"]
    before = Board(l1 / "EDIT.MAP")
    draw = Board(l1 / "draw.map")
    assert draw.sectors[:-1] == before.sectors and draw.walls[:-4] == before.walls
    assert draw.heightmap(-1) == (0, 0, 0, 0)
    assert (l1 / "undo.map").read_bytes() == before.data
    assert (l1 / "redo.map").read_bytes() == draw.data

    insert = Board(l1 / "insert.map")
    assert len(insert.walls) == len(draw.walls)+2
    assert [insert.alternate(i) for i in (0, 1, 5, 6)] == [(1, 6), (1, 5), (0, 1), (0, 0)]
    reorder = Board(l1 / "reorder.map")
    assert reorder.walls[0][:8] == insert.walls[2][:8]
    assert reorder.alternate(3) == (1, 6) and reorder.alternate(6) == (0, 3)
    assert reorder.alternate(1968) == (0, 3)
    deleted = Board(l1 / "delete.map")
    assert len(deleted.sectors) == len(reorder.sectors)-1
    assert len(deleted.walls) == len(reorder.walls)-5
    assert all(deleted.alternate(i) == (-1, -1) for i in range(len(deleted.walls)))
    assert deleted.heightmap(0) == before.heightmap(1)
    assert deleted.sectors[0][35:] == before.sectors[1][35:]

    joined = Board(paths["join"] / "join.map")
    assert len(joined.sectors) == len(before.sectors)-1
    assert joined.heightmap(-1) == before.heightmap(0)
    assert joined.alternate(1958) == (len(joined.sectors)-1, len(joined.walls)-6)
    split = Board(paths["split"] / "split.map")
    original = Board(paths["split"] / "EDIT.MAP")
    assert len(split.sectors) == len(original.sectors)+1
    assert split.heightmap(-1) == split.heightmap(-2) == original.heightmap(8)
    assert split.alternate(1871) == (len(split.sectors)-1, 2083)
    assert split.alternate(2082) == (252, 1871)

    maps = [l1 / f"{name}.map" for name in ("draw", "insert", "reorder", "delete")]
    maps += [paths[case] / f"{case}.map" for case in ("join", "split")]
    for path in maps:
        board = Board(path)
        board.check_indices()
        assert board.tail == before.tail
    return maps


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--gdb", default="gdb")
    parser.add_argument("--editor", type=Path, default=Path("lamemapster32.exe"))
    parser.add_argument("--game", type=Path, default=Path("lameduke32.exe"))
    parser.add_argument("--assets", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    args = parser.parse_args()
    output = args.output.resolve()
    output.mkdir(parents=True)
    staged = output / "assets"
    stage_assets(args.assets.resolve(), staged, "HM1")
    paths = {}
    for case, name, sectors, links in (
        ("l1", "L1", (0, 1), ((0, 1, 4), (4, 0, 0))),
        ("join", "L1", (0, 1), ((0, 1, 4), (4, 0, 0), (1966, 0, 1))),
        ("split", "L2", (8, 253), ((57, 253, 1875), (1875, 8, 58))),
    ):
        work = paths[case] = output / case
        editor_config(work)
        fixture(args.assets / f"{name}.MAP", work / "EDIT.MAP", sectors, links)
        launch(args.gdb, args.editor.resolve(), staged, work, case)
    edited = check_topology(paths)
    print("Topology, alternate links, bump maps, extras and undo/redo passed", flush=True)

    for renderer, code in (("classic", 0), ("polymost", 3)):
        work = output / renderer
        editor_config(work, code)
        data = bytearray((staged / "L1.MAP").read_bytes())
        data[49] &= ~2
        (work / "EDIT.MAP").write_bytes(data)
        launch(args.gdb, args.editor.resolve(), staged, work, renderer)
        assert Board(work / "expanded.map").sectors[0][27] == data[49] ^ 8
        assert Board(work / "toggle.map").heightmap(0) == (0, 0, 2, 1748)
        selected = work / "selected.map"
        board = Board(selected)
        assert board.heightmap(0) == (0, 0, 2, 1749)
        assert board.sectors[0][6:8] == data[28:30]  # Surface texture.
        assert (work / "undo.map").read_bytes() == (work / "toggle.map").read_bytes()
        assert (work / "redo.map").read_bytes() == board.data
        edited.append(selected)
        print(f"{renderer}: Alt+G, Alt+V, E, undo/redo and screenshots passed", flush=True)

    for path in edited:
        work = path.parent / path.stem
        work.mkdir()
        subprocess.run([args.editor.resolve(), "--roundtrip", path, "reloaded.map", "moved.map", "restored.map"],
                       cwd=work, timeout=30, check=True)
        assert (work / "reloaded.map").read_bytes() == path.read_bytes()
        launch(args.gdb, args.game.resolve(), staged, work, "game", path.as_posix(), move=path.stem == "reorder")
        print(f"{path.parent.name}/{path.name}: editor reload and game -map passed", flush=True)


if __name__ == "__main__":
    main()
