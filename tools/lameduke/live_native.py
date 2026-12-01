"""GDB-side adapter for live_diff.py. Runs inside Python-enabled MinGW GDB."""
from __future__ import annotations

import json
import os
from pathlib import Path
import struct
import sys

import gdb

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parent))
from live_diff import CLOCK_HZ, KEYS, canonical_world, matches, state_fields, write_json


WORLD_BUFFERS = (("sprite", 38 * 4096), ("sector", 37 * 1024), ("wall", 35 * 8192),
                 ("sector_heads", 2 * 1025), ("status_heads", 2 * 1025),
                 ("sector_prev", 2 * 4096), ("sector_next", 2 * 4096))
SHARED_GLOBALS = {"numsectors", "numwalls"}


class Observation(gdb.Breakpoint):
    def __init__(self, symbol, label, hits):
        super().__init__(symbol, internal=True)
        self.label = label
        self.hits = hits
        self.silent = True

    def stop(self):
        self.hits.append(self.label)
        return True


class ReturnObservation(gdb.FinishBreakpoint):
    def __init__(self, hits):
        super().__init__(gdb.newest_frame(), internal=True)
        self.hits = hits
        self.silent = True

    def stop(self):
        self.hits.append("resetplayer_return")
        return True


def sdl_events(event, port=False):
    """Return each SDL2 event with its offset in logical 120 Hz tics."""
    data = bytearray(56)
    if "scan" in event:
        _, sdl_scan = KEYS[int(event.get("port_scan", event["scan"]) if port else event["scan"], 16)]
        down = event.get("state", "down") == "down"
        # SDL_KeyboardEvent.type, state, and keysym.scancode.
        struct.pack_into("<I", data, 0, 0x300 if down else 0x301)
        data[12] = int(down)
        struct.pack_into("<i", data, 16, sdl_scan)
    elif "mouse" in event:
        struct.pack_into("<I", data, 0, 0x400)
        struct.pack_into("<ii", data, 28, *event["mouse"])
    else:
        down = event.get("state", "down") == "down"
        struct.pack_into("<I", data, 0, 0x401 if down else 0x402)
        data[16:19] = bytes(((1, 3, 2)[event["button"]], int(down), 1))
    yield 0, data
    if "tap_ms" in event:
        release = {**event, "state": "up"}
        del release["tap_ms"]
        yield ms_ticks(event["tap_ms"]), next(sdl_events(release, port))[1]


def ms_ticks(ms):
    return (ms * CLOCK_HZ + 999) // 1000


def phase_matches(phase, fields, context):
    site = phase.get("native_site", "bonus" if phase.get("dos_site") == "dobonus" else "input")
    return site == context["site"] and matches(phase.get("when", {}), fields, context)


