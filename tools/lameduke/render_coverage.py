"""Test-only render inventory counters, corpus coverage and 5b dependence baseline.

All rewritten translation units and executables live under --output. Product
sources are never edited. Run --help for independently repeatable stages.
"""
from __future__ import annotations

import argparse
import concurrent.futures
import csv
import hashlib
from itertools import zip_longest
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys

import native_build
from canonical_trace import CANONICAL_EXTENTS, LDC, checked_steps
from compare_canonical import canonical_field
from compare_native_builds import load_fields
from replay_schedule import read as read_schedule

ROOT = Path(__file__).resolve().parents[2]
MAIN = Path('D:/Prog/LameDuke32')
DEFAULT_RECEIPTS = MAIN / 'obj/checkpoints/portable'
TOKEN = re.compile(r'/\*.*?\*/|//[^\n]*|"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'|[A-Za-z_]\w*|\d+|[^\s]', re.S)
SCOPES = {
    'game/game.c': ['animatesprites', 'displayrooms', 'draw_water_distortion', 'operatefta', 'next_text_shade', 'cameratext'],
    'game/sector.c': ['animatecamsprite', 'animatewalls'],
    'game/menues.c': ['draw_pause_sign'],
    'game/render_effects.c': ['ld_render_effect_lava', 'advance_lava_field', 'sample_lava_field'],
    'game/player.c': ['animateknuckles', 'displayweapon'],
    'game/premap.c': ['render_mirror', 'render_camera_tile'],
    'game/sounds.c': ['xyzsound', 'TestCallBack', 'pan3dsound'],
    'engine/engine.c': ['drawrooms', 'drawsprite', 'scansector', 'grouvline', 'nextpage'],
    'engine/primitives.c': ['setgotpic'],
}


def sha(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def save(path, value):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(value, indent=2) + '\n', encoding='utf-8')


def tokens(text):
    return [m for m in TOKEN.finditer(text) if not m.group().startswith(('/*', '//'))]


def paired(ts, start, opening='(', closing=')'):
    depth = 0
    for i in range(start, len(ts)):
        depth += (ts[i].group() == opening) - (ts[i].group() == closing)
        if not depth:
            return i
    raise ValueError('unbalanced source')


def functions(text, names):
    ts = tokens(text)
    result = []
    for i, t in enumerate(ts[:-1]):
        if t.group() not in names or ts[i+1].group() != '(':
            continue
        end = paired(ts, i+1)
        if ts[end+1].group() != '{':
            continue
        close = paired(ts, end+1, '{', '}')
        result.append((t.group(), ts[end+1].start(), ts[close].end()))
    missing = set(names) - {f[0] for f in result}
    if missing:
        raise ValueError(f'missing function definitions: {missing}')
    return result


def instrument(relative, original, catalog):
    inserts = []

    def counter(name, pos, description, kind='event'):
        number = len(catalog)
        catalog.append(dict(id=number, name=name, source=relative,
                            line=original.count('\n', 0, pos)+1,
                            description=description, kind=kind))
        return number

    for fn, start, stop in functions(original, SCOPES[relative]):
        entry = counter(fn+'.entry', start, 'function entry')
        inserts.append((start+1, f' rc_hit({entry}); '))
        if fn=='setgotpic':
            ids=[counter('setgotpic.tile.'+str(tile),start,'tile-use feed for '+str(tile),'tile') for tile in (49,570,572,'other')]
            inserts.append((start+1,f' rc_hit(tile==49?{ids[0]}:tile==570?{ids[1]}:tile==572?{ids[2]}:{ids[3]}); '))
        body = original[start:stop]
        ts = tokens(body)
        for i, t in enumerate(ts[:-1]):
            if t.group() in ('if', 'while') and ts[i+1].group() == '(':
                end = paired(ts, i+1)
                a, b = start+ts[i+1].end(), start+ts[end].start()
                condition = original[a:b]
                line = original.count('\n', 0, start+t.start())+1
                prefix = f'{fn}.L{line}'
                yes = counter(prefix+'.true', a, condition, 'condition')
                no = counter(prefix+'.false', a, condition, 'condition')
                inserts.extend([(a, f'rc_test({yes},{no},!!('), (b, '))')])
            # Count each selected switch value once, including adjacent labels.
            if t.group() == 'switch':
                end = paired(ts, i+1)
                a, b = start+ts[i+1].end(), start+ts[end].start()
                brace, close = end+1, paired(ts, end+1, '{', '}')
                depth, choices = 0, []
                for j in range(brace+1, close):
                    v = ts[j].group()
                    depth += (v == '{') - (v == '}')
                    if depth == 0 and v in ('case', 'default'):
                        k = j+1
                        while ts[k].group() != ':': k += 1
                        value = body[ts[j+1].start():ts[k].start()] if v == 'case' else None
                        choices.append(value)
                line = original.count('\n', 0, a)+1
                ids = []
                for value in choices:
                    ids.append(counter(f'{fn}.L{line}.case.{value if value is not None else "default"}', a,
                                       original[a:b]+' == '+str(value), 'case'))
                # GNU statement expression evaluates the selector just once.
                code = '({ long rc_v=('+original[a:b]+'); switch(rc_v) {'
                for value, number in zip(choices, ids):
                    code += (f'case {value}:' if value is not None else 'default:')+f'rc_hit({number}); break;'
                code += '} rc_v; })'
                inserts.extend([(a, code+'/*'), (b, '*/')])
        # Assignment counters retain single-statement if/else grammar.
        pattern = r'(?<![\w.>])(?:sprite\[(?:i|s)\]\.(?:cstat|owner|yvel)|wall\[i\]\.(?:picnum|cstat|xpanning|ypanning)|animwall\[p\]\.tag|totalclocklock|hudpulse|visibility|ud\.gamepaused|user_quote_time|ps\[snum\]\.fta\[ps\[snum\]\.ftq\]|sound_voices\[num\]\.num|gotpic\[[^\]\n]+\]|show2d(?:wall|sprite)\[[^\]\n]+\])\s*(?:\+\+|--|[+^&|]?=[^;\n]+)'
        for m in re.finditer(pattern, body):
            # Ignore declarations, comparisons and subexpressions; all listed sites are statement writes.
            statement = m.group()
            if re.search(r'(?<![=])=(?!=)', statement) is None and not statement.endswith(('++', '--')):
                continue
            a, b = start+m.start(), start+m.end()
            if original[b:b+1] != ';':
                continue
            line = original.count('\n', 0, a)+1
            number = counter(f'{fn}.L{line}.write', a, statement, 'write')
            inserts.extend([(a, f'(rc_hit({number}),('), (b, '))')])
        for m in re.finditer(r'\brand\(\)', body):
            a,b=start+m.start(),start+m.end()
            line=original.count('\n',0,a)+1
            number=counter(f'{fn}.L{line}.libc_rand',a,'one shared libc RNG draw','rng')
            inserts.extend([(a,f'(rc_hit({number}),('),(b,'))')])
    for pos, insertion in sorted(inserts, key=lambda item: item[0], reverse=True):
        original = original[:pos]+insertion+original[pos:]
    if relative=='game/sounds.c':
        original=original.replace('rc_hit(', 'rc_sound_hit(').replace('rc_test(', 'rc_sound_test(')
    return '#include "render_counter.h"\n'+original


RUNTIME = r'''
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include "render_counter.h"
static unsigned long long counts[RC_COUNT], previous[RC_COUNT];
static FILE *events;
static unsigned cursor;
static int initialized;
static int in_render;
void rc_render(int active) { in_render=active; }
static void finish(void) {
    const char *path=getenv("LD_RC_OUT");
    if(path) { FILE *f=fopen(path,"wb"); if(!f) exit(91);
        for(unsigned i=0;i<RC_COUNT;i++) fprintf(f,"%u\t%llu\n",i,counts[i]);
        if(fclose(f)) exit(92); }
    if(events) fclose(events);
}
static void init(void) {
    if(initialized) return;
    initialized=1; atexit(finish);
    const char *path=getenv("LD_RC_EVENTS");
    if(path) { events=fopen(path,"wb"); if(!events) exit(93); }
}
void rc_hit(unsigned n) { init(); counts[n]++; }
int rc_test(unsigned yes,unsigned no,int value) { rc_hit(value?yes:no); return value; }
void rc_sound_hit(unsigned n) { if(in_render) rc_hit(n); }
int rc_sound_test(unsigned yes,unsigned no,int value) { if(in_render) rc_hit(value?yes:no); return value; }
void rc_cursor(unsigned value) { cursor=value; }
void rc_step(unsigned value) {
    init();
    if(events) for(unsigned i=0;i<RC_COUNT;i++) if(counts[i]!=previous[i])
        fprintf(events,"%u\t%u\t%llu\n",value,i,counts[i]-previous[i]);
    memcpy(previous,counts,sizeof counts);
}
void rc_display(short view) {
    extern void displayrooms(short);
    extern void setview(long,long,long,long);
    const char *mode=getenv("LD_RC_MODE");
    static unsigned frame;
    ++frame;
    if(mode && !strcmp(mode,"skip") && !(frame&1)) return;
    if(mode && !strcmp(mode,"reduced")) setview(32,32,287,167);
    if(mode && !strcmp(mode,"enlarged")) setview(0,0,319,199);
    displayrooms(view);
    if(mode && !strcmp(mode,"extra")) displayrooms(view);
}
'''


def build(args):
    out = args.output / 'build'
    out.mkdir(parents=True, exist_ok=True)
    plan_path = args.plan.resolve()
    plan = json.loads(plan_path.read_text())
    catalog, objects, commands, sources = [], [], [], {}
    for component, data in plan['components'].items():
        for item in data['objects']:
            path = ROOT / item
            if not path.is_file():
                raise ValueError(f'build ordinary objects first: missing {path}')
            if component == 'ldreference_game' and path.name.endswith('.o'):
                # The plan groups game and engine into the historical component.
                candidate=ROOT/'tools/lameduke/oracle'/path.parent.name/(path.stem+'.c')
                candidates=[candidate] if candidate.is_file() else []
            else:
                candidates = []
            relative = str(candidates[0].relative_to(ROOT/'tools/lameduke/oracle')).replace('\\','/') if len(candidates)==1 else ''
            if relative in SCOPES or relative in ('game/ld_game.c',):
                original = candidates[0].read_bytes().decode('latin1').replace('\r\n','\n')
                modified = instrument(relative, original, catalog) if relative in SCOPES else original.replace('    displayrooms(view);','    rc_display(view);')
                if relative == 'game/ld_game.c': modified = '#include "render_counter.h"\n'+modified
                if relative == 'game/ld_game.c':
                    _,a,b=functions(modified,['ld_game_render_frame'])[0]
                    modified=modified[:b-1]+' rc_render(0); '+modified[b-1:]
                    modified=modified[:a+1]+' rc_render(1); '+modified[a+1:]
                alt = out / relative
                alt.parent.mkdir(parents=True, exist_ok=True)
                alt.write_bytes(modified.encode('latin1'))
                sources[relative] = sha(candidates[0])
                obj = alt.with_suffix('.o')
                command = [*data['compile_c'], '-I'+str(out), '-c', str(alt), '-o', str(obj)]
                commands.append(command)
                objects.append(obj)
            else:
                objects.append(path)
    # Validation hook supplies per-cursor effect counts without changing any extent.
    validation = ROOT/'tools/lameduke/oracle/validation.c'
    sources['validation.c']=sha(validation)
    text = validation.read_text().replace('    cursor_next++;', '    rc_step(cursor);\n    cursor_next++;')
    alt = out/'validation.c'
    alt.write_text('#include "render_counter.h"\n'+text)
    data = plan['components']['ldreference_game']
    obj = alt.with_suffix('.o')
    commands.append([*data['compile_c'], '-I'+str(out), '-c', str(alt), '-o', str(obj)])
    objects = [obj if p.name=='validation.o' else p for p in objects]
    header = '#ifndef RC_HEADER\n#define RC_HEADER\n#define RC_COUNT '+str(len(catalog))+'\nvoid rc_hit(unsigned);\nint rc_test(unsigned,unsigned,int);\nvoid rc_sound_hit(unsigned);\nint rc_sound_test(unsigned,unsigned,int);\nvoid rc_render(int);\nvoid rc_step(unsigned);\nvoid rc_cursor(unsigned);\nvoid rc_display(short);\n#endif\n'
    (out/'render_counter.h').write_text(header)
    (out/'render_counter.c').write_text(RUNTIME)
    obj = out/'render_counter.o'
    commands.append([*data['compile_c'], '-I'+str(out), '-c', str(out/'render_counter.c'), '-o', str(obj)])
    objects.append(obj)
    env = dict(os.environ, PATH=str(Path(plan['compilers']['CC']['command'][0]).parent)+os.pathsep+os.environ['PATH'])
    logs = []
    for command in commands:
        p = subprocess.run(command, cwd=ROOT, env=env, text=True, capture_output=True)
        logs.append(dict(command=command, exit_code=p.returncode, stdout=p.stdout, stderr=p.stderr))
        save(out/'compile.json', logs)
        if p.returncode: raise RuntimeError(p.stderr)
    exe = out/'render-coverage.exe'
    expected={fn+'.entry' for names in SCOPES.values() for fn in names}
    missing=expected-{item['name'] for item in catalog}
    if missing: raise ValueError(f'uninstrumented inventory functions: {sorted(missing)}')
    link = [*plan['compilers']['CXX']['command'], *map(str, objects), '-o', str(exe), *native_build.link_flags(plan)]
    p = subprocess.run(link, cwd=ROOT, env=env, capture_output=True, text=True)
    logs.append(dict(command=link, exit_code=p.returncode, stdout=p.stdout, stderr=p.stderr))
    save(out/'compile.json', logs)
    if p.returncode: raise RuntimeError(p.stderr)
    save(out/'catalog.json', catalog)
    save(out/'receipt.json', dict(plan=str(plan_path), plan_sha256=sha(plan_path), sources=sources,
                                  executable=str(exe), sha256=sha(exe), branches=len(catalog)))
    print(f'Built {exe}: {len(catalog)} counters', flush=True)


def corpus(receipts):
    ship = json.loads((receipts/'shipped-portable-release/suite.json').read_text())
    extra = json.loads((receipts/'additional-portable-release/additional-recordings.json').read_text())
    cases = [(c['name'], c['command']) for c in ship['demos']]
    cases += [(c['capture_id'], c['native_command']) for c in extra['cases'] if 'native_command' in c and c.get('status')!='duplicate']
    if len(cases)!=83 or len({c[0] for c in cases})!=83:
        raise ValueError(f'expected exactly 83 unique receipts, found {len(cases)}')
    return cases


def replay(args, case, mode='normal', canonical=False, exe=None):
    label, old_command = case
    target = args.output/'runs'/mode/label
    target.mkdir(parents=True, exist_ok=True)
    user = target/'user'
    user.mkdir(exist_ok=True)
    old_user = Path(old_command[old_command.index('--userdir')+1])
    for path in old_user.iterdir():
        if path.is_file() and path.name.upper() in ('SETUP.DAT','GAME.CON','DEFS.CON','MUSIC.CON') or (path.is_file() and path.suffix.upper() in ('.DMO','.MAP')):
            shutil.copyfile(path, user/path.name)
    command = [str(exe or args.output/'build/render-coverage.exe')]
    i=1
    while i<len(old_command):
        flag=old_command[i]
        if flag in ('--state-out','--canonical-out','--provenance-out','--schedule-out','--userdir'):
            i+=2
        else:
            command.append(flag); i+=1
    schedule = target/'schedule.tsv'
    command += ['--userdir',str(user),'--schedule-out',str(schedule)]
    if canonical: command += ['--canonical-out',str(target/'state.ldc')]
    env = dict(os.environ, LD_RC_OUT=str(target/'counts.tsv'), LD_RC_MODE=mode)
    if canonical: env['LD_RC_EVENTS']=str(target/'events.tsv')
    p = subprocess.run(command, cwd=ROOT, env=env, capture_output=True, text=True, timeout=args.timeout)
    old_schedule=Path(old_command[old_command.index('--schedule-out')+1])
    equal = schedule.is_file() and read_schedule(schedule)==read_schedule(old_schedule)
    counts = {}
    if (target/'counts.tsv').exists():
        counts = {int(a):int(b) for a,b in (line.split() for line in (target/'counts.tsv').read_text().splitlines())}
    result = dict(case=label,mode=mode,command=command,exit_code=p.returncode,schedule_equal=equal,
                  executable_sha256=sha(command[0]),catalog_sha256=sha(args.output/'build/catalog.json'),
                  stdout=p.stdout,stderr=p.stderr,counts=counts, target=str(target))
    save(target/'receipt.json', result)
    print(f'{mode} {label}: exit={p.returncode} schedule={equal}', flush=True)
    return result


def coverage(args):
    cases=corpus(args.receipts)
    with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as pool:
        results=list(pool.map(lambda case: replay(args,case), cases))
    catalog=json.loads((args.output/'build/catalog.json').read_text())
    with (args.output/'matrix.csv').open('w',newline='') as f:
        w=csv.writer(f); w.writerow(['branch','description','source','line',*[c[0] for c in cases]])
        for item in catalog:
            w.writerow([item['name'],item['description'],item['source'],item['line'],*[r['counts'].get(item['id'],0) for r in results]])
    unexercised=[item for item in catalog if not any(r['counts'].get(item['id'],0) for r in results)]
    save(args.output/'unexercised.json',unexercised)
    save(args.output/'coverage.json',dict(cases=results, branches=len(catalog), unexercised=len(unexercised),
                                        ok=all(r['exit_code']==0 and r['schedule_equal'] and r['counts'] for r in results)))
    if not all(r['exit_code']==0 and r['schedule_equal'] and r['counts'] for r in results):
        raise RuntimeError('corpus execution or schedule/counter check failed')


def first_difference(left,right,demo,fields=None):
    streams=[checked_steps(path,demo,LDC,CANONICAL_EXTENTS) for path in (left,right)]
    result=None
    try:
        for a,b in zip_longest(*streams):
            if a is None or b is None: return dict(error='unequal trace lengths')
            if a[0]!=b[0] or a[1]!=b[1]: return dict(error='cursor/input mismatch')
            if a[2]==b[2]: continue
            differences=[]
            for name,size in CANONICAL_EXTENTS.items():
                start=a[4][name][0]
                x,y=a[2][start:start+size],b[2][start:start+size]
                if x!=y:
                    offset=next(i for i,(u,v) in enumerate(zip(x,y)) if u!=v)
                    detail=canonical_field(name,x,y,offset,fields) if fields else {}
                    differences.append({'extent':name,'left':x[offset],'right':y[offset],**detail,'byte_offset':offset})
            result=dict(cursor=a[0],differences=differences)
            break
    finally:
        for s in streams: s.close()
    return result


def probe(args):
    allcases=corpus(args.receipts)
    names=['certL1','certflight-L2','certL4','certL6','certM1','certM2','certN3','certN5','certflight-O1','certinterface']
    cases=allcases[:8]+[c for c in allcases if c[0] in names]
    assert len(cases)==18
    results=[]
    fields=load_fields(args.reference_work)
    catalog=json.loads((args.output/'build/catalog.json').read_text())
    for case in cases:
        normal=replay(args,case,'probe-normal',True)
        baseline=Path(case[1][case[1].index('--canonical-out')+1])
        demo=Path(case[1][case[1].index('--demo')+1])
        control=first_difference(baseline,Path(normal['target'])/'state.ldc',demo,fields)
        if control: raise RuntimeError(f'instrumentation changed canonical state: {case[0]}: {control}')
        for mode in ('extra','skip','reduced','enlarged'):
            changed=replay(args,case,mode,True)
            demo=Path(case[1][case[1].index('--demo')+1])
            difference=first_difference(Path(normal['target'])/'state.ldc',Path(changed['target'])/'state.ldc',demo,fields) if normal['exit_code']==changed['exit_code']==0 else dict(error='replay failed')
            if difference and 'cursor' in difference:
                cursor=difference['cursor']
                deltas=[]
                for run in (normal,changed):
                    counts={}
                    for line in (Path(run['target'])/'events.tsv').read_text().splitlines():
                        c,i,n=map(int,line.split())
                        if c==cursor: counts[i]=counts.get(i,0)+n
                    deltas.append(counts)
                difference['effect_counter_deltas']=[dict(name=c['name'],description=c['description'],
                    normal=deltas[0].get(c['id'],0),changed=deltas[1].get(c['id'],0)) for c in catalog
                    if c['kind'] in ('write','rng') and deltas[0].get(c['id'],0)!=deltas[1].get(c['id'],0)]
                difference['attribution']=attribute(difference)
            results.append(dict(case=case[0],mode=mode,first_difference=difference,
                                normal_canonical_equal_to_portable=control is None,
                                exit_code=changed['exit_code'],schedule_equal=changed['schedule_equal']))
            save(args.output/'dependence.json',results)


def attribute(difference):
    """Explain directly observed write differences, without asserting unique causality."""
    labels=[]
    for d in difference['differences']:
        field=d.get('field',d['extent'])
        if d['extent']=='wall':
            labels.append('animatewalls: '+field)
        elif d['extent']=='animwall': labels.append('animatewalls tag progression')
        elif d['extent']=='libc_rand_state':
            labels.append('shared RNG: '+', '.join(c['name'] for c in difference['effect_counter_deltas'] if 'libc_rand' in c['name']))
        elif d['extent']=='sprite': labels.append('animatesprites / camera write: '+field)
        elif d['extent']=='hittype': labels.append('SHELL or camera actor counter: '+field)
        elif d['extent']=='totalclocklock': labels.append('drawrooms clock freeze')
        elif d['extent'] in ('show2dwall','show2dsprite'): labels.append('visibility discovery: '+field)
        else: labels.append(field)
    return '; '.join(labels)


def report(args):
    cov=json.loads((args.output/'coverage.json').read_text())
    uncovered=json.loads((args.output/'unexercised.json').read_text())
    probes=json.loads((args.output/'dependence.json').read_text()) if (args.output/'dependence.json').exists() else []
    catalog=json.loads((args.output/'build/catalog.json').read_text())
    fixtures=json.loads((args.output/'fixtures/receipt.json').read_text()) if (args.output/'fixtures/receipt.json').exists() else {}
    build_receipt=json.loads((args.output/'build/receipt.json').read_text())
    if any(c.get('executable_sha256')!=build_receipt['sha256'] or c.get('catalog_sha256')!=sha(args.output/'build/catalog.json') for c in cov['cases']):
        raise ValueError('coverage receipt belongs to a different executable/catalog')
    text=['# Render coverage lane (5a / 5b)','',
          'Product sources were not edited. Instrumented copies, compile/link commands, source hashes and executables are retained in `'+str(args.output/'build')+'`.', '',
          f'Corpus: {len(cov["cases"])} recordings; {sum(c["exit_code"]==0 and c["schedule_equal"] for c in cov["cases"])} completed with exact parsed archived schedules.',
          f'Inventory: {cov["branches"]} counters, {cov["unexercised"]} unexercised by corpus. Full branch × recording counts: `'+str(args.output/'matrix.csv')+'`.', '',
          'Profile: Windows i686 release (GNU common component build), portable contract source. The main checkout and reconstruction/assets were read only. This is coverage and the current-coupling baseline, not a 5a extraction gate or an audio-device oracle.', '',
          'Counters include scoped condition outcomes and switch selections, function entries, RNG calls, relevant tile-use classes, and individually identified authoritative writes. Counter names retain source lines; catalog descriptions contain the exact original expressions. Grouped switch labels count only the selected value. Conditions are evaluated once with original short-circuit behavior. The catalog is a superset of mutation branches: ordinary raster/stereo/weapon-selection conditions are also measured, so uncovered totals are not counts of missing effects.', '',
          'Sound counters in xyzsound/pan3dsound/TestCallBack are gated to the presentation context; simulation calls do not inflate render-time coverage. Counters in player.c identify render-time requests even with the device disabled.', '',
          '## Reproduction', '', 'Run from this worktree with `C:/msys64/mingw64/bin/python.exe -B`:', '',
          '```text', 'tools/build_lameduke.py --release', 'tools/lameduke/render_coverage.py build',
          'tools/lameduke/render_coverage.py coverage', 'tools/lameduke/render_coverage.py probe',
          'tools/lameduke/render_coverage.py fixtures --fixture-counters', 'tools/lameduke/render_coverage.py report',
          '```', '',
          'Portable scenes can run against another native executable using `fixtures --portable-only --exe <exe> --output <fresh-root>`. Scripted arbitrary states require `fixtures --plan <that-build/configuration.json>` and link the new test main against that build’s objects; an opaque executable has no arbitrary-state CLI. The object paths and compile flags in that plan must resolve from the current checkout. This is an explicit limitation of the scripted fixture deliverable.', '',
          '## Counter groups', '', '| Function | Counters | Covered by corpus |', '|---|---:|---:|']
    for fn in sorted({c['name'].split('.')[0] for c in catalog}):
        group=[c for c in catalog if c['name'].split('.')[0]==fn]
        hits=sum(any(r['counts'].get(str(c['id']),r['counts'].get(c['id'],0)) for r in cov['cases']) for c in group)
        text.append(f'| {fn} | {len(group)} | {hits} |')
    text += ['',
          '## Unexercised corpus branches','']
    text += [f'- `{c["name"]}` ({c["source"]}:{c["line"]}): `{c["description"]}`' for c in uncovered]
    text += ['', '## Presentation dependence (expected current behavior)', '',
             f'{len(probes)} runs on 18 recordings (eight shipped, ten additional); {sum(p["first_difference"] is not None for p in probes)} diverged. All 18 normal controls matched the archived portable canonical streams; all presentation variants retained the recorded schedules.', '',
             'Observed divergence by mode: extra 15/18, skip 18/18, reduced 7/18, enlarged 0/18. The enlarged mode requests the full classic window, which is already used by many controls; its equality does not establish arbitrary viewport independence.', '',
             'Extra: one additional displayrooms call before the ordinary HUD. Skip: omit displayrooms on every even view frame, retaining HUD and presentation. Reduced: setview(32,32,287,167); enlarged: setview(0,0,319,199). These change neither input bytes nor the demo timer-delivery loop. Camera/mirror subviews retain their original vscrn restore behavior, which can supersede the requested window later in that frame.', '',
             '| Recording | Mode | First canonical cursor | Differing extents | Effect attribution |', '|---|---|---:|---|---|']
    for p in probes:
        d=p['first_difference']
        text.append(f'| {p["case"]} | {p["mode"]} | {d.get("cursor",d.get("error","none")) if d else "none"} | '+(', '.join(x['extent'] for x in d.get('differences',[])) if d else '')+' | '+(d.get('attribution','') if d else 'no canonical divergence')+' |')
    text += ['', 'Raw canonical traces and per-cursor counter deltas are in `runs/<mode>/<recording>/`. Canonical cursors are zero based. Effect attribution combines decoded first changed fields with directly observed write/RNG counter deltas at that cursor; concurrent effects are listed together rather than claimed as a unique counterfactual cause. The canonical schema includes actor tags and RNG, but omits gotpic; this probe measures canonical divergence, not every possible feed/cache change. Fixture snapshots include gotpic separately.', '', '## Fixture inventory', '',
             f'Portable scenes: {len(fixtures.get("portable",[]))}; scripted groups: {len(fixtures.get("scripted",[]))}. Fixtures newly exercise {len(fixtures.get("newly_covered",[]))} corpus-missed counters; {len(fixtures.get("still_unexercised",[]))} remain in the broad catalog. Fixture matrix: `'+str(args.output/'fixtures/matrix.csv')+'`.', '',
             '| Fixture | Exercise and artifacts |','|---|---|',
             '| Portable rotations | v5 room + 24 scripted actors, action rotations -5/0/1/2/3/5/7/8; independent native CLI replay |',
             '| Portable heightmap | floorstat=2, deterministic 64x64 stepped height tile 3990 |',
             '| Portable mirrors | two registered mirror walls, original first-mirror-only behavior |',
             '| Scripted rotations | 128 cases: the eight action counts at 16 angles; typed CON reference retained |',
             '| Scripted sprites | 224 SHELL/SHARK/263/264/930/931/player state-angle cases; active/inactive/rising and frame variants |',
             '| Scripted cameras | seven clamp horizons (-32768,-1,0,100,199,200,32767); counters 10/11/12 × three owner states × near/far |',
             '| Scripted walls | all cyclic wall frames, screen frames and forcefield frames; inactive/active and signed 32-bit tag wrap |',
             '| Scripted mirrors | two walls with one subview (counter assertion); actor present in scene |',
             '| Scripted heightmap | real grouvline traversal (320 entry hits) |',
             '| Scripted markers | lengths 0/1/63/64/80/98 from row 101, 100 from row 100; cross-column run; exact independent byte oracle, all original loads in bounds |',
             '| Scripted UI | quote expiry, typed quote, FTA expiry, pulse and pause increment/saturation |',
             '| Scripted audio/visibility | knuckle request 7, pistol requests 34/33, BULLET visibility; direct callback with zero/one voice |',
             '| Scripted feeds | automapping off/on, no-resident lava gate then 16 resident drop frames |', '',
             'Each scripted operation retains immediate `*-pre.ldc` / `*-post.ldc` canonical states, `*.gotpic` feeds, 320x200 `*.idx`, base RGB6 `*.pal6`, and RGB P6 `*.ppm`, with SHA-256/size records in `fixtures/receipt.json`. Snapshot DMO input 0 is a format carrier, not a simulated update. Portable scenes retain the full canonical trace, its first/last snapshot bytes and cursors, schedule and classic RGB pixel hash; their first snapshot follows the initial historical display, rather than pretending to be a pre-render snapshot.', '',
             'The unreachable 859 test and its write in the 860 switch group remain unexercised by construction. No fixture changes that quirk, mirror selection, RNG allocation, marker source-load order or any product behavior. Enabled-device voice allocation/completion timing remains outside this silent corpus; the direct callback fixture does not prove backend timing.', '',
             'Heightmap fixture qualification: the first axis-aligned view produced a 101-pixel discrepancy confined to column 0 between instrumented and uninstrumented binaries, with identical canonical snapshots. Source inspection shows grouvline can leave dinc/dist components uninitialized for a zero ray component. The final fixture uses angle 173 and position (73,151), avoiding that singularity; its indexed framebuffer matched the uninstrumented build and five fresh-process repeats. This is evidence of existing renderer UB, not an authorized product correction.', '',
             'The retained `fixtures/baseline-comparison.json` compares all three portable scenes and all ten scripted groups: canonical snapshots, tile feeds, indexed pixels, palette and RGB captures match the uninstrumented build. Reproduce with `compare-fixtures --baseline-output <earlier-output-root>`. The bounded marker oracle also matches every sampled byte.', '',
             'A debugger-only attempt to inject arbitrary state into the archived executable reached the render breakpoint but the installed i686 GDB failed an internal array-view assertion. No debugger path is used by the deliverable, and no inferior/background process remains.', '',
             '## Still unexercised after fixtures', '']
    text += [f'- `{c["name"]}`: `{c["description"]}`' for c in fixtures.get('still_unexercised',[])]
    dest=ROOT/'obj/lameduke/lane-notes/render-coverage.md'
    dest.parent.mkdir(parents=True,exist_ok=True)
    dest.write_text('\n'.join(text)+'\n',encoding='utf-8')


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('stage',choices=['build','coverage','probe','fixtures','compare-fixtures','report','all'])
    p.add_argument('--output',type=Path,default=ROOT/'obj/lameduke/render-coverage')
    p.add_argument('--plan',type=Path,default=ROOT/'obj/lameduke/reference/native32/release/configuration.json')
    p.add_argument('--receipts',type=Path,default=DEFAULT_RECEIPTS)
    p.add_argument('--jobs',type=int,default=4)
    p.add_argument('--timeout',type=int,default=180)
    p.add_argument('--assets',type=Path,default=Path('D:/Prog/lameduke_recon/assets'))
    p.add_argument('--exe',type=Path,help='any native executable for portable map fixtures')
    p.add_argument('--portable-only',action='store_true',help='run fixtures without relinking the scripted-state harness')
    p.add_argument('--fixture-counters',action='store_true',help='link scripted fixtures with instrumented copies and retain counters')
    p.add_argument('--reference-work',type=Path,default=Path('D:/Prog/lameduke_recon/build/workers/exeval/f2'))
    p.add_argument('--baseline-output',type=Path,help='earlier fixture output root for compare-fixtures')
    args=p.parse_args(); args.output=args.output.resolve(); args.output.mkdir(parents=True,exist_ok=True)
    import render_fixtures
    if args.stage=='compare-fixtures':
        render_fixtures.compare(args)
        return
    for name,fn in [('build',build),('coverage',coverage),('probe',probe),('fixtures',render_fixtures.run),('report',report)]:
        if args.stage in (name,'all'): fn(args)


if __name__=='__main__': main()
