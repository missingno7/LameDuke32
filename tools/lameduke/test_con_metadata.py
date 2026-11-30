"""Exercise real compiler provenance and compare unchanged words to a committed compiler."""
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
SOURCE = ROOT / "source/lameduke"


def sha(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def verify_images(user):
    images = {}
    for name in ("original", "normal", "derived", "short"):
        current = json.loads((user / f"native-{name}.json").read_text())
        baseline = json.loads((user / f"baseline-{name}.json").read_text())
        assert current["semantic_version"] == baseline["semantic_version"] == 1
        assert current["base"] != baseline["base"], "reference comparison requires distinct process addresses"
        assert current["cursor"] == baseline["cursor"] == current["words"][0][2], (name, "emission cursor changed")
        assert len(current["words"]) == len(baseline["words"]) == 6144
        expression_slots = []
        references = scalars = 0
        for index, ((raw, kind, target, status), (old_raw,)) in enumerate(zip(current["words"], baseline["words"])):
            if kind == 0:
                assert target == 0 and status == 0 and raw == old_raw, (name, index, "scalar changed")
                scalars += 1
            elif kind == 1:
                assert status == 0 and raw == current["base"] + target*4
                assert old_raw == baseline["base"] + target*4, (name, index, "compiled reference changed")
                references += 1
            else:
                assert kind == 2 and target == 0 and status == 1
                expression_slots.append(index)
        for new, old in zip(current["actor_roots"], baseline["actor_roots"]):
            assert (new == old == 0) or new-current["base"] == old-baseline["base"]
        images[name] = current
        if name in ("original", "normal"):
            assert not expression_slots, (name, expression_slots)
        else:
            assert len(expression_slots) == 1
        if expression_slots:
            # The fixture is precisely "ifp 1 A": derive expected numeric OR
            # from the actual action reference in actor 1000's header, for each
            # process independently. Do not normalize by scanning address ranges.
            normal = images["normal"]
            actor_word = (normal["actor_roots"][1000]-normal["base"])//4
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
    actor = (normal["actor_roots"][1000]-normal["base"])//4
    for offset, target in ((1, 8), (2, 13), (5, 15), (7, 8)):
        assert normal["words"][actor+offset][1:3] == [1, target], (offset, "actor header/state/action alias")
    assert normal["words"][20][0] == collision
    assert any(raw == collision and kind == 0 for raw, kind, _, _ in normal["words"]), "address-like literal lost scalar identity"
    assert normal["words"][3][1] == 1 and images["short"]["words"][3][1] == 0, "overwritten reference kind was retained"
    assert images["derived"]["words"][7:] == images["short"]["words"][7:], "unwritten tail metadata was cleared"
    assert images["short"]["words"][0][2] == 6
    return {name: image["summary"] for name, image in images.items()}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--assets", type=Path)
    parser.add_argument("--cc", default="C:/msys64/mingw32/bin/gcc.exe" if os.name == "nt" else "cc")
    parser.add_argument("--semantics-only", action="store_true", help="portable metadata semantics without the x86 game")
    parser.add_argument("--baseline-ref", default="44ac883a8", help="committed pre-provenance compiler")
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
        baseline = out / "baseline-gamedef.c"
        baseline.write_bytes(subprocess.check_output(["git", "show", args.baseline_ref+":source/lameduke/game/gamedef.c"], cwd=ROOT))
        (out / "gamedef.h").write_bytes(subprocess.check_output(
            ["git", "show", args.baseline_ref+":source/lameduke/game/gamedef.h"], cwd=ROOT))
        for release in (False, True):
            name = "release" if release else "debug"
            plan = native_build.build(str(cc), release, 8, "lameduke-objects", {"PRETTY_OUTPUT": "0"})
            compilation = plan["components"]["lameduke_game"]["compile_c"]
            user = out / ("user-"+name)
            objects = [p for p in native_build.objects(plan) if p.name != "main.o"]
            old_object = out / ("old-compiler-"+name+".o")
            run([*compilation, "-c", baseline, "-o", old_object])
            for old in (False, True):
                label = ("baseline-" if old else "native-")+name
                obj = out / (label+".o")
                exe = obj.with_suffix(".exe")
                run([*compilation, *( ["-DLD_CON_TEST_BASELINE"] if old else [] ),
                     "-c", SOURCE/"tests/con_compiler.c", "-o", obj])
                selected = [p for p in objects if not old or p.name != "gamedef.o"]
                run([*plan["compilers"]["CXX"]["command"], obj, *selected,
                     *([old_object] if old else []), "-o", exe, "-Wl,--wrap=ld_getch", *native_build.link_flags(plan),
                     *( ["-Wl,--image-base,0x30000000,--disable-dynamicbase"] if old else [] )])
                run([exe, args.assets.resolve(), user])
                if not old:
                    for mode, message in (("words", "outside the script buffer"), ("labels", "too many CON labels")):
                        run([exe, args.assets.resolve(), out/(label+"-"+mode), mode], expected=3)
                        assert message in runs[-1]["stderr"]
            profiles[name] = verify_images(user)
            print(name+": actual compiler provenance and preceding compiler values match", flush=True)
        # Original source input is identical across profiles. Semantic observations
        # must be identical for every allocated word, including the unused tail.
        def canonical(image):
            return [(kind, raw if kind == 0 else target) for raw, kind, target, status in image["words"]]
        left = json.loads((out/"user-debug/native-original.json").read_text())
        right = json.loads((out/"user-release/native-original.json").read_text())
        assert canonical(left) == canonical(right)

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
