"""Deterministic v5 overlays and executable-independent render fixture runner.

Invoked by render_coverage.py fixtures. The portable scenes run through --exe;
the scripted C states are separately linked against the supplied build plan.
"""
from __future__ import annotations
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys

from canonical_trace import CANONICAL_EXTENTS, LDC, checked_steps

ROOT=Path(__file__).resolve().parents[2]


def record(kind, **values):
    header=(ROOT/'source/lameduke/reference/include/ld_world.h').read_text()
    text=header.split('#define LD_V5_'+kind.upper()+'_FIELDS(F)')[1].split('\n\n')[0]
    types={'uint16_t':'H','int16_t':'h','int32_t':'i','uint8_t':'B','int8_t':'b'}
    fields=re.findall(r'F\((\w+), (\w+)\)',text)
    unknown=set(values)-{name for _,name in fields}
    if unknown: raise ValueError(unknown)
    return struct.pack('<'+''.join(types[t] for t,_ in fields),*[values.get(n,0) for _,n in fields])


def board(heightmap=False, mirrors=False, rotations=False):
    sector=record('sector',wallnum=4,ceilingpicnum=0,floorpicnum=183,
                  ceilingz=-16384,floorz=0,floorstat=2 if heightmap else 0,
                  floorheinum=3990 if heightmap else 0,extra=-1)
    points=[(-4096,-4096),(4096,-4096),(4096,4096),(-4096,4096)]
    walls=[]
    for i,(x,y) in enumerate(points):
        mirror=mirrors and i in (1,2)
        walls.append(record('wall',x=x,y=y,point2=(i+1)%4,picnum=570 if mirror else 819,
                            xrepeat=8,yrepeat=8,nextsector1=0 if mirror else -1,
                            nextwall1=-1,nextsector2=-1,nextwall2=-1,cstat=32 if mirror else 0,extra=-1))
    sprites=[]
    if rotations:
        for rot in range(8):
            for angle in (0,768,1536):
                sprites.append(record('sprite',x=1024+(rot//4)*512,y=(rot%4)*512-768,z=-4096,
                                      picnum=2010+rot,ang=angle,xrepeat=32,yrepeat=32,
                                      owner=-1,sectnum=0,statnum=0,extra=100))
    return (struct.pack('<iiiihhH',5,73 if heightmap else 0,151 if heightmap else 0,-8192,173 if heightmap else 0,0,1)+sector+struct.pack('<H',4)+b''.join(walls)
            +struct.pack('<H',len(sprites))+b''.join(sprites)+struct.pack('<H',0))


def art():
    first,last=2003,3990
    pixels={i:bytes((32+(x+y+i)%128 for x in range(32) for y in range(32))) for i in range(2010,2034)}
    pixels[3990]=bytes(8+((x//8+y//8)%4)*8 for x in range(64) for y in range(64))
    dimensions=[64 if i==3990 else 32 if i in pixels else 0 for i in range(first,last+1)]
    return (struct.pack('<4i',1,4096,first,last)+struct.pack('<'+'h'*len(dimensions),*dimensions)*2
            +b'\0'*(4*len(dimensions))+b''.join(pixels.get(i,b'') for i in range(first,last+1)))


def overlay(user,assets,scene='base'):
    user.mkdir(parents=True,exist_ok=True)
    (user/'L1.MAP').write_bytes(board(scene=='heightmap',scene=='mirrors',scene=='rotations'))
    original=(assets/'GAME.CON').read_bytes()
    extra='\nmove RCSTOP 0 0\n'
    for i,rotation in enumerate([-5,0,1,2,3,5,7,8]):
        extra+=f'action RCA{i} 0 1 {rotation} 1 10\nactor {2010+i} 100 RCA{i} RCSTOP 0\n break\nenda\n'
    (user/'GAME.CON').write_bytes(original+extra.encode())
    (user/'TILES008.ART').write_bytes(art())
    # Fresh stock settings copied from assets, never from another fixture run.
    if (assets/'SETUP.DAT').exists(): shutil.copyfile(assets/'SETUP.DAT',user/'SETUP.DAT')


def demo(path,count=32):
    path.write_bytes(struct.pack('<BBBI',0,0,1,count)+bytes(count*3)+bytes([4])*count+bytes(count*4))


def digest(path): return hashlib.sha256(path.read_bytes()).hexdigest()


def load_plan(path):
    """Locate the build cwd from plan paths, without changing any build products."""
    path=path.resolve(strict=True)
    plan=json.loads(path.read_text())
    items=[Path(p) for data in plan['components'].values() for p in data['objects']]
    relative=[p for p in items if not p.is_absolute()]
    candidates=list(dict.fromkeys([path.parent,*path.parents,ROOT]))
    cwd=next((p for p in candidates if (p/'source/lameduke').is_dir()
              and all((p/item).is_file() for item in relative)),None)
    if cwd is None:
        raise FileNotFoundError(f'Cannot resolve build object paths from plan {path}; build the requested profile first')
    objects=[(cwd/p).resolve(strict=True) for p in items]
    env=os.environ.copy()
    compilers={}
    for kind in ('CC','CXX'):
        command=list(plan['compilers'][kind]['command'])
        name=command[0]
        candidates=[cwd/Path(name)]
        for lookup in (name,Path(name).name):
            found=shutil.which(lookup)
            if found: candidates.append(Path(found))
        # The Python interpreter may be installed alongside the toolchain.
        candidates.append(Path(sys.executable).parent/Path(name).name)
        expected=plan['compilers'][kind].get('machine')
        errors=[]
        for candidate in dict.fromkeys(candidates):
            if not candidate.is_file(): continue
            local=dict(env,PATH=str(candidate.resolve().parent)+os.pathsep+env.get('PATH',''))
            try:
                machine=subprocess.check_output([str(candidate),*command[1:],'-dumpmachine'],cwd=cwd,
                                                env=local,text=True,stderr=subprocess.STDOUT).strip()
            except (OSError,subprocess.CalledProcessError) as error:
                errors.append(str(error)); continue
            if expected and machine!=expected:
                errors.append(f'{candidate}: target {machine}, expected {expected}'); continue
            compilers[kind]=[str(candidate.resolve()),*command[1:]]
            env=local
            break
        else:
            raise FileNotFoundError(f'Cannot find usable {kind} compiler {name!r} for {expected}: '+ '; '.join(errors))
    link=list(plan['link_command'])
    prefix=plan['compilers']['CXX']['command']
    if link[:len(prefix)]!=prefix: raise ValueError('plan link command does not start with its CXX command')
    flags=[]; i=len(prefix)
    while i<len(link):
        value=link[i]
        if value=='-o': i+=2; continue
        if not value.startswith('-') and (cwd/value).resolve() in objects:
            i+=1; continue
        flags.append(value); i+=1
    components = plan['components']
    reference = components.get('ldreference_game') or components['lameduke_game']
    return dict(plan=plan,path=path,cwd=cwd,objects=objects,compilers=compilers,env=env,
                link_flags=flags,reference=reference)


def build_harness(args,root,context):
    plan=context['plan']
    data=context['reference']
    obj=root/'render_fixtures.o'; exe=root/'render-fixtures.exe'
    objects=[p for p in context['objects'] if p.name!='main.o']
    flags=[]
    if any(p.name=='render_effects.o' for p in objects): flags.append('-DLD_FIXTURE_RENDER_EFFECTS=1')
    if args.fixture_counters:
        build=args.output/'build'
        replacements={p.name:p for p in build.rglob('*.o')}
        objects=[replacements.get(p.name,p) for p in objects]
        objects.append(build/'render_counter.o')
        flags+=['-DLD_RENDER_COUNTERS=1','-I'+str(build)]
    cc=list(data['compile_c'])
    prefix=plan['compilers']['CC']['command']
    if cc[:len(prefix)]!=prefix: raise ValueError('plan compile command does not start with its CC command')
    cc=[*context['compilers']['CC'],*cc[len(prefix):]]
    commands=[]
    if not args.portable_only:
        commands+=[[*cc,*flags,'-c',str(ROOT/'source/lameduke/reference/tests/render_fixtures.c'),'-o',str(obj)],
                   [*context['compilers']['CXX'],str(obj),*map(str,objects),
                    '-o',str(exe),*context['link_flags']]]
    portable=args.exe.resolve(strict=True) if args.exe else root/'portable-runner.exe'
    if not args.exe:
        # Link the plan's existing main and every component, including render_effects.
        # The checkpoint executable and all original objects remain untouched.
        commands.append([*context['compilers']['CXX'],*map(str,context['objects']),
                         '-o',str(portable),*context['link_flags']])
    receipt=[]
    for command in commands:
        try:
            p=subprocess.run(command,cwd=context['cwd'],env=context['env'],capture_output=True,text=True)
        except OSError as error:
            receipt.append(dict(command=command,cwd=str(context['cwd']),launch_error=str(error)))
            (root/'build.json').write_text(json.dumps(receipt,indent=2)+'\n')
            raise RuntimeError(f'Cannot launch {command[0]}: {error}') from error
        receipt.append(dict(command=command,exit_code=p.returncode,stdout=p.stdout,stderr=p.stderr))
        (root/'build.json').write_text(json.dumps(receipt,indent=2)+'\n')
        if p.returncode: raise RuntimeError(p.stderr)
    return exe,portable


def run(args):
    root=args.output/'fixtures'; root.mkdir(parents=True,exist_ok=True)
    context=load_plan(args.plan)
    harness,exe=build_harness(args,root,context)
    assets=args.assets.resolve(); receipt={'portable':[],'scripted':[],
        'plan':str(args.plan.resolve()),'plan_sha256':digest(args.plan),
        'fixture_source_sha256':digest(ROOT/'source/lameduke/reference/tests/render_fixtures.c'),
        'generator_sha256':digest(Path(__file__))}
    receipt['build_cwd']=str(context['cwd'])
    receipt['portable_executable_sha256']=digest(exe)
    for scene in ('rotations','heightmap','mirrors'):
        target=root/'portable'/scene; user=target/'user'; overlay(user,assets,scene)
        dmo=target/'fixture.dmo'; demo(dmo)
        command=[str(exe),'--headless','--debug','--data',str(assets),'--userdir',str(user),'--demo',str(dmo),
                 '--canonical-out',str(target/'state.ldc'),'--schedule-out',str(target/'schedule.tsv'),
                 '--screenshot',str(target/'classic.ppm')]
        env=dict(context['env'],LD_RC_OUT=str(target/'counts.tsv'))
        p=subprocess.run(command,cwd=context['cwd'],env=env,capture_output=True,text=True,timeout=args.timeout)
        case=dict(scene=scene,command=command,exit_code=p.returncode,stdout=p.stdout,stderr=p.stderr)
        if p.returncode==0:
            first,last=None,None
            for step in checked_steps(target/'state.ldc',dmo,LDC,CANONICAL_EXTENTS):
                if first is None: first=step
                last=step
            if first is None: raise RuntimeError('empty fixture canonical trace')
            for label,step in [('pre',first),('post',last)]:
                (target/(label+'.canonical')).write_bytes(step[2])
                case[label]=dict(cursor=step[0],sha256=digest(target/(label+'.canonical')))
            ppm=(target/'classic.ppm').read_bytes()
            if not ppm.startswith(b'P6\n320 200\n255\n') or len(ppm)!=192015:
                raise ValueError('expected classic 320x200 P6 screenshot')
            case['framebuffer_rgb_sha256']=hashlib.sha256(ppm[15:]).hexdigest()
            case['ppm_sha256']=digest(target/'classic.ppm')
            case['canonical_layout']=CANONICAL_EXTENTS
        receipt['portable'].append(case)
        print('portable fixture',scene,p.returncode,flush=True)
    if not args.portable_only:
        receipt['harness_sha256']=digest(harness)
        for name in ('rotations','sprites','cameras','walls','mirrors','heightmap','marker','ui','audio','feeds'):
            target=root/'scripted'/name; overlay(target,assets)
            dmo=target/'snapshot.dmo'; demo(dmo,2)
            command=[str(harness),str(assets),str(target),str(dmo),name]
            env=dict(context['env'],LD_RC_OUT=str(target/'counts.tsv'))
            p=subprocess.run(command,cwd=context['cwd'],env=env,capture_output=True,text=True,timeout=args.timeout)
            case=dict(case=name,command=command,exit_code=p.returncode,stdout=p.stdout,stderr=p.stderr,
                      artifacts={f.name:dict(bytes=f.stat().st_size,sha256=digest(f)) for f in target.iterdir()
                                 if f.suffix in ('.ldc','.idx','.ppm','.gotpic','.pal6')})
            receipt['scripted'].append(case)
            print('scripted fixture',name,p.returncode,flush=True)
            if name=='marker' and p.returncode==0:
                for file in target.glob('marker*.idx'):
                    image=bytearray([17])*64000
                    if file.stem=='marker-cross-column':
                        for y in range(180,200): image[y*320]=255
                        for y in range(99,119): image[y*320+1]=255
                    else:
                        size=int(file.stem.split('-')[1]); start=100 if size==100 else 101
                        for y in range(start,start+size): image[y*320+40]=255
                    run=0; source=None
                    for x in range(320):
                        for y in range(99,200):
                            index=x+y*320
                            if image[index]!=255: run=0; continue
                            if run==0: run=1; source=index-320
                            assert 0<=source<64000, 'fixture violates historical sample bounds'
                            value=(image[source]&31)+96-(run>>1)
                            if run>63 or value<96 or value>128: value=96
                            image[index]=value; source-=320; run+=1
                    if image!=file.read_bytes(): raise AssertionError('marker oracle mismatch: '+str(file))
                case['bounded_marker_oracle_equal']=True
    receipt['ok']=all(c['exit_code']==0 for c in receipt['portable']+receipt['scripted'])
    catalog_file=args.output/'build/catalog.json'
    if args.fixture_counters and catalog_file.exists():
        catalog=json.loads(catalog_file.read_text())
        counts={}
        for path in root.rglob('counts.tsv'):
            counts[str(path.relative_to(root))]={int(a):int(b) for a,b in (line.split() for line in path.read_text().splitlines())}
        import csv
        with (root/'matrix.csv').open('w',newline='') as f:
            writer=csv.writer(f); writer.writerow(['branch',*counts])
            for item in catalog: writer.writerow([item['name'],*[c.get(item['id'],0) for c in counts.values()]])
        uncovered=json.loads((args.output/'unexercised.json').read_text()) if (args.output/'unexercised.json').exists() else catalog
        receipt['newly_covered']=[i['name'] for i in uncovered if any(c.get(i['id'],0) for c in counts.values())]
        receipt['still_unexercised']=[i for i in uncovered if not any(c.get(i['id'],0) for c in counts.values())]
        def hits(group, name):
            item=next(c for c in catalog if c['name']==name)
            return counts['scripted/'+group+'/counts.tsv'].get(item['id'],0)
        proofs={
            'first_mirror_only':hits('mirrors','render_mirror.entry')==1 and hits('mirrors','render_camera_tile.entry')==1,
            'heightmap_traversed':hits('heightmap','grouvline.entry')>0,
            'negative_rotation':all(hits('rotations',c['name'])>0 for c in catalog
                                    if c['name'].startswith('animatesprites.') and c['description']=='l < 0'),
            'rotation_types':all(hits('rotations',c['name'])>0 for c in catalog
                                 if c['name'].startswith('animatesprites.') and c['kind']=='case'),
            'clamp_extremes':all(hits('cameras',c['name'])>0 for c in catalog if c['name'].startswith('displayrooms.')
                                 and c['kind']=='condition' and c['description'] in ('sprite[s].yvel < 0','sprite[s].yvel > 199')),
            'unreachable_859_preserved':all(not any(c.get(i['id'],0) for c in counts.values()) for i in catalog
                                           if i['description'] in ('wall[i].picnum == 859','wall[i].picnum = 860')
                                           and (i['kind']=='write' or i['name'].endswith('.true'))),
        }
        receipt['counter_assertions']=proofs
        receipt['ok']=receipt['ok'] and all(proofs.values())
    (root/'receipt.json').write_text(json.dumps(receipt,indent=2)+'\n')
    if not receipt['ok']: raise RuntimeError('fixture failure; see '+str(root/'receipt.json'))


def compare(args):
    if not args.baseline_output: raise ValueError('--baseline-output is required')
    left=json.loads((args.baseline_output/'fixtures/receipt.json').read_text())
    right=json.loads((args.output/'fixtures/receipt.json').read_text())
    result={'portable':[],'scripted':[]}
    if not left['ok'] or not right['ok']: raise ValueError('cannot compare failed fixtures')
    for key,label in [('portable','scene'),('scripted','case')]:
        a={c[label]:c for c in left[key]}; b={c[label]:c for c in right[key]}
        if a.keys()!=b.keys(): raise ValueError('fixture case sets differ')
        for name,x in a.items():
            y=b[name]
            equal=(all(x[k]==y[k] for k in ('pre','post','framebuffer_rgb_sha256'))
                   if key=='portable' else x['artifacts']==y['artifacts'])
            result[key].append(dict(case=name,equal=equal,
                                    artifact_count=len(x.get('artifacts',{}))))
    result['ok']=all(c['equal'] for cases in result.values() for c in cases)
    (args.output/'fixtures/baseline-comparison.json').write_text(json.dumps(result,indent=2)+'\n')
    if not result['ok']: raise AssertionError('fixture baseline mismatch')
    print('Fixture baselines equal: '+str(sum(len(v) for k,v in result.items() if isinstance(v,list)))+' groups')
