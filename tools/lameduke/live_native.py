"""GDB-side adapter for live_diff.py. Runs inside Python-enabled MinGW GDB."""
from __future__ import annotations

import json
import os
from pathlib import Path
import struct
import sys
import time

import gdb

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parent))
from live_diff import CLOCK_HZ, KEYS, canonical_world, matches, state_fields, time_offset, write_json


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


def sdl_events(event):
    """Return a timestamp offset and each SDL2 event in its 56-byte ABI."""
    data = bytearray(56)
    if "scan" in event:
        _, sdl_scan = KEYS[int(event["scan"], 16)]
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
        yield event["tap_ms"], next(sdl_events(release))[1]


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


def observe(request):
    port = request["backend"] == "port"
    phases = request["scenario"]["phases"]
    response = Path(request["response"])
    result = {}
    hits = []
    probes = [Observation("handleevents" if port else "ld_pump_events", "pump", hits),
              Observation("lameduke::dobonus" if port else "dobonus", "bonus", hits)]
    if any(phase.get("native_site") == "resetplayer" for phase in phases):
        probes.append(Observation("resetplayer", "resetplayer", hits))
    session = Session(port)
    phase_index = 0
    anchor = None
    events = []
    pressed_at = {}
    last_edge = None
    bonus = 0
    wall_origin = None
    deadline = None
    transient = {"gm": 0}
    resume = "run"
    try:
        while phase_index < len(phases):
            hits.clear()
            gdb.execute(resume)
            resume = "continue"
            if not hits:
                raise RuntimeError("native live process stopped outside the observation hooks")
            now = time.monotonic()
            if wall_origin is None:
                wall_origin = now
                deadline = now + request["scenario"]["duration_ms"] / 1000 + 15
            if now > deadline:
                raise RuntimeError(f"timed out waiting for {phases[phase_index]['name']}; last state {transient}")

            fields, context = state_fields(session.read)
            # The first visit is an intermission entry. Native bonus drawing
            # may continue several frames with gm equal to the old world.
            if hits[-1] == "bonus":
                bonus = 1
            elif fields["gm"] == 4 and context["recstat"] == 0:
                bonus = 0
            context.update({"bonus": bonus, "site": hits[-1], "ms": round((now - wall_origin) * 1000, 3)})
            transient = {**fields, **context}
            phase = phases[phase_index]
            name = phase["name"]
            if anchor is None:
                if (phase.get("native_site", hits[-1]) != hits[-1]
                        or not matches(phase.get("when", {}), fields, context)):
                    continue
                if hits[-1] == "resetplayer":
                    ReturnObservation(hits)
                anchor = (now, context["clock"])
                events = sorted(
                    (time_offset(event) + delay, ordinal, event.get("ms"), event.get("ticks"), delay, payload)
                    for ordinal, event in enumerate(phase.get("events", []))
                    for delay, payload in sdl_events(event)
                )
                pressed_at.clear()
                last_edge = None
                result[name] = {"fields": fields, "context": context, "matched": True,
                                "world": session.world(response.parent / f"{name}.world.gz"),
                                "injected": []}
                write_json(response, result)
            if hits[-1] != "pump" and events:
                continue
            wall_elapsed = now - anchor[0]
            elapsed_ticks = (context["clock"] - anchor[1]) & 0xFFFFFFFF
            delivered = 0
            for target, ordinal, ms, ticks, delay, payload in events:
                # When the host stalls, preserve separately scheduled edges.
                # The game must get a chance to sample each held tap.
                if last_edge and target != last_edge[0] and now - last_edge[1] < 4 / CLOCK_HZ:
                    break
                if delay and now - pressed_at[ordinal] < delay / 1000:
                    break
                if ms is not None:
                    due = wall_elapsed * 1000 >= ms + delay
                else:
                    due = elapsed_ticks >= ticks + (delay * CLOCK_HZ + 999) // 1000
                if not due:
                    break
                session.push(payload)
                if not delay:
                    pressed_at[ordinal] = now
                last_edge = (target, now)
                delivered += 1
                result[name]["injected"].append({"ms": context["ms"], "clock": context["clock"],
                                                  "lockclock": context["lockclock"],
                                                  "target_ms": ms, "target_ticks": ticks, "delay_ms": delay,
                                                  "synthetic_focus": session.synthetic_focus})
            del events[:delivered]
            if (not events and wall_elapsed * 1000 >= phase.get("wait_ms", 0)
                    and elapsed_ticks >= phase.get("wait_ticks", 0)):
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


gdb.execute("set pagination off")
gdb.execute("set confirm off")
gdb.execute("set print thread-events off")
observe(json.loads(Path(os.environ["LAMEDUKE_LIVE_REQUEST"]).read_text()))
