"""Exercise CON provenance and compare historical words with the preceding compiler."""
from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

import native_build

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / "source/lameduke/reference"
HISTORICAL_SCRIPT_BASE = 0x0026B6C8
IMAGE_NAMES = ("original", "normal", "derived", "short", "full")


def sha(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def verify_images(user):
    images = {}
    for name in IMAGE_NAMES:
        current = json.loads((user / f"native-{name}.json").read_text())
        baseline = json.loads((user / f"baseline-{name}.json").read_text())
        assert current["semantic_version"] == 2 and baseline["semantic_version"] == 1
        assert current["base"] == HISTORICAL_SCRIPT_BASE != baseline["base"]
        assert current["cursor"] == baseline["cursor"] == current["words"][0][2], (name, "emission cursor changed")
        assert current["words"][0][1] == 1, (name, "end cursor lost its reference tag")
        assert len(current["words"]) == len(baseline["words"]) == 6144
        expression_slots = []
        references = scalars = 0
        for index, ((raw, kind, target, status), old_word) in enumerate(zip(current["words"], baseline["words"])):
            old_raw, old_kind, old_target, old_status = old_word
            assert (kind, target, status) == (old_kind, old_target, old_status), (name, index, "word tag changed")
            if kind == 0:
                assert target == 0 and status == 0 and raw == old_raw, (name, index, "scalar changed")
                scalars += 1
            elif kind == 1:
                assert status == 0 and 0 <= target <= 6144
                assert raw-HISTORICAL_SCRIPT_BASE == old_raw-baseline["base"] == target*4, (
                    name, index, "compiled reference offset changed")
                references += 1
            else:
                assert kind == 2 and target == 0 and status == 1
                expression_slots.append(index)
        assert len(current["actor_roots"]) == len(baseline["actor_roots"]) == 4096
        for (raw, root), (old_raw, old_root) in zip(current["actor_roots"], baseline["actor_roots"]):
            assert root == old_root
            if root:
                assert raw-HISTORICAL_SCRIPT_BASE == old_raw-baseline["base"] == (root-1)*4
            else:
                assert raw == old_raw == 0
        images[name] = current
        assert len(expression_slots) == (1 if name in ("derived", "short") else 0), (name, expression_slots)
        if expression_slots:
            # The fixture is precisely "ifp 1 A": derive expected numeric OR
            # from the action reference tagged in actor 1000's header, using
            # each compiler's numeric projection.
            normal = images["normal"]
            actor_word = normal["actor_roots"][1000][1]-1
            action_index = normal["words"][actor_word+1][2]
            slot = expression_slots[0]
            assert current["words"][slot][0] == (current["base"]+action_index*4) | 1
            assert baseline["words"][slot][0] == (baseline["base"]+action_index*4) | 1
        current["summary"] = {"scalar_words": scalars, "reference_words": references,
                              "address_expression_slots": expression_slots}
    normal = images["normal"]
    collision = normal["base"]+8*4
    for slot, target in ((3, 7), (17, 22), (20, 8), (23, 27), (25, 13)):
        assert normal["words"][slot][1:3] == [1, target], (slot, "known branch/alias/move reference")
    actor = normal["actor_roots"][1000][1]-1
    for offset, target in ((1, 8), (2, 13), (5, 15), (7, 8)):
        assert normal["words"][actor+offset][1:3] == [1, target], (offset, "actor header/state/action alias")
    assert normal["words"][20][0] == collision
    assert [collision, 0, 0, 0] in normal["words"], "address-like literal lost scalar identity"
    discarded = images["derived"]["cursor"]+1
    assert images["derived"]["words"][discarded] == [collision, 1, 8, 0], "discarded define operand was cleared"
    assert images["derived"]["words"][discarded+1:] == normal["words"][discarded+1:], "untouched tail changed"
    assert normal["words"][3][1] == 1 and images["short"]["words"][3][1] == 0, "overwritten reference kind was retained"
    assert images["derived"]["words"][7:] == images["short"]["words"][7:], "unwritten tail metadata was cleared"
    assert images["short"]["words"][0][2] == 6
    assert images["full"]["words"][0] == [HISTORICAL_SCRIPT_BASE+4*6144, 1, 6144, 0]
    return {name: image["summary"] for name, image in images.items()}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--assets", type=Path)
    parser.add_argument("--cc", default="C:/msys64/mingw32/bin/gcc.exe" if os.name == "nt" else "cc")
    parser.add_argument("--semantics-only", action="store_true", help="portable metadata semantics without the x86 game")
    parser.add_argument("--baseline-ref", default="97547912e", help="committed process-address compiler with word tags")
    args = parser.parse_args()
    cc = Path(shutil.which(args.cc) or args.cc).resolve()
    os.environ["PATH"] = str(cc.parent) + os.pathsep + os.environ.get("PATH", "")
    destination = ROOT / "obj/lameduke/con-metadata"
    destination.mkdir(parents=True, exist_ok=True)
    out = Path(tempfile.mkdtemp(prefix="check-", dir=destination))
    runs, profiles = [], {}

    def run(command, expected=0):
        result = subprocess.run([str(x) for x in command], cwd=ROOT, capture_output=True, text=True, timeout=120)
        runs.append({"command": [str(x) for x in command], "exit_code": result.returncode,
                     "stdout": result.stdout, "stderr": result.stderr})
        (out / "runs.json").write_text(json.dumps(runs, indent=2)+"\n")
        if result.returncode != expected:
            raise RuntimeError(result.stdout+"\n"+result.stderr)
        return result.stdout

    for opt in ("-O0", "-O2"):
        exe = out / ("semantics-"+opt[1:]+(".exe" if os.name == "nt" else ""))
        run([cc, "-std=c99", opt, "-Wall", "-Wextra", "-Werror", "-I"+str(SOURCE/"include"),
             SOURCE/"tests/con_metadata.c", SOURCE/"game/con_metadata.c", "-o", exe])
        print(run([exe]).strip(), flush=True)

    if not args.semantics_only:
        if args.assets is None:
            parser.error("--assets is required for the real compiler checks")
        baseline = out / "baseline"
        baseline.mkdir()
        baseline_sources = ("gamedef.c", "con_ref.c", "con_metadata.c")
        for path in ("game/gamedef.h", "include/ld_con_ref.h", "include/ld_con_metadata.h",
                     *(f"game/{name}" for name in baseline_sources)):
            (baseline / Path(path).name).write_bytes(subprocess.check_output(
                ["git", "show", f"{args.baseline_ref}:source/lameduke/{path}"], cwd=ROOT))
        for release in (False, True):
            name = "release" if release else "debug"
            plan = native_build.build(str(cc), release, 8, "lameduke-reference-objects", {"PRETTY_OUTPUT": "0"})
            compilation = plan["components"]["ldreference_game"]["compile_c"]
            user = out / ("user-"+name)
            objects = [p for p in native_build.objects(plan) if p.name != "main.o"]
            old_objects = {}
            for source in baseline_sources:
                obj = baseline / (Path(source).stem+"-"+name+".o")
                run([*compilation, "-c", baseline/source, "-o", obj])
                old_objects[Path(source).with_suffix(".o").name] = obj
            for old in (False, True):
                label = ("baseline-" if old else "native-")+name
                obj = out / (label+".o")
                exe = obj.with_suffix(".exe")
                command = [compilation[0], "-I"+str(baseline), *compilation[1:], "-DLD_CON_TEST_BASELINE"] if old else compilation
                run([*command,
                     "-c", SOURCE/"tests/con_compiler.c", "-o", obj])
                selected = [old_objects.get(p.name, p) for p in objects] if old else objects
                run([*plan["compilers"]["CXX"]["command"], obj, *selected, "-o", exe,
                     "-Wl,--wrap=ld_getch", *native_build.link_flags(plan)])
                run([exe, args.assets.resolve(), user])
                run([exe, args.assets.resolve(), user, "full"])
                if not old:
                    controls = {
                        "words": "CON word/reference is outside the script buffer",
                        "labels": "too many CON labels",
                        "state": "CON state operand does not identify a script instruction",
                        "branch": "CON branch operand does not identify a script instruction",
                        "numeric": "CON numeric operand is outside the script buffer",
                        "branch-buffer": "CON branch operand is outside the script buffer",
                    }
                    for mode, message in controls.items():
                        run([exe, args.assets.resolve(), out/(label+"-"+mode), mode], expected=3)
                        assert message in runs[-1]["stderr"]
            profiles[name] = verify_images(user)
            print(name+": actual compiler provenance and preceding compiler values match", flush=True)
        # Compare every allocated word's raw bits and tag across optimization levels.
        for name in IMAGE_NAMES:
            left = (out/f"user-debug/native-{name}.json").read_bytes()
            right = (out/f"user-release/native-{name}.json").read_bytes()
            assert left == right, (name, "native images differ between debug and release")

    sources = ["include/ld_con_metadata.h", "include/ld_con_ref.h", "game/con_metadata.c",
               "game/con_ref.c", "game/gamedef.c", "game/gamedef.h",
               "game/global.c", "tests/con_metadata.c", "tests/con_compiler.c"]
    receipt = {"compiler": subprocess.check_output([cc, "--version"], text=True), "runs": runs,
               "profiles": profiles, "source_sha256": {p: sha(SOURCE/p) for p in sources},
               "baseline_ref": args.baseline_ref,
               "assets_sha256": {p.name: sha(p) for p in sorted(args.assets.resolve().iterdir())
                                  if p.is_file() and p.suffix.lower() == ".con"} if args.assets else {},
               "tool_sha256": sha(__file__), "artifacts_sha256": {
                   str(p.relative_to(out)): sha(p) for p in out.rglob("*") if p.is_file() and p.name != "runs.json"}}
    (out/"receipt.json").write_text(json.dumps(receipt, indent=2)+"\n")
    print(out/"receipt.json")


if __name__ == "__main__":
    main()
