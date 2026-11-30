"""Check portable world references and actual animation behavior against the old pointer list."""
from __future__ import annotations
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import native_build

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / "source/lameduke/reference"
BASELINE = "bceb0823731556414e6679fe318825c78a28963e"

def sha(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cc", default="C:/msys64/mingw32/bin/gcc.exe" if os.name == "nt" else "cc")
    parser.add_argument("--semantics-only", action="store_true")
    args = parser.parse_args()
    cc = Path(shutil.which(args.cc) or args.cc).resolve()
    os.environ["PATH"] = str(cc.parent)+os.pathsep+os.environ.get("PATH", "")
    destination = ROOT / "obj/lameduke/world-refs"
    destination.mkdir(parents=True, exist_ok=True)
    out = Path(tempfile.mkdtemp(prefix="check-", dir=destination))
    runs, objects = [], {}
    def run(command):
        result = subprocess.run([str(x) for x in command], cwd=ROOT, capture_output=True, text=True, timeout=120)
        runs.append({"command":[str(x) for x in command],"exit_code":result.returncode,
                     "stdout":result.stdout,"stderr":result.stderr})
        (out/"runs.json").write_text(json.dumps(runs,indent=2)+"\n")
        if result.returncode: raise RuntimeError(result.stdout+"\n"+result.stderr)
        return result.stdout
    for opt in ("-O0","-O2"):
        exe = out/("semantics-"+opt[1:]+(".exe" if os.name=="nt" else ""))
        run([cc,"-std=c99",opt,"-Wall","-Wextra","-Werror","-I"+str(SOURCE/"include"),
             SOURCE/"tests/world_ref.c",SOURCE/"engine/world_ref.c",SOURCE/"engine/v5_io.c","-o",exe])
        print(run([exe]).strip(),flush=True)
    if not args.semantics_only:
        # Compile the actual prior bodies, not a restated model of the new code.
        old = run(["git","show",BASELINE+":source/lameduke/game/sector.c"])
        old = old[old.index("void doanimations(long numtics)"):old.index("/* Refresh the viewscreen")]
        for name in ("animatecnt","animategoal","animatevel","animatesect","animateptr",
                     "doanimations","setanimation","getanimationgoal"):
            old = re.sub(r"\b"+name+r"\b","oracle_"+name,old)
        oracle = out/"oracle.c"
        oracle.write_text('#include "sector.h"\n#include <string.h>\n'
            'long oracle_animatecnt, oracle_animategoal[512], oracle_animatevel[512];\n'
            'short oracle_animatesect[512]; long *oracle_animateptr[512];\n'+old)
        for release in (False,True):
            mode = "release" if release else "debug"
            plan = native_build.build(str(cc),release,8,"lameduke-reference-objects",{"PRETTY_OUTPUT":"0"})
            command = plan["components"]["ldreference_game"]["compile_c"]
            test_obj, old_obj, exe = out/(mode+".o"),out/(mode+"-oracle.o"),out/(mode+".exe")
            run([*command,"-c",SOURCE/"tests/animation_state.c","-o",test_obj])
            run([*command,"-c",oracle,"-o",old_obj])
            selected = [p for p in native_build.objects(plan) if p.name!="main.o"]
            objects[mode] = {str(p.relative_to(ROOT)):sha(p) for p in selected}
            run([*plan["compilers"]["CXX"]["command"],test_obj,old_obj,*selected,"-o",exe,
                 *native_build.link_flags(plan),"-Wl,--wrap=stopsound,--wrap=xyzsound"])
            print(run([exe]).strip(),flush=True)
            symbols = run([cc.with_name("nm.exe" if os.name=="nt" else "nm"),"--defined-only",
                           next(p for p in selected if p.as_posix().endswith("game/sector.o"))])
            assert not re.search(r"\b_?animateptr$",symbols,re.M),"production pointer list remains"
    sources = [SOURCE/p for p in ("include/ld_world.h","include/ld_v5_io.h","engine/v5_io.c",
               "include/ld_world_ref.h","include/ld_animation.h","engine/world_ref.c",
               "game/sector.c","tests/world_ref.c","tests/animation_state.c","validation.c")]
    receipt = {"baseline_commit":BASELINE,"compiler":subprocess.check_output([cc,"--version"],text=True),
               "runs":runs,"source_sha256":{str(p.relative_to(ROOT)):sha(p) for p in [*sources,Path(__file__)]},
               "objects_sha256":objects,"artifacts_sha256":{str(p.relative_to(out)):sha(p) for p in out.rglob("*")
                                                        if p.is_file() and p.name!="runs.json"}}
    (out/"receipt.json").write_text(json.dumps(receipt,indent=2)+"\n")
    print(out/"receipt.json")

if __name__ == "__main__":
    main()
