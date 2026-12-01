#!/usr/bin/env python3
"""Compare original DOS and two native LameDuke live sessions."""
from __future__ import annotations

import argparse
import gzip
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys

sys.dont_write_bytecode = True
from canonical_trace import CANONICAL_EXTENTS


ROOT = Path(__file__).resolve().parents[2]
SCENARIOS = Path(__file__).with_name("live_scenarios")
RECON = Path(r"D:\Prog\lameduke_recon")
BACKENDS = ("dos", "reference", "port")
CLOCK_HZ = 120

# Historical keystatus indices, DOSBox mapper names and SDL scancodes.
KEYS = {
    0x01: ("esc", 41), 0x02: ("1", 30), 0x03: ("2", 31),
    0x04: ("3", 32), 0x05: ("4", 33), 0x06: ("5", 34),
    0x10: ("q", 20), 0x11: ("w", 26), 0x1C: ("enter", 40),
    0x1D: ("lctrl", 224), 0x1E: ("a", 4), 0x20: ("d", 7),
    0x2C: ("z", 29), 0x39: ("space", 44), 0x3C: ("f2", 59), 0x3D: ("f3", 60),
    0xC8: ("up", 82), 0xCB: ("left", 80), 0xCD: ("right", 79), 0xD0: ("down", 81),
}
PLAYER_FIELDS = {
    "x": (0x0A, "i"), "y": (0x0E, "i"), "z": (0x12, "i"), "horiz": (0x16, "i"),
    "score": (0x36, "I"), "ang": (0x3E, "h"), "sector": (0x44, "h"),
    "ammo.pistol": (0x4C, "h"), "ammo.bat": (0x4E, "h"),
    "ammo.hbomb": (0x50, "h"), "ammo.rpg": (0x52, "h"), "health": (0x54, "h"),
    "current_weapon": (0x7E, "h"), "gm": (0x8A, "B"), "skill": (0x8C, "B"),
    "level": (0x8D, "B"), "volume": (0x8E, "B"), "shield": (0x96, "B"),
    **{f"inventory.{name}": (0x97 + i, "B") for i, name in
       enumerate(("scuba", "jetpack", "steroids", "shield", "holoduke"))},
    **{f"gotweapon.{name}": (0x9C + i, "B") for i, name in
       enumerate(("club", "pistol", "bat", "hbomb", "rpg"))},
}


def read_int(data, offset, fmt):
    return struct.unpack_from("<" + fmt, data, offset)[0]


def digest(data):
    return hashlib.sha256(data).hexdigest()


def write_json(path, data):
    path.write_text(json.dumps(data, indent=2) + "\n", encoding="utf-8")


def decode_player(raw):
    return {name: read_int(raw, offset, fmt) for name, (offset, fmt) in PLAYER_FIELDS.items()}


def canonical_world(read, archive=None):
    """Hash active records in the LDC0001 v5 wire extents shared by all three."""
    counts = {name: read_int(read(name, 2), 0, "H")
              for name in ("numsectors", "numwalls", "numextras")}
    count_for = {"sector": "numsectors", "wall": "numwalls", "extra": "numextras"}
    widths = {"sector": 37, "wall": 35, "extra": 10}
    components = {}
    for name in widths:
        size = counts[count_for[name]] * widths[name]
        if size > CANONICAL_EXTENTS[name]:
            raise ValueError(f"{name} extent exceeds LDC0001 capacity")
        components[name] = read(name, size)
    sprites = read("sprite", CANONICAL_EXTENTS["sprite"])
    palettes = read("spritepal", CANONICAL_EXTENTS["spritepal"])
    components["sprite"] = b"".join(
        struct.pack("<H", index) + sprites[start:start + 38] + palettes[index:index + 1]
        for index, start in enumerate(range(0, len(sprites), 38))
        if 0 <= read_int(sprites, start + 30, "h") < 1024
    )
    hashes = {name: digest(raw) for name, raw in components.items()}
    result = {"sha256": digest(b"".join(bytes.fromhex(value) for value in hashes.values())),
              "extents": hashes, "counts": counts}
    if archive:
        with gzip.open(archive, "wb", compresslevel=1) as stream:
            for name, raw in components.items():
                stream.write(struct.pack("<I", len(raw)))
                stream.write(raw)
        result["archive"] = str(archive)
    return result


