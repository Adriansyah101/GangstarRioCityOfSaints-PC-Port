import json
import os
import sys
import time
from collections import Counter
from multiprocessing import Pool

from capstone import Cs, CS_ARCH_ARM, CS_MODE_ARM, CS_MODE_THUMB

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from macho import MachO
from armc import Program, Translator, Unsupported, hx, SLIDE
from gangstar_hooks import HOOKS, HOT

PER_FILE = 25000

_g = {}


def _init(exe, fjson):
    m = MachO(exe)
    data = json.load(open(fjson))
    _g['prog'] = Program(m, data)
    md = {}
    for thumb in (False, True):
        d = Cs(CS_ARCH_ARM, CS_MODE_THUMB if thumb else CS_MODE_ARM)
        d.detail = True
        md[thumb] = d
    _g['md'] = md


def apply_hook(addr, lines):
    h = HOOKS[addr]
    if h[0] == 'pre':
        return h[1] + lines
    return ['if (%s) {' % h[1]] + ['  ' + x for x in lines] + ['} else {'] + ['  ' + x for x in h[2]] + ['}']


def emit_function(prog, fn, md):
    tr = Translator(prog, fn)
    start = fn['start']
    body = []
    errors, unsup = [], Counter()
    addrs = set()
    hooked = []
    for a, e in fn['runs']:
        term, last_end = True, a
        for ins in md[fn['thumb']].disasm(prog.m.read(a, e - a), a):
            addrs.add(ins.address)
            try:
                lines, term = tr.translate(ins)
            except Unsupported as x:
                errors.append('%x %s %s: %s' % (ins.address, ins.mnemonic, ins.op_str, x))
                unsup[ins.mnemonic.split('.')[0]] += 1
                lines, term = ['TRAP(%s, TRAP_UDF); /* not translated */' % hx(ins.address + SLIDE)], True
            if ins.address in HOOKS:
                lines = apply_hook(ins.address, lines)
                hooked.append(ins.address)
            body.append((ins.address, '%s %s' % (ins.mnemonic, ins.op_str), lines))
            last_end = ins.address + ins.size
        if last_end != e:
            errors.append('%x: run decodes to %x, expected %x' % (a, last_end, e))
        if not term:
            body.append((None, 'end of code', ['TRAP(%s, TRAP_FALLOFF);' % hx(last_end + SLIDE)]))
    taken = [t for t in fn.get('taken', []) if t in addrs]
    labels = set(tr.labels) | set(taken)
    missing = sorted(t for t in labels if t not in addrs)
    for t in missing:
        errors.append('%x: jump target %x is not an instruction' % (start, t))
    name = fn.get('name')
    out = ['/* %s %s */' % ('Thumb' if fn['thumb'] else 'ARM', name)] if name else []
    out.append('void F_%x(CPU *restrict c) {' % (start + SLIDE))
    out.append('  LOCALS_IN();')
    if tr.has_sjlj:
        out.append('  SJLJ_FRAME();')
        out.append('  if (SJLJ_SETJMP()) {')
        out.append('    RELOAD_ALL();')
        out.append('    switch (c->resume_pc & ~1u) {')
        for t in taken:
            out.append('    case %s: goto L_%x;' % (hx(t + SLIDE), t + SLIDE))
        out.append('    }')
        out.append('    TRAP(%s, TRAP_RESUME);' % hx(start + SLIDE))
        out.append('  }')
    for addr, text, lines in body:
        if addr is not None and addr in labels:
            out.append('L_%x:; LABEL_HOOK();' % (addr + SLIDE))
        out.append('  /* %s %s */' % ('%x' % (addr + SLIDE) if addr is not None else '--',
                                      text.replace('*/', '* /')))
        out.extend('  ' + x for x in lines)
    for t in missing:
        out.append('L_%x: TRAP(%s, TRAP_FALLOFF);' % (t + SLIDE, hx(t + SLIDE)))
    out.append('}')
    return '\n'.join(out) + '\n', errors, tr.warn, unsup, hooked


def _work(job):
    name, fns = job
    prog, md = _g['prog'], _g['md']
    texts, errors, warns, unsup, hooked = [], [], [], Counter(), []
    for fn in fns:
        t, e, w, u, h = emit_function(prog, fn, md)
        texts.append(t)
        errors += e
        warns += w
        unsup += u
        hooked += h
    return name, texts, errors, warns, unsup, dict(prog.imports_used), hooked


HEADER = '#include "arm_rt.h"\n#include "hooks.h"\n#include "funcs.h"\n#include "imports.h"\n\n'


