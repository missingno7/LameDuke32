"""Exercise fixed-width actor cells in the real game and a portable test image."""
from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

import audit_actor_writes as audit
import native_build

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / "source/lameduke/reference"


def sha(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--assets", type=Path)
    parser.add_argument("--cc", default="C:/msys64/mingw32/bin/gcc.exe" if os.name == "nt" else "cc")
    parser.add_argument("--semantics-only", action="store_true")
    args = parser.parse_args()
    cc = Path(shutil.which(args.cc) or args.cc).resolve()
    os.environ["PATH"] = str(cc.parent)+os.pathsep+os.environ.get("PATH", "")
    destination = ROOT / "obj/lameduke/actor-state"
    destination.mkdir(parents=True, exist_ok=True)
    out = Path(tempfile.mkdtemp(prefix="check-", dir=destination))
    runs, objects = [], {}

    def run(command, expected=0):
        result = subprocess.run([str(x) for x in command], cwd=ROOT, capture_output=True, text=True, timeout=120)
        runs.append({"command": [str(x) for x in command], "exit_code": result.returncode,
                     "stdout": result.stdout, "stderr": result.stderr})
        (out/"runs.json").write_text(json.dumps(runs, indent=2)+"\n")
        if result.returncode != expected:
            raise RuntimeError(result.stdout+"\n"+result.stderr)
        return result.stdout

    # Lexical guard controls include nested indices, prefix/postfix/compound
    # operations and strings/comments; actual aliases were reviewed separately.
    controls = audit.scan('hittype[sprite[i].owner][4] = 1; ++t[1]; data[3] ^= 1;', {"t", "data"})
    assert [m.operation for m in controls] == ["=", "++", "^="]
    assert not audit.scan('"t[1]++;"; /* hittype[i][1]=0; */ LD_ACTOR_SCALAR(t[1])=0;', {"t"})
    assert audit.long_storage("extern long hittype[4096][5];\nlong *t;", {"t"}) == [1, 2]
    assert not audit.long_storage('/* long *t; */ int32_t *t = hittype[i];', {"t"})
    assert list(audit.bulk_writes(
        "read(open_slot(1, 2), (void *)&hittype[row][cell], len);\nfread(t, 4, 5, fp);", {"t"}
    )) == [(1, "read"), (2, "fread")]
    assert not list(audit.bulk_writes(
        "read(fd, scratch, sizeof(hittype)); memcpy(scratch, hittype, n); /* fread(hittype, 4, 5, fp); */",
        set(),
    ))
    audit_errors = audit.check()
    assert not audit_errors, audit_errors
    print("actor source mutation audit and negative controls passed", flush=True)

    for opt in ("-O0", "-O2"):
        exe = out/("semantics-"+opt[1:]+(".exe" if os.name == "nt" else ""))
        run([cc, "-std=c99", opt, "-Wall", "-Wextra", "-Werror", "-I"+str(SOURCE/"include"),
             SOURCE/"tests/actor_metadata.c", SOURCE/"game/actor_state.c",
             SOURCE/"game/actor_metadata.c", SOURCE/"game/con_metadata.c", "-o", exe])
        print(run([exe]).strip(), flush=True)
        assert runs[-1]["stderr"].count("cannot resolve a script span") == 1, runs[-1]

    if not args.semantics_only:
        if args.assets is None:
            parser.error("--assets is required for the actual-game actor checks")
        for release in (False, True):
            mode = "release" if release else "debug"
            plan = native_build.build(str(cc), release, 8, "lameduke-reference-objects", {"PRETTY_OUTPUT": "0"})
            obj, exe = out/(mode+".o"), out/(mode+".exe")
            run([*plan["components"]["ldreference_game"]["compile_c"],
                 "-Werror=int-conversion", "-Werror=incompatible-pointer-types",
                 "-c", SOURCE/"tests/actor_state.c", "-o", obj])
            selected = [p for p in native_build.objects(plan) if p.name != "main.o"]
            objects[mode] = {str(p.relative_to(ROOT)): sha(p) for p in selected}
            run([*plan["compilers"]["CXX"]["command"], obj, *selected,
                 "-o", exe, *native_build.link_flags(plan)])
            print(run([exe, args.assets.resolve(), out/("user-"+mode)]).strip(), flush=True)
            assert runs[-1]["stderr"].count("cannot resolve a script span") == 1, runs[-1]
            controls = {"cell": "actor-cell write is outside", "script": "actor-cell source is outside",
                        "span": "actor-cell reference read is outside",
                        "export": "actor-cell export is outside",
                        "root": "CON actor header is outside", "cursor": "CON instruction is outside",
                        "branch": "CON branch operand does not identify"}
            for kind, diagnostic in controls.items():
                run([exe, args.assets.resolve(), out/("invalid-"+mode), kind], expected=3)
                assert diagnostic in runs[-1]["stderr"]

    sources = [SOURCE/"include/ld_actor_state.h", SOURCE/"game/actor_state.c", SOURCE/"game/actor_metadata.c",
               SOURCE/"tests/actor_state.c", SOURCE/"tests/actor_metadata.c", SOURCE/"validation.c",
               SOURCE/"include/ld_host.h", SOURCE/"include/ld_con_ref.h", SOURCE/"include/ld_con_metadata.h",
               SOURCE/"game/con_ref.c", SOURCE/"game/con_metadata.c",
               *(SOURCE/"game"/name for name in audit.ALIASES), Path(audit.__file__), Path(__file__)]
    receipt = {"compiler": subprocess.check_output([cc, "--version"], text=True), "runs": runs,
               "source_sha256": {str(p.relative_to(ROOT)): sha(p) for p in sources}, "objects_sha256": objects,
               "artifacts_sha256": {str(p.relative_to(out)): sha(p) for p in out.rglob("*")
                                     if p.is_file() and p.name != "runs.json"}}
    (out/"receipt.json").write_text(json.dumps(receipt, indent=2)+"\n")
    print(out/"receipt.json")


if __name__ == "__main__":
    main()