def state_fields(read):
    player = read_int(read("myconnectindex", 2), 0, "h")
    if not 0 <= player < 17:
        raise ValueError(f"invalid local player index {player}")
    raw = read("ps", 176, player * 176)
    fields = decode_player(raw)
    gamestate = {
        "clock": read_int(read("totalclock", 4), 0, "I"),
        "lockclock": read_int(read("lockclock", 4), 0, "I"),
        "recstat": read_int(read("recstat", 4), 0, "i"),
        "sync_tics": read_int(read("synctics", 1), 0, "B"),
        "sync_forward": read_int(read("syncvel", 1, player), 0, "b"),
        "sync_turn": read_int(read("syncangvel", 1, player), 0, "b"),
        "sync_bits": read_int(read("syncbits", 4, player * 4), 0, "I"),
        "airleft": read_int(raw, 0x5C, "h"),
        "last_weapon": read_int(raw, 0x5E, "h"),
        "weapon_animation": read_int(raw, 0x7C, "h"),
        "weapon_pos": raw[0xA1],
        "knuckles": raw[0xA3],
        "menu_y": read_int(read("menu_y", 2), 0, "h"),
    }
    menu = read_int(read("current_menu", 4), 0, "i")
    gamestate["menu"] = menu & 127
    gamestate["menu_ready"] = int(bool(menu & 128))
    fields["ud.debug"] = read_int(read("ud", 2, 5), 0, "h")
    return fields, gamestate


def matches(when, fields, context):
    for name, expected in when.items():
        actual = fields.get(name, context.get(name))
        if isinstance(expected, dict):
            if actual is None or any(
                (op == "lt" and actual >= value) or (op == "gt" and actual <= value)
                or (op == "ne" and actual == value) for op, value in expected.items()
            ):
                return False
        elif actual != expected:
            return False
    return True