def write(out, name, text):
    path = os.path.join(out, name)
    if os.path.exists(path):
        with open(path, newline='') as fp:
            if fp.read() == text:
                return
    with open(path, 'w', newline='\n') as fp:
        fp.write(text)


def main():
    exe, fjson, out = sys.argv[1], sys.argv[2], sys.argv[3]
    os.makedirs(out, exist_ok=True)
    t0 = time.time()
    m = MachO(exe)
    data = json.load(open(fjson))
    funcs = data['functions']
    groups, cur, n = [], [], 0
    for f in funcs:
        cur.append(f)
        n += sum(e - a for a, e in f['runs']) // 3
        if n >= PER_FILE:
            groups.append(cur)
            cur, n = [], 0
    if cur:
        groups.append(cur)
    hot = [f for f in funcs if f['start'] + SLIDE in HOT]
    if len(hot) != len(HOT):
        sys.exit('HOT names %d addresses that start no function' % (len(HOT) - len(hot)))
    jobs = [('code_%03d.c' % i, [f for f in g if f['start'] + SLIDE not in HOT]) for i, g in enumerate(groups)]
    jobs = [j for j in jobs if j[1]] + [('code_hot.c', hot)]
    with Pool(min(os.cpu_count() or 4, 12), initializer=_init, initargs=(exe, fjson)) as pool:
        results = pool.map(_work, jobs, chunksize=1)
    errors, warns, unsup, imports, hooked = [], [], Counter(), {}, []
    for name, texts, e, w, u, imp, h in sorted(results):
        write(out, name, HEADER + ''.join(texts))
        errors += e
        warns += w
        unsup += u
        imports.update(imp)
        hooked += h
    write(out, 'funcs.h', '#pragma once\n' + ''.join('void F_%x(CPU *c);\n' % (f['start'] + SLIDE)
                                                     for f in funcs))
    write(out, 'imports.h', '#pragma once\n' + ''.join('void %s(CPU *c);\n' % c for c in sorted(imports)))
    write(out, 'imports.c', HEADER + 'typedef struct { const char *name; void (*fn)(CPU *); } ImportEntry;\n'
          'const ImportEntry rt_imports[] = {\n' +
          ''.join('  {"%s", %s},\n' % (imports[c], c) for c in sorted(imports)) +
          '};\nconst unsigned rt_import_count = %d;\n' % len(imports))
    write(out, 'imports_stub.c', HEADER + 'void rt_missing_import(CPU *c, const char *name);\n' +
          ''.join('void %s(CPU *c) { rt_missing_import(c, "%s"); }\n' % (c, imports[c]) for c in sorted(imports)))
    write(out, 'dispatch.c', HEADER + 'typedef struct { u32 addr; void (*fn)(CPU *); } DispatchEntry;\n'
          '/* slid address | Thumb bit, sorted */\nconst DispatchEntry rt_dispatch[] = {\n' +
          ''.join('  {0x%x, F_%x},\n' % ((f['start'] + SLIDE) | int(f['thumb']), f['start'] + SLIDE)
                  for f in funcs) +
          '};\nconst unsigned rt_dispatch_count = %d;\n' % len(funcs))
    reb = sorted(m.rebases)
    keep = {j[0] for j in jobs} | {'imports.c', 'imports_stub.c', 'dispatch.c'}
    for stale in sorted(set(os.listdir(out)) - keep):
        if stale.endswith('.c'):
            os.remove(os.path.join(out, stale))
    missing_hooks = sorted(set(HOOKS) - set(hooked))
    lines = ['Stage 2 code generation report',
             'functions %d, code files %d, imports used %d, rebases %d, slide 0x%x' % (
                 len(funcs), len(jobs), len(imports), len(reb), SLIDE),
             'hooks applied %s, missing %s' % (' '.join('%x' % (a + SLIDE) for a in sorted(hooked)),
                                                ' '.join('%x' % a for a in missing_hooks) or 'none'),
             'untranslated instructions %d' % sum(unsup.values()),
             '  ' + ', '.join('%s %d' % kv for kv in sorted(unsup.items(), key=lambda kv: (-kv[1], kv[0]))), '',
             'errors (%d):' % len(errors)] + ['  ' + e for e in errors[:400]] + \
            ['', 'warnings (%d):' % len(warns)] + ['  ' + w for w in warns[:400]]
    write(out, 'codegen_report.txt', '\n'.join(lines) + '\n')
    print('\n'.join(lines[:5]))
    print('%.1f s' % (time.time() - t0))


if __name__ == '__main__':
    main()
