import json
import os
import sys
from collections import defaultdict

from capstone import Cs, CS_ARCH_ARM, CS_MODE_ARM, CS_MODE_THUMB
from capstone import arm as A

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, 'recomp'))
from macho import MachO

PROFILE_PTR = 0x6c1644
PROFILE_TABLE = 0x6c16e4
PROFILE_SIZE = 0xd8
CTX_AFTER = 7

LOADS = {A.ARM_INS_LDR: 'i32', A.ARM_INS_LDRB: 'u8', A.ARM_INS_LDRSB: 's8', A.ARM_INS_LDRH: 'u16',
         A.ARM_INS_LDRSH: 's16', A.ARM_INS_VLDR: 'vfp', A.ARM_INS_LDRD: 'i64'}
STORES = {A.ARM_INS_STR: 'i32', A.ARM_INS_STRB: 'u8', A.ARM_INS_STRH: 'u16', A.ARM_INS_VSTR: 'vfp'}
CLOBBER = (A.ARM_REG_R0, A.ARM_REG_R1, A.ARM_REG_R2, A.ARM_REG_R3, A.ARM_REG_R12, A.ARM_REG_LR)

FIELD_NAMES = {
    0x00: 'id', 0x04: 'name', 0x08: 'enabled', 0x0c: 'i0c', 0x10: 'i10 (PC 40000)', 0x14: 'i14',
    0x18: 'f18', 0x1c: 'i1c', 0x20: 'i20', 0x24: 'f24', 0x28: 'i28', 0x2c: 'lod list (vector)',
    0x60: 'display names (vector)', 0x78: 'platform string', 0x7c: 'i7c', 0x80: 'i80', 0x84: 'f84 (PC 0)',
    0x88: 'i88', 0x8c: 'f8c', 0xa4: 'asset swap pairs (vector)', 0xb0: 'ib0', 0xb4: 'fb4', 0xb8: 'fb8',
    0xc8: 'ic8', 0xcc: 'fcc', 0xd0: 'fd0', 0xd4: 'fd4',
}


def field_name(off):
    if off in FIELD_NAMES:
        return FIELD_NAMES[off]
    if 0x38 <= off < 0x60:
        return 'count%02x' % off
    if 0x90 <= off < 0xa4:
        return 'i%02x' % off
    if 0xbc <= off <= 0xc4:
        return 'flag%02x' % off
    return '+%02x' % off


