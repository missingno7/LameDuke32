"""Drive the editor's frame/key handlers and the game's live loop from GDB."""
import os
from pathlib import Path
import struct
import traceback

import gdb


def value(symbol, kind="int", offset=0):
    return int(gdb.parse_and_eval(f"*({kind}*)((char*)&'{symbol}'+{offset})"))


def assign(symbol, data, kind="int", offset=0):
    gdb.execute(f"set {{{kind}}} ((char*)&'{symbol}'+{offset}) = {data}")


def advance(frames=1):
    for _ in range(frames):
        gdb.execute("continue", to_string=True)
        assert gdb.selected_inferior().pid, "The application exited during the test"


def key_state(scans, pressed):
    for scan in scans:
        assign("keystatus", int(pressed), "char", scan)


def press(*scans):
    key_state(scans, True)
    advance()
    key_state(scans, False)
    advance(4)  # Let Mapster commit the undo revision after releasing the keys.


def cursor(x, y):
    assign("g_mouseAbs", x)
    assign("g_mouseAbs", y, offset=4)
    assign("g_mouseLockedToWindow", 0)


def world_cursor(x, y):
    zoom = value("zoom")
    cursor(value("halfxdim16") + (x-value("pos"))*zoom//16384,
           value("midydim16") + (y-value("pos", offset=4))*zoom//16384)
    advance(3)


def camera(x, y):
    assign("pos", x)
    assign("pos", y, offset=4)
    advance(2)


def check_heightmap_cache(path):
    data = path.read_bytes()
    count, = struct.unpack_from("<H", data, 20)
    sectors = [22+i*37 for i in range(count)]
    expected = [struct.unpack_from("<h", data, s+10)[0] if data[s+27] & 2 else -1 for s in sectors]
    address = int(gdb.parse_and_eval("(unsigned long long)&sectorheightmaptile"))
    raw = gdb.selected_inferior().read_memory(address, 2*count)
    assert tuple(expected) == struct.unpack(f"<{count}h", raw)


def save(name):
    assert int(gdb.parse_and_eval(f'((char*(*)(const char*, int)) &SaveBoard)("{name}.map",0)')), name
    check_heightmap_cache(Path(name + ".map"))


def screenshot(name):
    gdb.parse_and_eval(f'((int(*)(const char*,char)) &\'videoCaptureScreen(char const*, char)\')("{name}xxxx.png",0)')


def topology(case):
    press(0x9c)  # Keypad Enter
    assert value("qsetmode") != 200
    assign("grid", 6)
    assign("autogrid", 0)
    assign("gridlock", 1)

    if case == "l1":
        camera(73728, 53248)
        for point in ((73728, 53248), (74752, 53248), (74752, 54272), (73728, 54272), (73728, 53248)):
            world_cursor(*point)
            press(0x39)  # Space
        save("draw")
        press(0x1d, 0x2c)  # Ctrl+Z
        save("undo")
        press(0x1d, 0x2a, 0x2c)  # Ctrl+Shift+Z
        save("redo")

        camera(40960, 32768)
        world_cursor(41216, 32768)
        press(0xd2)  # Insert on a red wall
        save("insert")
        world_cursor(41088, 33792)
        press(0x38, 0x21)  # Alt+F
        save("reorder")
        world_cursor(41104, 32512)
        press(0x9d, 0xd3)  # Right Ctrl+Delete
        save("delete")
    elif case == "join":
        camera(41216, 32768)
        for point in ((41088, 32768), (41472, 32768)):
            world_cursor(*point)
            press(0x24)  # J
        save("join")
    elif case == "split":
        camera(29184, 2560)
        for point in ((28672, 2048), (29696, 3072)):
            world_cursor(*point)
            press(0x39)
        save("split")


def heightmap(renderer):
    assert value("rendmode") == renderer
    assign("horiz", -50)
    cursor(480, 535)
    advance(2)
    assert value("searchstat", "short") == 2  # Aimed at the floor.
    press(0x12)  # E
    save("expanded")
    press(0x38, 0x22)  # Alt+G
    save("toggle")
    screenshot("groudraw")

    # Stop inside the real picker, after its first render and before input.
    events = gdb.Breakpoint("handleevents", internal=True)
    def picker_frame():
        for _ in range(16):
            advance()
            caller = gdb.newest_frame().older()
            if caller and (caller.name() or "").startswith("editorGetTile"):
                return
        raise AssertionError("Alt+V did not enter the tile picker")

    key_state((0x38, 0x2f), True)
    picker_frame()
    key_state((0x38, 0x2f), False)
    # GDB sessions can run without a foreground desktop. Position the pointer
    # over tile 1749 in the first row of the picker instead of warping it.
    for _ in range(3):
        cursor(608, 32)
        picker_frame()
    screenshot("picker")
    key_state((0x1c,), True)  # Enter confirms the tile.
    events.delete()
    advance(2)
    key_state((0x1c,), False)
    advance(4)
    save("selected")
    screenshot("preview")
    press(0x1d, 0x2c)
    save("undo")
    press(0x1d, 0x2a, 0x2c)
    save("redo")


def game(assets, filename, move):
    gdb.Breakpoint("lameduke::domovethings()", internal=True)
    gdb.execute(f'run --no-setup --windowed --classic --debug --data "{assets}" --userdir user -map "{filename}"')
    assert gdb.selected_inferior().pid
    advance(4)
    assert value("numsectors", "short") > 0
    check_heightmap_cache(Path(filename))
    if move:
        player = int(gdb.parse_and_eval("(unsigned long long)&'lameduke::ps'"))
        inferior = gdb.selected_inferior()

        def xy():
            return struct.unpack("<ii", bytes(inferior.read_memory(player + 10, 8)))

        before = xy()
        assign("appactive", 1, "char")
        event = int(gdb.parse_and_eval("(unsigned long long)((void*(*)(size_t))&malloc)(56)"))
        for scancode in (82, 26):  # Up and W cover both key profiles.
            raw = bytearray(56)
            struct.pack_into("<I", raw, 0, 0x300)  # SDL_KEYDOWN
            raw[12] = 1
            struct.pack_into("<i", raw, 16, scancode)
            inferior.write_memory(event, raw)
            assert int(gdb.parse_and_eval(f"((int(*)(void*))&SDL_PushEvent)((void*){event})")) == 1
        advance(20)
        assert before != xy(), (before, xy())
        print(f"Player moved from {before} to {xy()}")
    advance(4)


def main():
    gdb.execute("set confirm off")
    gdb.execute("set pagination off")
    gdb.execute("set print thread-events off")
    case = os.environ["M32_TEST_CASE"]
    assets = Path(os.environ["M32_TEST_ASSETS"]).as_posix()
    if case == "game":
        game(assets, os.environ["M32_TEST_MAP"], os.environ["M32_TEST_MOVE"] == "1")
    else:
        gdb.Breakpoint("Keys2d3d()", internal=True)
        gdb.execute(f'run --data "{assets}" EDIT.MAP')
        assert gdb.selected_inferior().pid
        if case in ("classic", "polymost"):
            heightmap(0 if case == "classic" else 3)
        else:
            topology(case)
    print("Editor edit validation passed")


try:
    main()
except Exception:
    traceback.print_exc()
    if gdb.selected_inferior().pid:
        gdb.execute("kill")
    gdb.execute("quit 1")
else:
    gdb.execute("kill")
