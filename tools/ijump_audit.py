import json
import os
import sys
from collections import Counter

from capstone import Cs, CS_ARCH_ARM, CS_MODE_ARM, CS_MODE_THUMB
from capstone import arm as A

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, 'recomp'))
from macho import MachO

LOOKBACK = 12


def main():
    m = MachO(os.path.join(ROOT, 'build', 'obj_cache', 'gangstar3.armv7'))
    data = json.load(open(os.path.join(ROOT, 'analysis', 'stage1', 'functions.json')))
    md = {}
    for t in (False, True):
        d = Cs(CS_ARCH_ARM, CS_MODE_THUMB if t else CS_MODE_ARM)
        d.detail = True
        md[t] = d
    kinds = Counter()
    lines = []
    for f in data['functions']:
        if not f['ijumps']:
            continue
        ins = []
        for a, b in f['runs']:
            ins.extend(md[f['thumb']].disasm(m.read(a, b - a), a))
        by_addr = {x.address: i for i, x in enumerate(ins)}
        pushes = any(x.id in (A.ARM_INS_PUSH, A.ARM_INS_STMDB) and
                     any(o.type == A.ARM_OP_REG and o.reg == A.ARM_REG_LR for o in x.operands) for x in ins)
        for site in f['ijumps']:
            i = by_addr.get(site)
            if i is None:
                kinds['site not decoded'] += 1
                lines.append('%08x fn %08x  site not decoded (bad decode area)' % (site, f['start']))
                continue
            x = ins[i]
            if x.id != A.ARM_INS_BX:
                kinds['pc write (bad decode)'] += 1
                lines.append('%08x fn %08x  %s %s  -> pc write, data decoded as code' % (
                    site, f['start'], x.mnemonic, x.op_str))
                continue
            reg = x.operands[0].reg
            src = None
            restored = not pushes
            for j in range(i - 1, max(-1, i - 1 - LOOKBACK), -1):
                p = ins[j]
                if p.id == A.ARM_INS_POP or (p.id == A.ARM_INS_LDM and p.operands[0].reg == A.ARM_REG_SP):
                    restored = True
                _, wr = p.regs_access()
                if src is None and reg in wr:
                    src = p
            if src is not None and src.id in (A.ARM_INS_LDR,) and src.operands[1].mem.base != A.ARM_REG_PC:
                k = 'tail call via loaded pointer' if restored else 'jump via loaded pointer, frame live'
            elif src is not None and src.id in (A.ARM_INS_MOV,):
                k = 'tail call via register copy' if restored else 'jump via register copy, frame live'
            else:
                k = 'unresolved'
            kinds[k] += 1
            lines.append('%08x fn %08x  %-6s %-6s  %-36s  src: %s' % (
                site, f['start'], x.mnemonic, x.op_str, k,
                '%x %s %s' % (src.address, src.mnemonic, src.op_str) if src else '-'))
    out = ['indirect jump sites: %d' % sum(kinds.values())]
    out += ['  %-40s %d' % (k, n) for k, n in kinds.most_common()]
    out.append('')
    out += lines
    rep = '\n'.join(out) + '\n'
    open(os.path.join(ROOT, 'analysis', 'stage1', 'ijumps.txt'), 'w').write(rep)
    print(rep)


if __name__ == '__main__':
    main()
