"""Capture and verify the live menu and 2D pages at widescreen or 640x400. Requires Pillow."""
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


MENU_PAGES = (
    ("main", 0), ("pause", 50), ("episode", 100), ("user-map", 101), ("skill", 110),
    ("options", 202), ("options-main", 202), ("video", 203), ("keyboard-setup", 204), ("mouse", 205),
    ("controller", 206), ("controller-buttons", 207), ("controller-axes", 208),
    ("configure-keys", 209), ("controller-advanced", 212), ("controller-axis", 213),
    ("game-options", 216), ("game-options-main", 216), ("demos", 120),
    ("display", 214), ("color", 215), ("hud", 217),
    ("load", 300), ("save", 351), ("help", 401), ("ordering", 402),
    ("menu-scores", 403), ("sound", 500), ("overwrite-save", 2000),
)

HUD_SETTINGS = dict(hud_showmapname=0, hud_stats=1, fov=95, hud_statusbarmode=0, hud_scale=96, r_showfps=1)


def probe(request):
    import gdb

    inferior = gdb.selected_inferior()
    directory = Path(request["directory"])
    captures = {}

    def evaluate(expression):
        return gdb.parse_and_eval(expression)

    def call(function, args=""):
        return evaluate(f"{function}({args})")

    def get(name):
        return int(evaluate("lameduke::" + name))

    def put(name, value):
        gdb.execute(f"set variable lameduke::{name} = {value}")

    def emit(scan, down):
        event = bytearray(56)
        struct.pack_into("<IIIB", event, 0, 0x300 if down else 0x301, 0, window, down)
        struct.pack_into("<i", event, 16, scan)
        push(event)

    def mouse_event(kind, *fields):
        event = bytearray(56)
        struct.pack_into("<III", event, 0, kind, 0, window)
        for offset, fmt, value in fields:
            struct.pack_into("<" + fmt, event, offset, value)
        push(event)

    def push(event):
        inferior.write_memory(buffer, event)
        if int(evaluate(f"(int) SDL_PushEvent((void *) {buffer:#x})")) != 1:
            raise RuntimeError("SDL_PushEvent failed")

    def stop_at(function):
        point = gdb.Breakpoint(function, temporary=True, internal=True)
        gdb.execute("continue")
        if point.is_valid():
            raise RuntimeError(f"Exited before {function}")

    def capture(name, draw=None):
        before = set(directory.glob("lameduke*.png"))
        if draw is not None:
            call("lameduke::ld_view_request_screenshot")
            draw()
        elif int(call("videoCaptureScreen", '"lameduke0000.png", 0')) != 0:
            raise RuntimeError(f"Could not capture {name}")
        [path] = set(directory.glob("lameduke*.png")) - before
        path.rename(directory / (name + ".png"))
        captures[name] = name + ".png"

    def poison(index):
        call("videoClearScreen", str(index))

    try:
        gdb.execute("set confirm off")
        gdb.execute("set pagination off")
        if request.get("verify_bindings"):
            gdb.execute("tbreak lameduke::lameduke_run_game")
            gdb.execute("run")
            if (get("KeyboardKeys[0][0]"), get("KeyboardKeys[0][1]")) != (0x42, 0x43):
                raise RuntimeError("The bindings changed after restart")
            if int(call("OSD_GetCols")) != int(evaluate("xdim")) // 8 - 1:
                raise RuntimeError("The engine console font changed after restart")
            for name, value in HUD_SETTINGS.items():
                if get(name) != value:
                    raise RuntimeError(f"{name} did not persist after restart")
            if get("user_defs::auto_run") != 1 or get("cl_autosave") != 0:
                raise RuntimeError("Always Run or Autosave did not persist after restart")
            (directory / "bindings-reloaded.txt").write_text("Move Forward: F8 / F9\n")
            return
        gdb.execute("tbreak lameduke::ld_bonus_frame")
        gdb.execute("run")
        resolution = tuple(request["resolution"])
        if (int(evaluate("xdim")), int(evaluate("ydim"))) != resolution:
            raise RuntimeError(f"The live SDL session did not open at {resolution}")
        if int(evaluate("rendmode")) != request["render_mode"]:
            raise RuntimeError("The requested renderer was unavailable")
        inferior.write_memory(int(evaluate("&screenshot_dir")), directory.as_posix().encode() + b"\0")
        window = int(evaluate("(unsigned) SDL_GetWindowID(sdl2GetWindow())"))
        buffer = int(evaluate("(uintptr_t)(void *) malloc(56)"))
        focus = bytearray(56)
        struct.pack_into("<III", focus, 0, 0x200, 0, window)
        focus[12] = 12  # SDL_WINDOWEVENT_FOCUS_GAINED
        push(focus)

        call("timerSetCallback", "0")
        start = get("totalclock")
        phase = get("hudpulse")
        for frame in range(16):
            put("totalclock", start + frame * 4)
            poison(40 if frame % 2 else 80)
            capture(f"intermission-{frame:02d}", lambda: call("lameduke::ld_bonus_frame", "false"))
            # At every other sample, present extra frames on the same tic.
            if frame % 2:
                for _ in range(3):
                    call("lameduke::ld_bonus_frame", "false")
            if ((get("hudpulse") - phase) & 0xffff) != (frame + 1) * 128:
                raise RuntimeError(f"Extra presentations advanced the intermission at frame {frame}")

        emit(44, True)
        stop_at("lameduke::getinput")
        emit(44, False)
        call("handleevents")
        if int(call("lameduke::ld_savegame_write", "0")) != 1:
            raise RuntimeError("Could not write save slot 0 for menu display")
        save = (directory / "game0000.lds").read_bytes()
        if struct.unpack_from("<I", save, 8)[0] != 3 or save[-64005] != 1 or len(set(save[-64004:-4])) < 8:
            raise RuntimeError("The live save lacks a 320x200 screenshot")
        for sample, color in enumerate((40, 80)):
            poison(color)
            capture(f"entering-{sample}", lambda: call("lameduke::enterlevel", "2"))
            poison(color)
            put("keystatus[0x25]", 1)
            capture(f"logo-{sample}", lambda: call("lameduke::nonsharedkeys"))
        menu_clock = 0
        # A visible mouse pointer is allowed in the margins. Check the pages
        # themselves with the pointer outside the SDL client area.
        gdb.execute("set variable g_mouseInsideWindow = false")
        # Populate long lists through the normal menu builder on hosts without a controller.
        original_buttons = int(evaluate("joystick.numButtons"))
        original_axes = int(evaluate("joystick.numAxes"))
        gdb.execute("set variable joystick.numButtons = 16")
        gdb.execute("set variable joystick.numAxes = 12")
        for name, page in MENU_PAGES:
            attract = page in (0, 120) or name in ("options-main", "game-options-main")
            put("ps[0].gm", 3 if attract else 5)
            if page == 2000:
                call("lameduke::Menu_Change", "351")
            if int(call("lameduke::Menu_Change", str(page))) != 0:
                raise RuntimeError(f"Could not open menu page {name}")
            if page in (300, 351):
                text = evaluate("lameduke::slotNames[0]").string()
                if not text.startswith("0  E1 L1  "):
                    raise RuntimeError(f"Missing native save metadata on {name}: {text}")
                put(("M_LOAD" if page == 300 else "M_SAVE") + ".currentEntry", 0)
            if page == 101:
                files = set()
                node = evaluate("lameduke::M_USERMAP.fnlist.findfiles")
                while int(node):
                    files.add(node["name"].string().lower())
                    node = node["next"]
                if not {"l1.map", "menu-test.map"} <= files:
                    raise RuntimeError("User map browser did not list both data and profile maps")
            for sample, color in enumerate((40, 80)):
                menu_clock += 96 if sample == 0 else 4
                def draw_menu():
                    call("lameduke::ld_draw_live_menus", str(menu_clock))
                    call("lameduke::nextpage")

                poison(color if int(call("lameduke::Menu_Fullscreen")) else 0)
                capture(f"{name}-{sample}", draw_menu)

        if resolution == (2560, 1080):
            put("ps[0].gm", 3)
            call("lameduke::Menu_Change", "0")
            gdb.execute("set variable g_mouseInsideWindow = true")
            gdb.execute("set variable g_mouseAbs.x = 120")
            gdb.execute("set variable g_mouseAbs.y = 540")
            poison(0)
            capture("full-window-pointer", draw_menu)
            gdb.execute("set variable g_mouseInsideWindow = false")

        def tap(scan):
            for down in (True, False):
                emit(scan, down)
                call("handleevents")
                call("lameduke::ld_input_poll")
                call("lameduke::ld_draw_live_menus", str(menu_clock))

        def pointer_frame():
            call("handleevents")
            gdb.execute("set variable g_mouseInsideWindow = true")
            call("lameduke::Menu_PollWheel", "true")
            call("lameduke::ld_input_poll")
            call("lameduke::ld_draw_live_menus", str(menu_clock))

        def move(x, y):
            mouse_event(0x400, (20, "i", x), (24, "i", y))
            pointer_frame()

        def wheel(direction):
            mouse_event(0x403, (20, "i", direction))
            pointer_frame()

        put("ps[0].gm", 3)
        call("lameduke::Menu_Change", "0")
        # The main menu's first row spans logical y 46–61.
        move(resolution[0] // 2, resolution[1] // 4)
        if get("M_MAIN.currentEntry") != 0:
            raise RuntimeError("The absolute pointer missed the first main-menu entry")
        tap(81)  # Keyboard Down should hide the stationary cursor.
        if get("M_MAIN.currentEntry") != 1 or get("totalclock") - get("m_mouselastactivity") < 210:
            raise RuntimeError("Keyboard navigation did not hide the menu pointer")
        move(resolution[0] // 2 + 5, resolution[1] // 4)
        mouse_event(0x401, (16, "B", 1), (17, "B", 1))
        pointer_frame()
        mouse_event(0x402, (16, "B", 1), (17, "B", 0))
        pointer_frame()
        pointer_frame()  # The menu dispatches selection on button release.
        if get("g_currentMenu") != 100:
            raise RuntimeError("The absolute pointer click missed Begin a New Game")
        move(24, resolution[1] - 25)

        for page, menu in ((0, "M_MAIN"), (50, "M_MAIN_INGAME"), (202, "M_OPTIONS")):
            put("ps[0].gm", 3 if page == 0 else 5)
            call("lameduke::Menu_Change", str(page))
            tap(74)
            start_entry = get(f"{menu}.currentEntry")
            wheel(-1)
            if get(f"{menu}.currentEntry") != start_entry + 1:
                raise RuntimeError(f"The wheel did not move to the next entry in {menu}")
            wheel(1)
            if get(f"{menu}.currentEntry") != start_entry:
                raise RuntimeError(f"The wheel did not return to the first entry in {menu}")
        for page, menu in ((209, "M_KEYBOARDKEYS"), (207, "M_JOYSTICKBTNS"),
                           (208, "M_JOYSTICKAXES"), (300, "M_LOAD"), (351, "M_SAVE")):
            call("lameduke::Menu_Change", str(page))
            tap(74)  # Home
            start_entry = get(f"{menu}.currentEntry")
            last_entry = get(f"{menu}.numEntries") - 1
            distance = min(9, last_entry - start_entry)
            for _ in range(distance):
                wheel(-1)
            if distance < 1 or get(f"{menu}.currentEntry") != start_entry + distance:
                raise RuntimeError(f"The wheel did not scroll {menu}")
            entry_bottom = get(f"{menu}.entrylist[{start_entry + distance}]->ybottom")
            if entry_bottom > get(f"{menu}.format->bottomcutoff") and get(f"{menu}.scrollPos") <= 0:
                raise RuntimeError(f"The wheel did not reveal the selected row in {menu}")
            wheel(1)
            if get(f"{menu}.currentEntry") != start_entry + distance - 1:
                raise RuntimeError(f"The wheel did not scroll back in {menu}")
        call("lameduke::Menu_Change", "101")
        put("M_USERMAP.currentList", 1)
        tap(74)
        original_map = int(evaluate("lameduke::M_USERMAP.findhigh[1]"))
        for _ in range(8):
            wheel(-1)
        if int(evaluate("lameduke::M_USERMAP.findhigh[1]")) == original_map or get("M_USERMAP.scrollPos[1]") <= 0:
            raise RuntimeError("The wheel did not scroll the user-map browser")
        call("lameduke::Menu_Change", "403")
        for _ in range(9):
            wheel(-1)
        if get("scoreSelection") != 9:
            raise RuntimeError("The wheel did not scroll high scores")
        call("lameduke::Menu_Change", "215")
        before_gamma = float(evaluate("g_videoGamma"))
        tap(79)  # Right
        if float(evaluate("g_videoGamma")) <= before_gamma:
            raise RuntimeError("Color Correction did not update the shared gamma cvar")
        call("lameduke::Menu_Change", "203")
        put("M_VIDEOSETUP.currentEntry", 4)
        tap(40)
        choice = get("MEOS_FRAMELIMIT.currentEntry")
        wheel(-1)
        if get("MEOS_FRAMELIMIT.currentEntry") != (choice + 1) % get("MEOS_FRAMELIMIT.numOptions"):
            raise RuntimeError("The wheel did not scroll the frame-rate dropdown")
        tap(41)  # Escape the dropdown
        gdb.execute(f"set variable joystick.numButtons = {original_buttons}")
        gdb.execute(f"set variable joystick.numAxes = {original_axes}")
        gdb.execute("set variable g_mouseInsideWindow = false")

        def find_row(row):
            tap(74)  # Home
            for _ in range(row):
                tap(81)  # Down

        # Follow the links as a player would, starting in each Options context.
        put("ps[0].gm", 3)
        call("lameduke::Menu_Change", "202")
        find_row(5)
        tap(40)
        find_row(4)
        tap(40)
        if get("g_currentMenu") != 120:
            raise RuntimeError("Options > Game Options > Demos did not open")
        tap(41)  # Escape to Game Options
        if get("g_currentMenu") != 216:
            raise RuntimeError("Demos did not return to Game Options")
        put("ps[0].gm", 5)
        call("lameduke::Menu_Change", "216")
        find_row(0)
        tap(79)  # Right
        find_row(1)
        tap(80)  # Left
        if get("user_defs::auto_run") != 1 or get("cl_autosave") != 0:
            raise RuntimeError("Always Run or Autosave did not change from Game Options")

        # Present the same world pose after each menu change, including the HUD.
        lockclock = get("lockclock")
        screen_size = get("ps[0].screen_size")
        put("lockclock", 0)  # Keep the new-map title within its display window.
        put("ps[0].screen_size", 0)  # The first screen-size step with a status bar.
        put("ps[0].gm", 4)
        call("lameduke::ld_view_set_ui", "&lameduke::ld_view_player_hud")
        call("lameduke::ld_view_logical_frame", "0")

        def present_world():
            call("lameduke::ld_view_present_interpolated", "0, 65536, 0, -1, false")
            call("lameduke::nextpage")

        capture("hud-live-defaults", present_world)
        put("ps[0].gm", 5)

        def change_hud(name, row, scan):
            find_row(row)
            tap(scan)
            if get(name) != HUD_SETTINGS[name]:
                raise RuntimeError(f"Menu setting {name} did not update")
            put("ps[0].gm", 4)
            capture(f"hud-live-{name}", present_world)
            put("ps[0].gm", 5)

        change_hud("hud_showmapname", 3, 80)
        change_hud("hud_stats", 2, 79)
        call("lameduke::Menu_Change", "203")
        tap(77)  # End goes to Display Setup.
        tap(40)
        if get("g_currentMenu") != 214:
            raise RuntimeError("Video Setup > Display Setup did not open")
        display_menu = get("M_DISPLAY.numEntries")
        change_hud("fov", display_menu - 3, 79)
        tap(77)
        tap(40)
        if get("g_currentMenu") != 217:
            raise RuntimeError("Display Setup > HUD Setup did not open")
        change_hud("hud_statusbarmode", 0, 80)
        change_hud("hud_scale", 1, 80)
        tap(41)
        change_hud("r_showfps", display_menu - 2, 79)
        put("lockclock", lockclock)
        put("ps[0].screen_size", screen_size)

        (directory / "menu-navigation.txt").write_text("Absolute pointer, click, cursor hide and wheel lists verified\n")

        put("ps[0].gm", 5)
        if int(call("OSD_GetCols")) != resolution[0] // 8 - 1:
            raise RuntimeError("The console does not use the engine's 8-pixel font")

        call("lameduke::Menu_Change", "209")
        tap(74)
        for scan in (40, 65, 79, 40, 66):
            tap(scan)
        if (get("KeyboardKeys[0][0]"), get("KeyboardKeys[0][1]")) != (0x42, 0x43):
            raise RuntimeError("The two-column editor failed to bind F8 / F9")
        call("lameduke::CONFIG_WriteSetup")

        put("ps[0].gm", 128)
        stop_at("lameduke::(anonymous namespace)::runQuitScores()")
        put("ps[0].score", 9000000)
        for name in ("name-entry-0", "name-entry-1", "exit-scores-0", "exit-scores-1"):
            if name == "exit-scores-0":
                emit(40, True)
            stop_at("videoClearScreen")
            poison(40 if name.endswith("0") else 80)
            stop_at("lameduke::nextpage")
            capture(name)
            if name == "exit-scores-0":
                emit(40, False)
                call("handleevents")
    finally:
        if inferior.pid:
            gdb.execute("kill")
        if not request.get("verify_bindings"):
            (directory / "captures.json").write_text(json.dumps(captures, indent=2) + "\n")


def main():
    from PIL import Image

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", type=Path, required=True)
    parser.add_argument("--assets", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--resolution", choices=("2560x1080", "2560x1440", "640x400"), default="2560x1080")
    parser.add_argument("--gdb", default="C:/msys64/mingw64/bin/gdb.exe")
    args = parser.parse_args()
    width, height = map(int, args.resolution.split("x"))
    widescreen = args.resolution == "2560x1080"
    for mode, render_mode, depth in (("classic", 0, 8), ("polymost", 3, 32)):
        directory = args.output.resolve() / mode
        directory.mkdir(parents=True)
        shutil.copyfile(args.assets / "L1.MAP", directory / "menu-test.map")
        shutil.copyfile(args.assets / "L1.MAP", directory / "00-WWWWWWWWWWWWWWWWWWWW.map")
        profile = bytearray((args.assets / "USERDEFS.TMP").read_bytes())
        profile[5:7] = b"\0\0"
        (directory / "userdefs.tmp").write_bytes(profile)
        (directory / "lameduke32.cfg").write_text(
            f"[Screen Setup]\nScreenWidth = {width}\nScreenHeight = {height}\nScreenBPP = {depth}\nScreenMode = 0\n"
            "[Sound Setup]\nSoundEnabled = 0\nMusicEnabled = 0\n", encoding="ascii")
        startup = directory / "startup.cfg"
        startup.write_text("ld_keys_classic\nwarp 1 1 2\n", encoding="ascii")
        (directory / "lameduke32_cvars.cfg").write_text('osdscale "1.25"\n', encoding="ascii")
        environment = dict(os.environ, LD_PAGE_CHECK=json.dumps(
            {"directory": str(directory), "render_mode": render_mode, "resolution": [width, height]}),
            SDL_AUDIODRIVER="dummy")
        command = [args.gdb, "-q", "-nx", "-batch", "-ex", f"source {Path(__file__).resolve().as_posix()}",
                   "--args", str(args.port.resolve()), "--data", str(args.assets.resolve()),
                   "--userdir", str(directory), "--no-setup", "--windowed", "--" + mode, "--exec", str(startup)]
        with (directory / "host.log").open("wb") as log:
            subprocess.run(command, env=environment, stdout=log, stderr=subprocess.STDOUT, check=True, timeout=90)
        captures = json.loads((directory / "captures.json").read_text())
        if len(captures) != 25 + int(widescreen) + 2 * len(MENU_PAGES) + len(HUD_SETTINGS):
            raise RuntimeError(f"Incomplete {mode} captures. See {directory / 'host.log'}")
        if not (directory / "menu-navigation.txt").is_file():
            raise RuntimeError(f"Could not verify menu navigation in {mode}. See {directory / 'host.log'}")
        color = None
        pulse_frames = set()
        hud_frames = {}
        for name, filename in captures.items():
            with Image.open(directory / filename) as image:
                if image.size != (width, height):
                    raise RuntimeError(f"Unexpected size for {mode} {name}: {image.size}")
                image = image.convert("RGB")
                if color is None:
                    color = image.getpixel((0, 0))
                if name == "full-window-pointer":
                    if image.crop((60, 480, 180, 600)).getextrema() == tuple((c, c) for c in color):
                        raise RuntimeError(f"No {mode} mouse pointer in the widescreen margin")
                    continue
                if name.startswith("hud-live-"):
                    hud_frames[name] = hashlib.sha256(image.tobytes()).digest()
                    continue
                if widescreen:
                    for left, right in ((0, 560), (2000, 2560)):
                        if image.crop((left, 0, right, 1080)).getextrema() != tuple((c, c) for c in color):
                            raise RuntimeError(f"Uncleared widescreen margin in {mode} {name}")
                if name.startswith("intermission-"):
                    interior = image.crop((560, 0, 2000, 1080)) if widescreen else image
                    pulse_frames.add(hashlib.sha256(interior.tobytes()).digest())
                if name in ("load-0", "save-0"):
                    left = 560 if widescreen else 0
                    canvas = 1440 if widescreen else width
                    preview = image.crop((left + canvas // 12, height * 3 // 8,
                                          left + canvas * 5 // 12, height * 5 // 8))
                    if len(preview.getcolors(preview.width * preview.height)) < 8:
                        raise RuntimeError(f"No screenshot in the {mode} {name} menu")
        if len(pulse_frames) < 6:
            raise RuntimeError(f"Missing visible intermission pulse in {mode}")
        previous = hud_frames["hud-live-defaults"]
        for setting in HUD_SETTINGS:
            picture = hud_frames[f"hud-live-{setting}"]
            if picture == previous:
                raise RuntimeError(f"{mode} {setting} did not change the live frame")
            previous = picture
        environment["LD_PAGE_CHECK"] = json.dumps({"directory": str(directory), "verify_bindings": True})
        with (directory / "bindings-restart.log").open("wb") as log:
            subprocess.run(command[:-2], env=environment, stdout=log, stderr=subprocess.STDOUT, check=True, timeout=30)
        if not (directory / "bindings-reloaded.txt").is_file():
            raise RuntimeError(f"Could not verify persisted bindings in {mode}")
        print(f"{mode}: {len(captures)} captures at {args.resolution}, "
              f"{len(pulse_frames)} pulse shades, save previews, engine console, live HUD and restart settings verified")


if "LD_PAGE_CHECK" in os.environ:
    probe(json.loads(os.environ["LD_PAGE_CHECK"]))
elif __name__ == "__main__":
    sys.exit(main())
