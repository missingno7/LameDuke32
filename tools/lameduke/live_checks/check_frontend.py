"""Verify frontend save slots, weapon cycling, cheats and demo actions in a live SDL session."""
from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import struct
import subprocess


def probe(profile):
    import gdb

    inferior = gdb.selected_inferior()

    def evaluate(expression):
        return gdb.parse_and_eval(expression)

    def get(symbol):
        return int(evaluate("lameduke::" + symbol))

    def put(symbol, value):
        gdb.execute(f"set variable lameduke::{symbol} = {value}")

    def stop(function, launch=False):
        point = gdb.Breakpoint(f"lameduke::{function}", temporary=True, internal=True)
        gdb.execute("run" if launch else "continue")
        if point.is_valid():
            raise RuntimeError(f"Exited before {function}")

    def event(kind, fields):
        data = bytearray(56)
        struct.pack_into("<III", data, 0, kind, 0, window)
        for offset, fmt, value in fields:
            struct.pack_into("<" + fmt, data, offset, value)
        inferior.write_memory(buffer, data)
        if int(evaluate(f"(int) SDL_PushEvent((void *) {buffer:#x})")) != 1:
            raise RuntimeError("Could not inject an SDL event")

    def key(scan, down):
        event(0x300 if down else 0x301, [(12, "B", down), (16, "i", scan)])

    def dispatch(text):
        evaluate(f'OSD_Dispatch("{text}", false)')

    def select_demo(entry):
        put("ps[0].gm", 3)
        evaluate("lameduke::Menu_Change(216)")
        evaluate("lameduke::Menu_RunInput_EntryLink_Activate(&lameduke::ME_GAME_DEMOS)")
        assert get("g_currentMenu") == 120
        evaluate(f"lameduke::Menu_RunInput_EntryLink_Activate(&lameduke::{entry})")

    try:
        gdb.execute("set confirm off")
        gdb.execute("set pagination off")
        stop("ld_bonus_frame", launch=True)
        window = int(evaluate("(unsigned) SDL_GetWindowID(sdl2GetWindow())"))
        buffer = int(evaluate("(uintptr_t)(void *) malloc(56)"))
        event(0x200, [(12, "B", 12)])
        key(44, True)  # Space, dismiss the intermission.
        stop("ld_savegame_write")
        assert int(evaluate("slot")) == 9
        initial_health = get("ps[0].health")
        stop("ld_input_sample")
        key(44, False)
        assert (profile / "game0009.lds").is_file()

        key(63, True)  # F6
        stop("ld_savegame_write")
        assert int(evaluate("slot")) == 8
        put("ps[0].health", 42)
        stop("ld_input_sample")
        key(63, False)
        assert (profile / "game0008.lds").is_file()
        put("ps[0].health", 5)
        key(66, True)  # F9
        stop("ld_savegame_read")
        assert int(evaluate("slot")) == 8
        gdb.execute("finish")
        key(66, False)
        assert get("ps[0].health") == 42
        assert int(evaluate("lameduke::ld_savegame_read(9)")) == 1
        assert get("ps[0].health") == initial_health

        dispatch("give all")
        assert all(get(f"ps[0].gotweapon[{i}]") and get(f"ps[0].inventory[{i}]") for i in range(5))
        assert get("ps[0].ammo_amount") == 99 and get("ps[0].shield_amount") == 32
        dispatch("god")
        put("ps[0].health", 3)
        evaluate("lameduke::ld_cheat_refresh_god()")
        assert get("ps[0].health") == initial_health
        dispatch("god")
        dispatch("noclip")
        assert int(evaluate("lameduke::ld_cheat_noclip()")) == 1
        dispatch("noclip")

        stop("ld_input_sample")
        put("ps[0].current_weapon", 191)
        put("ps[0].weapon_pos", 6)
        put("ps[0].interface_toggle_flag", 0)
        key(52, True)  # Apostrophe, next weapon.
        evaluate("handleevents()")
        evaluate("lameduke::ld_input_poll()")
        stop("processinput")
        assert (get("syncbits[0]") & 0x1F00) == 0x400 and get("ps[0].current_weapon") == 389
        key(52, False)
        event(0x200, [(12, "B", 10)])  # Mouse entered the window.
        event(0x403, [(20, "i", 1)])  # Wheel up, previous weapon.
        stop("ld_input_sample")
        put("ps[0].weapon_pos", 6)
        put("ps[0].interface_toggle_flag", 0)
        stop("processinput")
        assert (get("syncbits[0]") & 0x1F00) == 0x200 and get("ps[0].current_weapon") == 191, (
            get("syncbits[0]"), get("ps[0].current_weapon"), int(evaluate("g_mouseBits")))

        previous = profile / "recorded.dmo"
        if not previous.exists():
            previous.write_bytes(b"existing recording")
        previous_bytes = previous.read_bytes()
        old_recordings = set(profile.glob("recorded-*.dmo"))
        select_demo("ME_DEMO_RECORD")
        assert get("g_currentMenu") == 100
        dispatch("recorddemo MYDEMO_7.DMO")
        evaluate("lameduke::ld_game_start(0, 0, 1)")
        stop("ld_bonus_frame")
        key(44, True)
        stop("ld_demo_before_tick")
        key(44, False)
        assert get("recstat") == 1
        put("ps[0].ammo_amount", 7)
        ammo = get("ps[0].ammo_amount")
        dispatch("give ammo")
        assert get("ps[0].ammo_amount") == ammo
        stop("ld_demo_before_tick")
        stop("ld_demo_before_tick")
        dispatch("stopdemo")
        [recording] = set(profile.glob("recorded-*.dmo")) - old_recordings
        data = recording.read_bytes()
        rows = struct.unpack_from("<I", data, 3)[0]
        assert data[:3] == b"\0\0\1" and rows > 1 and len(data) == 7 + 8 * rows
        assert previous.read_bytes() == previous_bytes and not (profile / "MYDEMO_7.DMO").exists()

        select_demo("ME_DEMO_PLAY[7]")
        stop("ld_load_attract_demo")
        assert int(evaluate("slot")) == 7
        gdb.execute("finish")
        assert get("recstat") == 2
        (profile / "result.json").write_text(json.dumps({
            "slots": ["autosave", "quicksave", "quickload"],
            "cycle": ["apostrophe next", "wheel up previous"],
            "cheats": ["give all", "god", "noclip", "rejected during recording"],
            "demo": {"recorded_file": recording.name, "rows": rows, "played_shipped_demo": 7},
        }, indent=2) + "\n")
    finally:
        if inferior.pid:
            gdb.execute("kill")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", type=Path, required=True)
    parser.add_argument("--assets", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--gdb", default="C:/msys64/mingw64/bin/gdb.exe")
    args = parser.parse_args()
    profile = args.output.resolve()
    profile.mkdir(parents=True, exist_ok=True)
    receipt = profile / "result.json"
    receipt.unlink(missing_ok=True)
    startup = profile / "startup.cfg"
    startup.write_text("warp 1 1 2\n", encoding="ascii")
    env = dict(os.environ, LD_FRONTEND_CHECK=str(profile), SDL_AUDIODRIVER="dummy")
    command = [args.gdb, "-q", "-nx", "-batch", "-ex", f"source {Path(__file__).resolve().as_posix()}",
               "--args", str(args.port.resolve()), "--data", str(args.assets.resolve()),
               "--userdir", str(profile), "--no-setup", "--windowed", "--classic", "--exec", str(startup)]
    with (profile / "host.log").open("wb") as log:
        subprocess.run(command, env=env, stdout=log, stderr=subprocess.STDOUT, timeout=60, check=True)
    if not receipt.is_file():
        raise RuntimeError(f"Incomplete frontend probe. See {profile / 'host.log'}")
    print(receipt.read_text())


if "LD_FRONTEND_CHECK" in os.environ:
    probe(Path(os.environ["LD_FRONTEND_CHECK"]))
elif __name__ == "__main__":
    main()
