"""Verify the oracle's v5 codecs across host ABIs and round-trip historical boards."""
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
from run_map_sweep import MAPS

ROOT=Path(__file__).resolve().parents[2]

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--assets',required=True,type=Path)
    parser.add_argument('--cc',default='C:/msys64/mingw32/bin/gcc.exe' if os.name=='nt' else 'cc')
    parser.add_argument('--codec-only',action='store_true',help='skip the Windows game integration; supports LLP64/LP64')
    args=parser.parse_args()
    assets=args.assets.resolve()
    cc=Path(shutil.which(args.cc) or args.cc).resolve()
    os.environ['PATH']=str(cc.parent)+os.pathsep+os.environ.get('PATH','')
    out=Path(tempfile.mkdtemp(prefix='check-',dir=ROOT/'obj/lameduke/v5-io'))
    results=[]
    def run(command):
        result=subprocess.run([str(x) for x in command],cwd=ROOT,text=True,capture_output=True)
        results.append({'command':[str(x) for x in command],'exit_code':result.returncode,
                        'stdout':result.stdout,'stderr':result.stderr})
        if result.returncode: raise RuntimeError(result.stdout+'\n'+result.stderr)
        return result.stdout
    for optimization in ('-O0','-O2'):
        for char_flag in ('-fsigned-char','-funsigned-char'):
            exe=out/('codec-'+optimization[1:]+'-'+char_flag[2:]+('.exe' if os.name=='nt' else ''))
            run([cc,'-std=c99',optimization,char_flag,'-Wall','-Wextra','-Werror',
                 '-I'+str(ROOT/'tools/lameduke/oracle/include'),ROOT/'tools/lameduke/oracle/tests/v5_io.c',
                 ROOT/'tools/lameduke/oracle/engine/v5_io.c','-o',exe])
            print(run([exe,*(assets/(name+'.MAP') for name in MAPS)]).strip(),flush=True)
    if not args.codec_only:
        machine=subprocess.check_output([cc,'-dumpmachine'],text=True).strip()
        if not machine.startswith(('i686-', 'x86_64-')) or 'mingw' not in machine:
            parser.error('production world requires MinGW-w64; use --codec-only for host ABI checks')
        for release in (False,True):
            plan=native_build.build(str(cc),release,8,'lameduke-reference-objects',{'PRETTY_OUTPUT':'0'})
            obj=out/('board-'+str(int(release))+'.o')
            exe=obj.with_suffix('.exe')
            compilation=plan['components']['ldreference_game']['compile_c']
            run([*compilation,
                 '-c',ROOT/'tools/lameduke/oracle/tests/v5_board.c','-o',obj])
            objects=[p for p in native_build.objects(plan) if p.name!='main.o']
            run([*plan['compilers']['CXX']['command'],obj,*objects,'-o',exe,*native_build.link_flags(plan)])
            user=out/('user-'+str(int(release)))
            print(run([exe,assets,user]).strip(),flush=True)
    sources=['source/lameduke/src/ld_v5_wire.h',
             'tools/lameduke/oracle/include/ld_world.h','tools/lameduke/oracle/include/ld_v5_io.h',
             'tools/lameduke/oracle/engine/v5_io.c','tools/lameduke/oracle/engine/v5_board.c',
             'tools/lameduke/oracle/tests/v5_io.c','tools/lameduke/oracle/tests/v5_board.c',
             'tools/lameduke/test_v5_io.py']
    receipt={'compiler':subprocess.check_output([cc,'--version'],text=True),'results':results,
             'source_sha256':{p:hashlib.sha256((ROOT/p).read_bytes()).hexdigest() for p in sources},
             'assets_sha256':{n:hashlib.sha256((assets/(n+'.MAP')).read_bytes()).hexdigest() for n in MAPS}}
    (out/'receipt.json').write_text(json.dumps(receipt,indent=2)+'\n')
    print(out/'receipt.json')

if __name__=='__main__':
    (ROOT/'obj/lameduke/v5-io').mkdir(parents=True,exist_ok=True)
    main()