class Audit:
    def __init__(self, exe, funcs_json):
        self.m = MachO(exe)
        self.md = {}
        for t in (False, True):
            md = Cs(CS_ARCH_ARM, CS_MODE_THUMB if t else CS_MODE_ARM)
            md.detail = True
            self.md[t] = md
        self.funcs = json.load(open(funcs_json))['functions']
        self.getters = set()
        self.access = defaultdict(list)
        self.ptr_sites = []
        self.table_sites = []
        self.seeds = defaultdict(dict)
        self.by_start = {f['start']: f for f in self.funcs}

    def insns(self, f):
        out = []
        for a, b in f['runs']:
            code = self.m.read(a, b - a)
            out.extend(self.md[f['thumb']].disasm(code, a))
        return out

    def run(self):
        for _ in range(6):
            before = (len(self.getters), sum(len(v) for v in self.seeds.values()))
            for f in self.funcs:
                self.scan(f, record=False)
            if (len(self.getters), sum(len(v) for v in self.seeds.values())) == before:
                break
        for f in self.funcs:
            self.scan(f, record=True)

    def scan(self, f, record):
        ins_list = self.insns(f)
        regs = dict(self.seeds.get(f['start'], {}))
        stack = {}
        pcmode = 4
        for k, ins in enumerate(ins_list):
            iid, ops = ins.id, ins.operands
            d = ops[0].reg if ops and ops[0].type == A.ARM_OP_REG else None
            cond = ins.cc not in (A.ARM_CC_AL, A.ARM_CC_INVALID)
            new = None
            mn = ins.mnemonic.split('.')[0]
            if mn == 'movw':
                new = ('k', ops[1].imm & 0xFFFF)
            elif mn == 'movt' and regs.get(d, (None,))[0] == 'k':
                new = ('k', (regs[d][1] & 0xFFFF) | ((ops[1].imm & 0xFFFF) << 16))
            elif iid == A.ARM_INS_ADD and len(ops) == 2 and ops[1].type == A.ARM_OP_REG and \
                    ops[1].reg == A.ARM_REG_PC and regs.get(d, (None,))[0] == 'k':
                new = ('a', (regs[d][1] + ins.address + pcmode) & 0xFFFFFFFF)
            elif iid == A.ARM_INS_MOV and len(ops) == 2 and ops[1].type == A.ARM_OP_REG and ops[1].reg in regs:
                new = regs[ops[1].reg]
            elif iid in (A.ARM_INS_ADD, A.ARM_INS_ADDW) and len(ops) == 3 and ops[1].type == A.ARM_OP_REG and \
                    ops[2].type == A.ARM_OP_IMM and regs.get(ops[1].reg, (None,))[0] in ('a', 'P'):
                v = regs[ops[1].reg]
                if v[0] == 'a':
                    new = ('a', v[1] + ops[2].imm)
                else:
                    new = ('Pf', v[1] + ops[2].imm)
                    if record:
                        self.note(f, ins_list, k, v[1] + ops[2].imm, 'addr-of', ins)
            elif iid == A.ARM_INS_LDR and len(ops) == 2 and ops[1].type == A.ARM_OP_MEM and                     ops[1].mem.base == A.ARM_REG_SP and not ops[1].mem.index and ops[1].mem.disp in stack:
                new = stack[ops[1].mem.disp]
            elif iid in LOADS and len(ops) >= 2 and ops[-1].type == A.ARM_OP_MEM:
                mem = ops[-1].mem
                base = regs.get(mem.base)
                if base and not mem.index:
                    if base[0] == 'a' and (base[1] + mem.disp) == PROFILE_PTR:
                        new = ('P', 0)
                        if record:
                            self.ptr_sites.append((f['start'], ins.address))
                    elif base[0] == 'a' and PROFILE_TABLE <= base[1] + mem.disp < PROFILE_TABLE + 0x20:
                        if record:
                            self.table_sites.append((f['start'], ins.address))
                    elif base[0] in ('P', 'Pf'):
                        off = base[1] + mem.disp
                        if record and not cond:
                            self.note(f, ins_list, k, off, LOADS[iid], ins)
                        elif record:
                            self.note(f, ins_list, k, off, LOADS[iid] + ' (cond)', ins)
            elif iid in STORES and len(ops) >= 2 and ops[-1].type == A.ARM_OP_MEM:
                mem = ops[-1].mem
                if mem.base == A.ARM_REG_SP and not mem.index and iid == A.ARM_INS_STR:
                    v = regs.get(ops[0].reg)
                    if v and v[0] in ('P', 'Pf', 'a'):
                        stack[mem.disp] = v
                    else:
                        stack.pop(mem.disp, None)
                base = regs.get(mem.base)
                if base and base[0] in ('P', 'Pf') and not mem.index and record:
                    self.note(f, ins_list, k, base[1] + mem.disp, 'WRITE ' + STORES[iid], ins)
            if iid in (A.ARM_INS_BL, A.ARM_INS_BLX):
                tgt = ops[0].imm & 0xFFFFFFFF if ops[0].type == A.ARM_OP_IMM else None
                if tgt in self.by_start and not record:
                    for r in (A.ARM_REG_R0, A.ARM_REG_R1, A.ARM_REG_R2, A.ARM_REG_R3):
                        v = regs.get(r)
                        if v and v[0] in ('P', 'Pf') and r not in self.seeds[tgt]:
                            self.seeds[tgt][r] = v
                for r in CLOBBER:
                    regs.pop(r, None)
                if tgt in self.getters:
                    regs[A.ARM_REG_R0] = ('P', 0)
                continue
            if iid == A.ARM_INS_BX and ops[0].reg == A.ARM_REG_LR and regs.get(A.ARM_REG_R0) == ('P', 0) \
                    and not cond and len(ins_list) < 16:
                self.getters.add(f['start'])
            if iid == A.ARM_INS_POP and regs.get(A.ARM_REG_R0) == ('P', 0) and len(ins_list) < 16 and \
                    any(o.type == A.ARM_OP_REG and o.reg == A.ARM_REG_PC for o in ops):
                self.getters.add(f['start'])
            _, written = ins.regs_access()
            for r in written:
                regs.pop(r, None)
            if new is not None and d is not None and not cond:
                regs[d] = new

    def note(self, f, ins_list, k, off, kind, ins):
        ctx = []
        for j in range(k + 1, min(len(ins_list), k + 1 + CTX_AFTER)):
            x = ins_list[j]
            ctx.append('%x %s %s' % (x.address, x.mnemonic, x.op_str))
        self.access[off].append({'func': f['start'], 'site': ins.address, 'kind': kind,
                                 'insn': '%s %s' % (ins.mnemonic, ins.op_str), 'after': ctx})


def main():
    exe = os.path.join(ROOT, 'build', 'obj_cache', 'gangstar3.armv7')
    fj = os.path.join(ROOT, 'analysis', 'stage1', 'functions.json')
    a = Audit(exe, fj)
    a.run()
    out = []
    w = out.append
    w('profile pointer global %08x; getters %s' % (PROFILE_PTR, ' '.join('%x' % g for g in sorted(a.getters))))
    w('callees seeded with the profile pointer or a field address: %s' % ' '.join(
        '%x(%s)' % (t, ','.join('r%d=%s+%x' % (r - A.ARM_REG_R0, v[0], v[1]) for r, v in sorted(rv.items())))
        for t, rv in sorted(a.seeds.items())))
    w('direct reads of the pointer: %d sites in %d functions' % (
        len(a.ptr_sites), len({f for f, _ in a.ptr_sites})))
    w('reads near the profile table %08x: %s' % (PROFILE_TABLE, ' '.join('%x@%x' % (s, f) for f, s in a.table_sites)))
    w('')
    for off in sorted(a.access):
        lst = a.access[off]
        w('== field +%02x %s : %d accesses in %d functions' % (off, field_name(off), len(lst),
                                                              len({x['func'] for x in lst})))
        for x in lst:
            w('  fn %x  site %x  %-6s %s' % (x['func'], x['site'], x['kind'], x['insn']))
            for c in x['after']:
                w('        ' + c)
    rep = '\n'.join(out) + '\n'
    os.makedirs(os.path.join(ROOT, 'analysis', 'stage0'), exist_ok=True)
    open(os.path.join(ROOT, 'analysis', 'stage0', 'profile_fields.txt'), 'w').write(rep)
    summary = [l for l in out if not l.startswith('        ')]
    print('\n'.join(summary[:400]))


if __name__ == '__main__':
    main()