def time_offset(item):
    if ("ms" in item) == ("ticks" in item):
        raise ValueError("specify either ms or ticks")
    offset = item.get("ms", item.get("ticks"))
    if type(offset) is not int or offset < 0:
        raise ValueError("event offset must be a nonnegative integer")
    return offset if "ms" in item else (offset * 1000 + CLOCK_HZ // 2) // CLOCK_HZ


def dos_commands(event):
    if "scan" in event:
        key, _ = KEYS[int(event["scan"], 16)]
        if "tap_ms" in event:
            return [(0, f"keydown {key}"), (event["tap_ms"], f"keyup {key}")]
        return [(0, f"key{event['state']} {key}")]
    if "mouse" in event:
        x, y = event["mouse"]
        return [(0, f"mouse_move {x} {y}")]
    button = event["button"]
    if "tap_ms" in event:
        return [(0, f"mouse_button {button} down"), (event["tap_ms"], f"mouse_button {button} up")]
    return [(0, f"mouse_button {button} {event['state']}")]


def load_scenario(path):
    data = json.loads(path.read_text(encoding="utf-8"))
    if data["version"] != 1 or not data["phases"]:
        raise ValueError(f"{path}: expected a version 1 scenario with phases")
    phases = data["phases"]
    if len({phase["name"] for phase in phases}) != len(phases):
        raise ValueError(f"{path}: duplicate phase name")
    previous_end = 0
    for phase in phases:
        start = phase["dos_ms"]
        if start < previous_end:
            raise ValueError(f"{path}: DOS phase times overlap at {phase['name']}")
        if not re.fullmatch(r"[a-z0-9][a-z0-9_-]*", phase["name"]):
            raise ValueError(f"{path}: invalid phase name")
        for name, expected in phase.get("when", {}).items():
            if isinstance(expected, dict) and (not expected or expected.keys() - {"lt", "gt", "ne"}):
                raise ValueError(f"{path}: invalid predicate for {name}")
        last_event = 0
        for event in phase.get("events", []):
            if sum(key in event for key in ("scan", "button", "mouse")) != 1:
                raise ValueError(f"{path}: specify one input type per event")
            if "mouse" not in event:
                if "tap_ms" in event:
                    if "state" in event or type(event["tap_ms"]) is not int or event["tap_ms"] <= 0:
                        raise ValueError(f"{path}: invalid tap duration")
                elif event.get("state") not in ("down", "up"):
                    raise ValueError(f"{path}: invalid input state")
            if "button" in event and event["button"] not in (0, 1, 2):
                raise ValueError(f"{path}: invalid DOS mouse button")
            if "mouse" in event and (len(event["mouse"]) != 2 or any(
                    type(value) is not int or not -(2**31) <= value < 2**31 for value in event["mouse"])):
                raise ValueError(f"{path}: invalid mouse deltas")
            last_event = max(last_event, time_offset(event) + max(t for t, _ in dos_commands(event)))
        previous_end = start + max(last_event, phase.get("wait_ms", 0),
                                   time_offset({"ticks": phase.get("wait_ticks", 0)}))
        if phase.get("dos_site") not in (None, "getinput", "dobonus", "resetplayer",
                                         "resetplayer_return", "saveplayer", "loadplayer"):
            raise ValueError(f"{path}: unknown DOS checkpoint site")
    if data["duration_ms"] <= previous_end:
        raise ValueError(f"{path}: duration misses the final DOS phase")
    return data


def make_assets(source, destination, settings):
    destination.mkdir()
    for asset in source.iterdir():
        if asset.is_file() and asset.suffix.lower() != ".zip":
            shutil.copyfile(asset, destination / asset.name)
    if "userdefs_hex" in settings:
        userdefs = bytes.fromhex(settings["userdefs_hex"])
    else:
        userdefs = (source / "USERDEFS.TMP").read_bytes()
        for offset, raw_hex in settings.get("userdefs_patches", {}).items():
            first = int(offset)
            raw = bytes.fromhex(raw_hex)
            if first < 0 or first + len(raw) > len(userdefs):
                raise ValueError("USERDEFS patch exceeds the shipped record")
            userdefs = userdefs[:first] + raw + userdefs[first + len(raw):]
    if len(userdefs) != (source / "USERDEFS.TMP").stat().st_size:
        raise ValueError("USERDEFS must contain the complete historical file")
    (destination / "USERDEFS.TMP").write_bytes(userdefs)
    setup = bytearray((source / "SETUP.DAT").read_bytes())
    setup[0:3] = bytes((1, 0, 0))  # Chained VGA, silent audio.
    (destination / "SETUP.DAT").write_bytes(setup)
    if "l1_start" in settings or "l1_sector_lotags" in settings:
        map_path = destination / "L1.MAP"
        board = bytearray(map_path.read_bytes())
        if read_int(board, 0, "i") != 5:
            raise ValueError("expected a v5 L1.MAP")
        nsectors = read_int(board, 20, "H")
        if "l1_start" in settings:
            if not 0 <= settings["l1_start"][-1] < nsectors:
                raise ValueError("L1 fixture start sector is outside the board")
            struct.pack_into("<iiihh", board, 4, *settings["l1_start"])
        for key, lotag in settings.get("l1_sector_lotags", {}).items():
            sector = int(key)
            if not 0 <= sector < nsectors:
                raise ValueError("L1 fixture tag sector is outside the board")
            struct.pack_into("<h", board, 22 + 37 * sector + 31, lotag)
        map_path.write_bytes(board)
    if settings.get("remove_god_strength"):
        con = destination / "GAME.CON"
        game, count = re.subn(rb"(?m)^( +)(strength 999 +//  Infinite strength)", rb"\1// \2", con.read_bytes())
        if count != 1:
            raise ValueError("could not uniquely identify shipped APLAYER strength override")
        con.write_bytes(game)
    return {name: digest((destination / name).read_bytes())
            for name in ("D3D.EXE", "USERDEFS.TMP", "SETUP.DAT", "GAME.CON", "L1.MAP")}


def run_dos(scenario, assets, trial, recon, work):
    # guest.py imports the pinned DOSBox-X observer and validates the original LE image.
    # Its base is supplied explicitly. All guest writes go to this run's overlay.
    os.environ["LAMEDUKE_EXE_WORK"] = str(work)
    exe_tools = str(recon / "tools" / "exe")
    if exe_tools not in sys.path:
        sys.path.insert(0, exe_tools)
    from guest import execute
    from calibrate import calibrate, saved_image

    _, image, symbols = saved_image("original")
    bases = {1: 0x1E7000, 2: 0x254000}
    runtime = {name: bases[obj] + offset for name, (obj, offset) in symbols.items() if obj in bases}
    # Pinned D3D.EXE's sole resetplayer RET, verified before arming.
    reset_return = symbols["resetplayer"][1] + 0x14B
    if image.obj(1).data[reset_return] != 0xC3:
        raise ValueError("DOS resetplayer return signature differs")
    runtime["resetplayer_return"] = bases[1] + reset_return
    extent = image.obj(2).vsize
    stages = []

    def stage(ms, command):
        stages.append((ms, command))

    def dump(phase, start):
        name, site = phase["name"], phase.get("dos_site")
        prefix = name
        if site:
            offset = runtime[site]
            stage(phase.get("dos_arm_ms", start),
                  f"on_exec 150:{offset:x} 1 dump {bases[2]:x} {extent:x} {prefix}")
        else:
            stage(start, f"dump {bases[2]:x} {extent:x} {prefix}.bin")

    stage(2500, "dump 0 600000 ram.bin")
    for phase in scenario["phases"]:
        start = phase["dos_ms"]
        dump(phase, start)
        for event in phase.get("events", []):
            for delta, command in dos_commands(event):
                stage(start + time_offset(event) + delta, command)

    args = scenario["settings"].get("dos_args", [])
    if any(arg != "/d" for arg in args):
        raise ValueError("the live driver currently translates DOS /d")
    execute(trial, "original", " ".join(args),
            [f"{ms} {command}" for ms, command in sorted(stages, key=lambda row: row[0])],
            scenario["duration_ms"], base_override=assets,
            aliases={name: assets / name for name in ("SETUP.DAT", "USERDEFS.TMP")})
    _, calibrated, layout = calibrate("original", trial / "ram.bin")
    if any(runtime[name] != address for name, address in calibrated.items()) or layout["bases"] != bases:
        raise ValueError("DOS LE relocation differs from the addresses armed for this trial")
    dos_logs = (trial / "actions.log").read_text().splitlines()
    if not dos_logs or not dos_logs[-1].endswith(" exit"):
        raise ValueError("DOS acceptance script did not reach its bounded exit")
    checkpoints = {}
    previous_ms = -1
    for phase in scenario["phases"]:
        name, site = phase["name"], phase.get("dos_site")
        capture = trial / (name + (".1.bin" if site else ".bin"))
        if not capture.is_file():
            checkpoints[name] = {"error": f"DOS did not reach {site or 'timed dump'}"}
            continue
        data = capture.read_bytes()

        def read(sym, size, offset=0):
            position = runtime[sym] - bases[2] + offset
            if position < 0 or position + size > len(data):
                raise ValueError(f"{sym} is outside DOS snapshot")
            return data[position:position + size]

        fields, context = state_fields(read)
        if site:
            metadata = json.loads(capture.with_suffix(".json").read_text())
            context["ms"] = metadata["emulated_ms"]
            context["site"] = site
        else:
            suffix = f" {capture.name}"
            context["ms"] = next(float(line.split()[0]) for line in dos_logs if line.endswith(suffix))
        context["bonus"] = int(site == "dobonus")
        condition = phase.get("when", {})
        checkpoints[name] = {"fields": fields, "context": context,
                             "matched": context["ms"] >= previous_ms and matches(condition, fields, context),
                             "world": canonical_world(read, trial / f"{name}.world.gz")}
        previous_ms = context["ms"]
    return checkpoints


def native_invocation(scenario, assets, trial, exe, backend):
    profile = trial / "user"
    profile.mkdir(parents=True)
    shutil.copyfile(assets / "USERDEFS.TMP", profile / "USERDEFS.TMP")
    arguments = [str(exe), "--data", str(assets), "--userdir", str(profile)]
    if backend == "port":
        debug = read_int((assets / "USERDEFS.TMP").read_bytes(), 5, "h")
        # Match the DOS input fixture, where running requires Shift.
        cfg = ["ld_keys_classic", "cl_autorun 0",
               f"ld_debug {int(bool(debug) or '/d' in scenario['settings'].get('dos_args', []))}"]
        if scenario["settings"].get("bind_debug"):
            cfg.append('bindkey "Debug_Toggle" "D"')
        startup = profile / "live.cfg"
        startup.write_text("\n".join(cfg) + "\n", encoding="ascii")
        # CONFIG_ApplyGameSettings applies the approved debug-off default.
        # Execute the scenario override after initialization.
        arguments += ["--no-setup", "--windowed", "--classic", "--exec", str(startup)]
    else:
        arguments.append("--live-test")
    if "/d" in scenario["settings"].get("dos_args", []):
        arguments.append("--debug")
    return arguments


def run_native(scenario, assets, trial, exe, backend, gdb):
    arguments = native_invocation(scenario, assets, trial, exe, backend)
    request = trial / "request.json"
    response = trial / "checkpoints.json"
    write_json(request, {"scenario": scenario, "backend": backend, "response": str(response)})
    driver = Path(__file__).with_name("live_native.py")
    environment = {**os.environ, "PYTHONDONTWRITEBYTECODE": "1", "SDL_AUDIODRIVER": "dummy",
                   "LAMEDUKE_LIVE_REQUEST": str(request)}
    command = [str(gdb), "-q", "-nx", "-batch", "-ex", f"source {driver.as_posix()}",
               "--args", *arguments]
    with (trial / "host.log").open("wb") as log:
        process = subprocess.run(command, cwd=trial, env=environment, stdout=log,
                                 stderr=subprocess.STDOUT, timeout=scenario["duration_ms"] / 1000 + 65)
    if process.returncode or not response.is_file():
        raise ValueError(f"{backend} debugger exited {process.returncode}; see {trial / 'host.log'}")
    receipt = json.loads(response.read_text())
    return receipt


def compare(scenario, results, backends):
    checks = {}
    for phase in scenario["phases"]:
        name = phase["name"]
        snapshots = {which: cases.get(name, {"error": "checkpoint missing"}) for which, cases in results.items()}
        available = {which: capture for which, capture in snapshots.items() if capture.get("matched")}
        differences = {}
        if len(available) >= 2:
            values = {
                which: {**capture["fields"], "world.sha256": capture["world"]["sha256"],
                        **{f"world.{key}": value for key, value in capture["world"]["extents"].items()}}
                for which, capture in available.items()
            }
            for field in next(iter(values.values())):
                by_backend = {which: row[field] for which, row in values.items()}
                if len(set(by_backend.values())) > 1:
                    differences[field] = by_backend
        native_differences = {}
        if all(which in available for which in BACKENDS[1:]):
            reference, port = (available[which] for which in BACKENDS[1:])
            ref_player, port_player = (bytes.fromhex(capture["player_record"]) for capture in (reference, port))
            if ref_player != port_player:
                native_differences["player"] = {
                    f"{offset:#04x}": [left, right]
                    for offset, (left, right) in enumerate(zip(ref_player, port_player)) if left != right
                }
            for key, value in reference["world"]["extents"].items():
                candidate = port["world"]["extents"][key]
                if value != candidate:
                    native_differences[f"world.{key}"] = [value, candidate]
            for key in ("clock", "lockclock", "recstat", "script_tick"):
                left, right = (capture["context"][key] for capture in (reference, port))
                if left != right:
                    native_differences[key] = [left, right]
            if reference["fields"]["ud.debug"] != port["fields"]["ud.debug"]:
                native_differences["ud.debug"] = [reference["fields"]["ud.debug"], port["fields"]["ud.debug"]]
            if reference["injected"] != port["injected"]:
                native_differences["input_timeline"] = True
        complete = set(backends).issubset(available) and all(which in available for which in BACKENDS[1:])
        checks[name] = {"status": "incomplete" if not complete else ("different" if native_differences else "equal"),
                        "when": phase.get("when", {}), "snapshots": snapshots,
                        "native_differences": native_differences, "milestone_differences": differences}
        if restored_from := phase.get("restored_from"):
            restores = checks[name]["restore_differences"] = {}
            for which, capture in available.items():
                saved = results[which].get(restored_from, {})
                if saved.get("matched"):
                    restores[which] = {
                        field: {"saved": saved["fields"][field], "loaded": value}
                        for field, value in capture["fields"].items()
                        if field != "gm" and saved["fields"][field] != value
                    }
            if not set(backends).issubset(restores):
                checks[name]["status"] = "incomplete"
            elif any(restores.get(which) for which in BACKENDS[1:]):
                checks[name]["status"] = "different"
    return checks


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--assets", type=Path, default=RECON / "assets")
    parser.add_argument("--recon", type=Path, default=RECON)
    parser.add_argument("--reference", type=Path, default=ROOT / "lameduke32-reference.exe")
    parser.add_argument("--port", type=Path, default=ROOT / "lameduke32.exe")
    parser.add_argument("--gdb", default=r"C:\msys64\mingw64\bin\gdb.exe")
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--scenario", action="append", type=Path, help="scenario ID or JSON path, repeatable")
    parser.add_argument("--backend", action="append", choices=BACKENDS, help="diagnostic subset, repeatable")
    args = parser.parse_args(argv)
    output = args.output.resolve()
    if output.exists() and (not output.is_dir() or any(output.iterdir())):
        parser.error("--output must be fresh or empty")
    for source in (args.assets.resolve(), args.recon.resolve()):
        if output == source or output.is_relative_to(source):
            parser.error("--output must be outside read-only source directories")
    paths = [path if path.is_file() else SCENARIOS / f"{path.stem}.json"
             for path in args.scenario] if args.scenario else sorted(SCENARIOS.glob("*.json"))
    if not paths or len({path.stem for path in paths}) != len(paths):
        parser.error("select unique scenario IDs")
    backends = args.backend or BACKENDS
    exes = {which: getattr(args, which).resolve() for which in BACKENDS[1:] if which in backends}
    for exe in exes.values():
        if not exe.is_file():
            parser.error(f"native executable missing: {exe}")
    gdb = shutil.which(args.gdb)
    if exes and not gdb:
        parser.error("a Python-enabled MinGW GDB is required for native runs")
    output.mkdir(parents=True, exist_ok=True)
    report = {"format": "LameDuke live differential v2", "status": "running",
              "binaries": {name: {"path": str(path), "sha256": digest(path.read_bytes())}
                           for name, path in exes.items()}, "scenarios": {}}
    for path in paths:
        scenario = load_scenario(path)
        directory = output / path.stem
        directory.mkdir()
        assets = directory / "assets"
        identities = make_assets(args.assets.resolve(), assets, scenario["settings"])
        results, errors = {which: {} for which in BACKENDS}, {}
        for backend in backends:
            print(f"{path.stem}: {backend}", flush=True)
            trial = directory / backend
            try:
                if backend == "dos":
                    results[backend] = run_dos(scenario, assets, trial, args.recon.resolve(), output / "dos-work")
                else:
                    results[backend] = run_native(scenario, assets, trial, exes[backend], backend, gdb)
            except (OSError, ValueError, RuntimeError, subprocess.SubprocessError) as error:
                errors[backend] = str(error)
        checks = compare(scenario, results, backends)
        counts = {status: sum(check["status"] == status for check in checks.values())
                  for status in ("equal", "different", "incomplete")}
        report["scenarios"][path.stem] = {"source": str(path.resolve()), "assets": identities,
                                          "errors": errors, "counts": counts, "checkpoints": checks}
        write_json(output / "results.json", report)
        print(f"{path.stem}: {counts}; backend errors={errors}", flush=True)
    counts = {status: sum(case["counts"][status] for case in report["scenarios"].values())
              for status in ("equal", "different", "incomplete")}
    report["status"] = "incomplete" if counts["incomplete"] else ("different" if counts["different"] else "equal")
    report["counts"] = counts
    write_json(output / "results.json", report)
    print(f"{report['status']}: {counts}; {output / 'results.json'}")
    return {"equal": 0, "different": 1, "incomplete": 2}[report["status"]]


if __name__ == "__main__":
    raise SystemExit(main())