class Session:
    def __init__(self, port):
        self.port = port
        self.process = gdb.selected_inferior()
        self.addresses = {}
        self.projected = {}
        self.event_buffer = None
        self.window_id = None
        self.synthetic_focus = False

    def malloc(self, size):
        address = int(gdb.parse_and_eval(f"(uintptr_t)(void *) malloc({size})"))
        if not address:
            raise RuntimeError(f"inferior could not allocate {size} bytes")
        return address

    def read_at(self, address, size):
        return bytes(self.process.read_memory(address, size)) if size else b""

    def read(self, name, size, offset=0):
        if name not in self.addresses:
            symbol = f"lameduke::{name}" if self.port and name not in SHARED_GLOBALS else name
            self.addresses[name] = int(gdb.parse_and_eval(f"(void *)&{symbol}"))
        return self.read_at(self.addresses[name] + offset, size)

    def world(self, archive):
        if not self.port:
            return canonical_world(self.read, archive)
        if not self.projected:
            address = self.malloc(sum(size for _, size in WORLD_BUFFERS))
            for name, size in WORLD_BUFFERS:
                self.projected[name] = address
                address += size
        arguments = ", ".join(
            f"({'unsigned char' if i < 3 else 'short'} *) {self.projected[name]:#x}"
            for i, (name, _) in enumerate(WORLD_BUFFERS))
        gdb.parse_and_eval(f"lameduke::encodeWorld({arguments})")

        def read(name, size):
            if name in self.projected:
                return self.read_at(self.projected[name], size)
            return self.read(name, size)

        return canonical_world(read, archive)

    def push(self, payload):
        if self.event_buffer is None:
            self.event_buffer = self.malloc(56)
            self.window_id = int(gdb.parse_and_eval("(unsigned) SDL_GetWindowID(sdl2GetWindow())"))
            focused = int(gdb.parse_and_eval(
                "(unsigned) SDL_GetWindowID((void *) SDL_GetKeyboardFocus())"))
            if self.window_id and focused != self.window_id:
                # Automation hosts can launch the game off the foreground desktop.
                # Exercise the frontend's normal focus-gained handling in that case.
                focus_event = bytearray(56)
                struct.pack_into("<I", focus_event, 0, 0x200)
                focus_event[12] = 12  # SDL_WINDOWEVENT_FOCUS_GAINED
                self.synthetic_focus = True
                self.push(focus_event)
        if not self.window_id:
            raise RuntimeError("could not find the live SDL window")
        struct.pack_into("<I", payload, 8, self.window_id)
        self.process.write_memory(self.event_buffer, payload)
        pushed = int(gdb.parse_and_eval(f"(int) SDL_PushEvent((void *) {self.event_buffer:#x})"))
        if pushed != 1:
            raise RuntimeError(f"SDL_PushEvent returned {pushed}")

    def push_input(self, payload, event):
        cursor = event.get("port_cursor") if self.port else None
        if cursor is not None and payload[17] == 1:  # pressed button
            width = int(gdb.parse_and_eval("xres"))
            height = int(gdb.parse_and_eval("yres"))
            canvas = min(width, height * 4 // 3)
            enter = bytearray(56)
            struct.pack_into("<I", enter, 0, 0x200)
            enter[12] = 10  # SDL_WINDOWEVENT_ENTER
            self.push(enter)
            motion = bytearray(56)
            struct.pack_into("<I", motion, 0, 0x400)
            struct.pack_into("<ii", motion, 20, (width - canvas) // 2 + cursor[0] * canvas // 320,
                             cursor[1] * height // 200)
            self.push(motion)
        self.push(payload)


def observe(request):
    port = request["backend"] == "port"
    phases = request["scenario"]["phases"]
    phase_events = {phase["name"]: phase.get("events", []) for phase in phases}
    response = Path(request["response"])
    result = {}
    hits = []
    prefix = "lameduke::" if port else ""
    probes = [Observation(prefix + "ld_live_script_input", "input", hits),
              Observation(prefix + "dobonus", "bonus", hits)]
    if any(phase.get("native_site") == "resetplayer" for phase in phases):
        probes.append(Observation("resetplayer", "resetplayer", hits))
    session = Session(port)
    phase_index = 0
    anchor = None
    events = []
    pending = []
    bonus = 0
    transient = {"gm": 0}
    try:
        entry = "lameduke::G_Init" if port else "ld_game_init"
        gdb.execute(f"tbreak {entry}")
        gdb.execute("run")
        gdb.execute(f"set variable {prefix}ld_live_script_enabled = 1")
        while phase_index < len(phases):
            hits.clear()
            gdb.execute("continue")
            if not hits:
                raise RuntimeError("native live process stopped outside the observation hooks")
            now = struct.unpack("<I", session.read("ld_live_script_time", 4))[0]
            if now > ms_ticks(request["scenario"]["duration_ms"] + 10000):
                raise RuntimeError(f"timed out waiting for {phases[phase_index]['name']}; last state {transient}")

            fields, context = state_fields(session.read)
            # The first visit is an intermission entry. Native bonus drawing
            # may continue several frames with gm equal to the old world.
            if hits[-1] == "bonus":
                bonus = 1
            elif fields["gm"] == 4 and context["recstat"] == 0:
                bonus = 0
            context.update({"bonus": bonus, "site": hits[-1], "script_tick": now})
            transient = {**fields, **context}
            if hits[-1] == "input":
                for due, prior_name, ordinal, target, payload in list(pending):
                    if now >= due:
                        session.push_input(payload, phase_events[prior_name][ordinal])
                        result[prior_name]["injected"].append(injection(context, ordinal, target))
                        pending.remove((due, prior_name, ordinal, target, payload))
            phase = phases[phase_index]
            if (anchor is not None and hits[-1] != "input" and phase_index + 1 < len(phases)
                    and phase_matches(phases[phase_index + 1], fields, context)):
                # An update can enter intermission before its held input is
                # released. Keep those edges on the scripted clock.
                pending.extend((anchor[0] + target, phase["name"], ordinal, target, payload)
                               for target, ordinal, _, payload in events)
                phase_index += 1
                phase = phases[phase_index]
                anchor = None
            name = phase["name"]
            if anchor is None:
                if not phase_matches(phase, fields, context):
                    continue
                if hits[-1] == "resetplayer":
                    ReturnObservation(hits)
                anchor = (now, context["lockclock"], fields["gm"] == 4 and context["recstat"] == 0)
                events = sorted(
                    (event.get("ticks", ms_ticks(event.get("ms", 0))) + delay, ordinal, delay, payload)
                    for ordinal, event in enumerate(phase.get("events", []))
                    for delay, payload in sdl_events(event, port)
                )
                player = struct.unpack("<h", session.read("myconnectindex", 2))[0]
                result[name] = {"fields": fields, "context": context, "matched": True,
                                "player_record": session.read("ps", 176, player * 176).hex(),
                                "world": session.world(response.parent / f"{name}.world.gz"),
                                "injected": []}
                write_json(response, result)
            if hits[-1] != "input" and events:
                continue
            elapsed_ticks = now - anchor[0]
            if anchor[2] and fields["gm"] == 4 and context["lockclock"] >= anchor[1]:
                elapsed_ticks = context["lockclock"] - anchor[1]
            delivered = 0
            for target, ordinal, _, payload in events:
                if elapsed_ticks < target:
                    break
                session.push_input(payload, phase["events"][ordinal])
                delivered += 1
                result[name]["injected"].append(injection(context, ordinal, target))
            del events[:delivered]
            wait = max(ms_ticks(phase.get("wait_ms", 0)), phase.get("wait_ticks", 0))
            if elapsed_ticks >= wait and all(delay for _, _, delay, _ in events):
                # The menu can enter the next mode on key-down. Observe that
                # entry immediately, while still delivering the later release.
                pending.extend((now + target - elapsed_ticks, name, ordinal, target, payload)
                               for target, ordinal, _, payload in events)
                phase_index += 1
                anchor = None
                write_json(response, result)
    except (RuntimeError, ValueError, gdb.error) as error:
        if phase_index < len(phases):
            result[phases[phase_index]["name"]] = {"error": str(error), "last_state": transient}
        print(f"Live differential: {error}")
    finally:
        write_json(response, result)
        if session.process.pid:
            gdb.execute("kill")
        for probe in probes:
            probe.delete()


def injection(context, ordinal, target):
    return {name: context[name] for name in ("script_tick", "clock", "lockclock")} | {
        "event": ordinal, "offset_ticks": target,
    }


gdb.execute("set pagination off")
gdb.execute("set confirm off")
gdb.execute("set print thread-events off")
observe(json.loads(Path(os.environ["LAMEDUKE_LIVE_REQUEST"]).read_text()))
