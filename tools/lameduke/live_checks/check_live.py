"""Run timed live-input checkpoints in the shared module and native reference.

Use a debug module executable and a reference executable with symbols. Each
inferior opens a live SDL session with a disposable user profile. GDB stops
the real-time sources at the first command and supplies the same PIT pulses
and SDL input to each build. The debugger owns and closes both inferiors.
"""
from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import struct
import subprocess
import sys
import time


def probe(request):
    import gdb

    port = request["port"]
    prefix = "lameduke::" if port else ""
    inferior = gdb.selected_inferior()
    samples = {}

    def evaluate(expression):
        return gdb.parse_and_eval(expression)

    def call(function, args=""):
        return evaluate(f"{function}({args})")

    def get(name):
        return int(evaluate(prefix + name))

    def put(name, value):
        gdb.execute(f"set variable {prefix}{name} = {value}")

    def emit(scan, down):
        event = bytearray(56)
        struct.pack_into("<I", event, 0, 0x300 if down else 0x301)
        event[12] = int(down)
        struct.pack_into("<i", event, 16, scan)
        push(event)

    def push(event):
        struct.pack_into("<I", event, 8, window)
        inferior.write_memory(buffer, event)
        if int(evaluate(f"(int) SDL_PushEvent((void *) {buffer:#x})")) != 1:
            raise RuntimeError("SDL_PushEvent failed")

    def pump():
        call("handleevents" if port else "ld_pump_events")
        if port:
            call("lameduke::ld_input_poll")

    def command():
        call(prefix + "getinput", "0")
        state = [get(name) for name in
                 ("syncvel[0]", "syncsvel[0]", "syncangvel[0]", "synctics", "syncbits[0]")]
        put("lockclock", get("totalclock"))
        return state

    def ticks(count):
        for _ in range(count):
            if port:
                evaluate(f"((void (*)()) {timer:#x})()")
            else:
                call("ld_game_timer_tick")

    def position():
        return [get("ps[0]." + field) for field in ("volume", "level")]

    def ammo():
        return [get("ps[0]." + field) for field in (
            "ammo_amount", "ammo_r_amount", "ammo_h_amount", "ammo_bat_amount", "score"
        )]

    def held_fire():
        # Compare from the same clock, including the weapon clock's low-byte wrap.
        for name, value in (("totalclock", 216), ("lockclock", 216), ("angvel", 0), ("svel", 0), ("vel", 0)):
            put(name, value)
        emit(224, True)  # Left Ctrl in the classic preset.
        pump()
        remaining = []
        for _ in range(57):
            ticks(4)
            call(prefix + "getinput", "0")
            call(prefix + "domovethings")
            remaining.append(get("ps[0].ammo_amount"))
        emit(224, False)
        pump()
        return remaining

    def bonus():
        put("ps[0].gm", 8)
        put("ps[0].level", 1)
        for field, value in (("secret_rooms", 1), ("max_secret_rooms", 2),
                             ("max_squashable", 0), ("actors_killed", 1), ("max_actors_killed", 4)):
            put("ps[0]." + field, value)
        start = 32760  # Cross the old signed-short start clock boundary.
        put("totalclock", start)
        clocks = [0, 240, 244, 480, 484, 720, 724, 2044]
        initial_score = get("ps[0].score")
        def hudpulse():
            return int(evaluate(f"*(short *)&{prefix}hudpulse"))

        initial_pulse = hudpulse()
        scores = []

        def sample(elapsed, record=True):
            pulse = (hudpulse() - initial_pulse) & 0xffff
            expected_pulse = ((elapsed // 4 + 1) * 128) & 0xffff
            if pulse != expected_pulse:
                raise RuntimeError(f"At bonus tic {elapsed}: pulse {pulse}, expected {expected_pulse}")
            score = get("ps[0].score") - initial_score
            expected_score = sum(max(0, (elapsed - threshold) // 4) * points
                                 for threshold, points in ((240, 500000), (480, 50000), (720, 25000)))
            if score != expected_score:
                raise RuntimeError(f"At bonus tic {elapsed}: score {score}, expected {expected_score}")
            if record:
                scores.append(score)

        if port:
            call("lameduke::enterlevel", "4")
            for clock in clocks:
                for elapsed in (clock, clock + 1, clock + 3):
                    put("totalclock", start + elapsed)
                    if not bool(call("lameduke::ld_bonus_frame", "false")):
                        raise RuntimeError(f"Bonus closed early at {elapsed}")
                    sample(elapsed, record=elapsed == clock)
            put("totalclock", start + 2048)
            if bool(call("lameduke::ld_bonus_frame", "false")) or get("ps[0].score") != initial_score + scores[-1]:
                raise RuntimeError("The bonus timer did not end at 2048 without an extra award")
            call("lameduke::dobonus")
            emit(44, True)
            pump()
            confirm = int(call("lameduke::ld_input_keyboard_confirm"))
            closed = not bool(call("lameduke::ld_bonus_frame", str(confirm)))
            if not closed:
                raise RuntimeError("Space did not end the bonus screen")
            call("lameduke::ld_finish_enterlevel", "4")
            emit(44, False)
            pump()
        else:
            class BonusPage(gdb.Breakpoint):
                def stop(self):
                    elapsed = get("totalclock") - start
                    if elapsed in clocks:
                        sample(elapsed)
                    put("totalclock", start + elapsed + 4)
                    return False

            page = BonusPage("nextpage", internal=True)
            call("enterlevel", "4")
            page.delete()
        return scores, position() + ammo()

    def warp(escape, scan):
        # Enter and leave the actual live dispatchers via W and Escape/Enter.
        put("ud.debug", 1)
        put("option[2]", 0)
        emit(26, True)  # W
        if not port:
            pump()
        class ReferenceWarpFrame(gdb.Breakpoint):
            def stop(self):
                caller = gdb.newest_frame().older()
                return caller is not None and caller.name() == "nonsharedkeys"

        modal = (gdb.Breakpoint("lameduke::(anonymous namespace)::drawWarpFrame()") if port
                 else ReferenceWarpFrame("ld_view_present_requested"))
        gdb.execute("continue")
        emit(26, False)
        emit(scan, True)
        if escape:
            emit(75, True)  # PgUp
        pump()
        gdb.execute("continue")
        selection = position()
        modal.delete()
        emit(scan, False)
        if escape:
            emit(75, False)
        confirm = 41 if escape else 40
        emit(confirm, True)
        pump()
        resumed = gdb.Breakpoint(prefix + "getinput")
        gdb.execute("continue")
        resumed.delete()
        state = position() + ammo() + [get("ps[0].posx"), get("ps[0].posy")]
        emit(confirm, False)
        pump()
        put("ud.debug", 0)
        return selection, state

    def scorefile():
        put("ps[0].score", 9000000)
        path = Path(request["result"]).with_name("userdefs.tmp")
        text_events = ((13, b"j"), (12, b"i"), (16, b"m"))
        if port:
            emit(41, True)  # Escape opens the in-game menu.
            menu = gdb.Breakpoint("lameduke::M_DisplayMenus")
            gdb.execute("continue")
            menu.delete()
            emit(41, False)
            emit(20, True)  # Q quits.
            entry = gdb.Breakpoint("lameduke::(anonymous namespace)::runQuitScores()")
            gdb.execute("continue")
            entry.delete()
            emit(20, False)
            for scan, character in text_events:
                emit(scan, True)
                emit_text(character)
                emit(scan, False)
            emit(40, True)
            write = gdb.Breakpoint("lameduke::write_userdefs")
            gdb.execute("continue")
            write.delete()
            gdb.execute("finish")
            return score_payload(path)

        # The reference executable exposes the original score operations but
        # its native bootstrap exits directly from MODE_END. Drive the DOS
        # main's name-entry sequence against those operations.
        row = int(call(prefix + "newscore"))
        for scan, character in text_events:
            emit(scan, True)
            emit_text(character)
            pump()
            call(prefix + "getscorename", str(row))
            emit(scan, False)
            pump()
        emit(40, True)
        pump()
        if not int(call(prefix + "getscorename", str(row))):
            raise RuntimeError("Enter did not accept the score name")
        name = bytes(inferior.read_memory(int(evaluate(f"&{prefix}typemessage")), 31))
        if name.split(b"\0", 1)[0] != b"jim":
            raise RuntimeError(f"Unexpected score name {name!r}")
        inferior.write_memory(int(evaluate(f"&{prefix}score_names[{row}]")), name)
        call(prefix + "write_userdefs")
        return score_payload(path)

    def score_payload(path):
        data = path.read_bytes()
        settings = bytes(inferior.read_memory(int(evaluate(f"&{prefix}ud")), 21))
        if len(data) != 465 or data[:21] != settings:
            raise RuntimeError(f"Unexpected legacy settings header or file extent in {path}")
        return list(data[21:])

    def check_late_frame():
        steps = []

        class Step(gdb.Breakpoint):
            def stop(self):
                steps.append((get("lockclock"), get("synctics")))
                return False

        step = Step("lameduke::domovethings", internal=True)
        draw = gdb.Breakpoint("lameduke::ld_view_present_interpolated", internal=True)
        try:
            # The inferior is paused at the start of a live command.
            time.sleep(1.2)
            gdb.execute("continue")
        finally:
            step.delete()
            draw.delete()
        if (len(steps) < 2 or any(tics != 4 for _, tics in steps)
                or any(right[0] - left[0] != 4 for left, right in zip(steps, steps[1:]))):
            raise RuntimeError(f"Expected fixed catch-up steps after a stalled frame: {steps}")
        print(f"Late frame: {len(steps)} consecutive four-tic updates before the next presentation")

    def emit_text(character):
        text = bytearray(56)
        struct.pack_into("<I", text, 0, 0x303)  # SDL_TEXTINPUT
        text[12:13] = character
        push(text)

    # SDL scancodes for arrows and Right Ctrl, the common classic ramp actions.
    right, up, rctrl = 79, 82, 228
    try:
        gdb.execute("set confirm off")
        gdb.execute("set pagination off")
        initial = gdb.Breakpoint(prefix + ("ld_bonus_frame" if port else "getinput"))
        gdb.execute("run")
        initial.delete()
        window = int(evaluate("(unsigned) SDL_GetWindowID(sdl2GetWindow())"))
        buffer = int(evaluate("(uintptr_t)(void *) malloc(56)"))
        focus = bytearray(56)
        struct.pack_into("<I", focus, 0, 0x200)
        focus[12] = 12  # SDL_WINDOWEVENT_FOCUS_GAINED
        push(focus)
        if port:
            emit(44, True)  # Space dismisses the menu-start bonus screen.
            next_command = gdb.Breakpoint(prefix + "getinput")
            gdb.execute("continue")
            next_command.delete()
        if port:
            call("timerSetCallback", "0")
            timer = int(evaluate("&'lameduke::(anonymous namespace)::liveTimerTick()'"))
            call("lameduke::ld_input_clear")
            call("lameduke::ld_input_set_movement", "true")
        else:
            call("ld_timer_stop")

        samples["new_game"] = position() + ammo()
        emit(44, False)
        pump()
        put("ud.mouse_sensitivity", 128)
        if port:
            put("aimmode", 0)

        classic_keys = {"keypad_plus": 87, "keypad_minus": 86, "page_up": 75, "page_down": 78,
                        "tab": 43, "enter": 40, "keypad_enter": 88}
        samples["classic_command_bits"] = {}
        for label, scan in classic_keys.items():
            emit(scan, True)
            pump()
            ticks(1)
            samples["classic_command_bits"][label] = command()[-1]
            emit(scan, False)
            pump()

        for option in (0, 1):
            put("option[2]", option)
            for name in ("totalclock", "lockclock", "angvel", "svel", "vel"):
                put(name, 0)
            ticks(1)
            emit(up, True)
            pump()
            ticks(2)
            emit(up, False)
            pump()
            ticks(1)
            samples[f"mid_window_{option}"] = command()

            emit(rctrl, True)
            emit(right, True)
            pump()
            ticks(4)
            motion = bytearray(56)
            struct.pack_into("<I", motion, 0, 0x400)
            struct.pack_into("<ii", motion, 28, 12, -5)
            push(motion)
            pump()
            samples[f"strafe_and_mouse_{option}"] = command()

            emit(rctrl, False)
            emit(right, False)
            pump()
            ticks(4)
            samples[f"decay_{option}"] = command()

        samples["held_fire"] = held_fire()
        put("ud.debug", 1)
        call(prefix + "newgame", "0, 0, 1")
        samples["debug_new_game"] = position() + ammo()
        put("ud.debug", 0)
        call(prefix + "newgame", "0, 0, 1")
        samples["bonus_scores"], samples["next_level"] = bonus()
        call("lameduke::ld_input_start" if port else "ld_timer_start_live")
        samples["warp_cancel"] = warp(True, 82)
        samples["warp_confirm"] = warp(False, 81)
        if port:
            check_late_frame()
        else:
            call("ld_timer_stop")
        samples["scorefile"] = scorefile()
    finally:
        if inferior.pid:
            gdb.execute("kill")
        Path(request["result"]).write_text(json.dumps(samples, indent=2) + "\n")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", type=Path, required=True)
    parser.add_argument("--reference", type=Path, required=True)
    parser.add_argument("--assets", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--gdb", default="C:/msys64/mingw64/bin/gdb.exe")
    args = parser.parse_args()
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    assets = args.assets.resolve()
    profile_data = bytearray((assets / "USERDEFS.TMP").read_bytes())
    profile_data[5:7] = b"\0\0"
    results = {}
    for port, exe in ((False, args.reference), (True, args.port)):
        label = "port" if port else "reference"
        profile = output / label
        profile.mkdir(exist_ok=True)
        (profile / "userdefs.tmp").write_bytes(profile_data)
        result = profile / "checkpoints.json"
        request = {"port": port, "result": str(result)}
        environment = dict(os.environ, LD_LIVE_CHECK=json.dumps(request), SDL_AUDIODRIVER="dummy",
                           PYTHONDONTWRITEBYTECODE="1")
        command = [args.gdb, "-q", "-nx", "-batch", "-ex", f"source {Path(__file__).resolve().as_posix()}",
                   "--args", str(exe.resolve()), "--data", str(assets), "--userdir", str(profile)]
        if port:
            settings = profile / "startup.cfg"
            # Match the reference's Shift-to-run input for the command comparisons.
            settings.write_text("ld_keys_classic\ncl_autorun 0\nwarp 1 1 2\n", encoding="ascii")
            command += ["--no-setup", "--windowed", "--classic", "--exec", str(settings)]
        else:
            command += ["--live-test", "--load-map", str(assets / "L1.MAP")]
        with (profile / "host.log").open("wb") as log:
            subprocess.run(command, env=environment, stdout=log, stderr=subprocess.STDOUT,
                           check=True, timeout=40)
        results[label] = json.loads(result.read_text())
        if len(results[label]) != 15:
            raise SystemExit(f"Incomplete {label} checkpoints. See {profile / 'host.log'}")
    for name, reference in results["reference"].items():
        candidate = results["port"][name]
        if name == "scorefile":
            print(f"{name}: {len(candidate)} bytes {'equal' if candidate == reference else 'differ'}")
        elif name == "held_fire" and candidate == reference:
            print(f"{name}: {len(candidate)} fixed steps, {candidate[-1]} rounds remaining, equal")
        else:
            print(f"{name}: {candidate} {'equal' if candidate == reference else f'vs {reference}'}")
    return results["port"] != results["reference"]


if "LD_LIVE_CHECK" in os.environ:
    probe(json.loads(os.environ["LD_LIVE_CHECK"]))
elif __name__ == "__main__":
    sys.exit(main())
