import hashlib
import os
import plistlib
import struct
import sys
from collections import Counter

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, 'recomp'))
from macho import MachO

APP = os.path.join(ROOT, 'gangstar3.app')
EXE = os.path.join(APP, 'gangstar3')
SLICE = os.path.join(ROOT, 'build', 'obj_cache', 'gangstar3.armv7')

FAT_MAGIC = 0xCAFEBABE
CPU_ARM = 12
SUB_ARMV7 = 9

ES2_MARK = ('glCreateShader', 'glUseProgram', 'glVertexAttribPointer', 'glUniformMatrix4fv')
ES1_MARK = ('glMatrixMode', 'glLoadMatrixf', 'glTexEnvf', 'glVertexPointer', 'glColorPointer', 'glEnableClientState')


def extract_slice():
    data = open(EXE, 'rb').read()
    magic = struct.unpack_from('>I', data, 0)[0]
    if magic == FAT_MAGIC:
        n = struct.unpack_from('>I', data, 4)[0]
        for i in range(n):
            cpu, sub, off, size, _ = struct.unpack_from('>5I', data, 8 + i * 20)
            if cpu == CPU_ARM and sub == SUB_ARMV7:
                data = data[off:off + size]
                break
        else:
            raise SystemExit('no armv7 slice')
        kind = 'fat, armv7 slice extracted'
    else:
        kind = 'thin, copied as is'
    if struct.unpack_from('<I', data, 0)[0] != 0xFEEDFACE:
        raise SystemExit('slice is not a 32-bit Mach-O')
    os.makedirs(os.path.dirname(SLICE), exist_ok=True)
    with open(SLICE, 'wb') as f:
        f.write(data)
    return kind, hashlib.sha256(data).hexdigest(), len(data)


def objc_classes(m):
    sec = m.section('__DATA', '__objc_classlist')
    out = []
    if not sec:
        return out
    for i in range(sec.size // 4):
        cls = m.u32(sec.addr + i * 4)
        ro = m.u32(cls + 16) & ~3
        name = m.u32(ro + 16)
        sup = m.u32(cls + 4)
        out.append((cstr(m, name), cls, sup))
    return out


def cstr(m, a):
    off = m.file_offset(a)
    if off is None:
        return '?'
    end = m.data.index(b'\0', off)
    return m.data[off:end].decode('latin1')


def bound_superclasses(m):
    names = {}
    if not m.dyld_info:
        return names
    boff, bsize = m.dyld_info[2], m.dyld_info[3]
    b = m.data[boff:boff + bsize]
    segs = [g for g in m.segments]
    i = 0
    sym = None
    seg = 0
    off = 0
    while i < len(b):
        c = b[i]
        i += 1
        op, imm = c & 0xF0, c & 0x0F
        if op == 0x00:
            continue
        if op in (0x10, 0x30):
            continue
        if op == 0x20:
            _, i = uleb(b, i)
        elif op == 0x40:
            e = b.index(b'\0', i)
            sym = b[i:e].decode('latin1')
            i = e + 1
        elif op == 0x50:
            continue
        elif op == 0x60:
            _, i = uleb(b, i)
        elif op == 0x70:
            seg = imm
            off, i = uleb(b, i)
        elif op == 0x80:
            v, i = uleb(b, i)
            off = (off + v) & 0xFFFFFFFF
        elif op == 0x90:
            names[segs[seg].vmaddr + off] = sym
            off += 4
        elif op == 0xA0:
            names[segs[seg].vmaddr + off] = sym
            v, i = uleb(b, i)
            off = (off + 4 + v) & 0xFFFFFFFF
        elif op == 0xB0:
            names[segs[seg].vmaddr + off] = sym
            off += 4 + imm * 4
        elif op == 0xC0:
            cnt, i = uleb(b, i)
            skip, i = uleb(b, i)
            for _ in range(cnt):
                names[segs[seg].vmaddr + off] = sym
                off += 4 + skip
    return names


def uleb(b, i):
    v = sh = 0
    while True:
        c = b[i]
        i += 1
        v |= (c & 0x7F) << sh
        sh += 7
        if c < 0x80:
            return v, i


def ver(v):
    return '%d.%d.%d' % (v >> 16, (v >> 8) & 0xFF, v & 0xFF)


def assets():
    ext = Counter()
    size = Counter()
    ipad = []
    retina = []
    glsl = []
    top = Counter()
    for dp, _, fs in os.walk(APP):
        rel = os.path.relpath(dp, APP)
        for f in fs:
            p = os.path.join(dp, f)
            e = os.path.splitext(f)[1].lower() or '(none)'
            n = os.path.getsize(p)
            ext[e] += 1
            size[e] += n
            top[rel.split(os.sep)[0]] += n
            if '~ipad' in f.lower():
                ipad.append(os.path.join(rel, f))
            if '@2x' in f.lower():
                retina.append(os.path.join(rel, f))
            if e in ('.glsl', '.vsh', '.fsh', '.vert', '.frag'):
                glsl.append(p)
    return ext, size, ipad, retina, glsl, top


def shader_kind(path):
    b = open(path, 'rb').read(256)
    if not b:
        return 'empty'
    def score(x):
        return sum(1 for c in x if 32 <= c < 127 or c in (9, 10, 13)) / len(x)
    inv = bytes((~c) & 0xFF for c in b)
    if score(b) > 0.95:
        return 'plain'
    if score(inv) > 0.95:
        return 'inverted'
    return 'binary'


def main():
    kind, sha, n = extract_slice()
    m = MachO(SLICE)
    out = []
    w = out.append
    w('== Bundle')
    w('app folder: %s' % os.path.basename(APP))
    pl = plistlib.load(open(os.path.join(APP, 'Info.plist'), 'rb'))
    for k in ('CFBundleIdentifier', 'CFBundleVersion', 'CFBundleShortVersionString', 'CFBundleExecutable',
              'CFBundleDisplayName', 'MinimumOSVersion', 'UIDeviceFamily', 'DTPlatformVersion', 'DTSDKName',
              'DTXcode', 'UIRequiredDeviceCapabilities', 'UISupportedInterfaceOrientations',
              'UISupportedInterfaceOrientations~ipad', 'UIStatusBarHidden', 'UIPrerenderedIcon',
              'UIApplicationExitsOnSuspend', 'UIFileSharingEnabled', 'CFBundleURLTypes'):
        if k in pl:
            w('  %-38s %r' % (k, pl[k]))
    w('')
    w('== Executable')
    w('slice: %s -> build/obj_cache/gangstar3.armv7 (%d bytes) sha256 %s' % (kind, n, sha))
    w('cpusubtype %d (armv7), flags 0x%x, PIE %s, load commands %d, uuid %s' % (
        m.cpusubtype, m.flags, m.pie, m.ncmds, m.uuid))
    w('min iOS %s, SDK %s, encryption %s' % (ver(m.min_os) if m.min_os else '?', ver(m.sdk) if m.sdk else '?',
                                             m.encryption))
    w('entry point %08x (%s, %s)' % (m.entry, 'LC_MAIN' if m.entryoff is not None else 'LC_UNIXTHREAD',
                                     'Thumb' if (m.entry_cpsr if hasattr(m, 'entry_cpsr') else 0) & 0x20 or
                                     dict(m.function_starts).get(m.entry) else 'ARM'))
    w('')
    w('segments:')
    for g in m.segments:
        w('  %-12s vm %08x-%08x size %08x  file %08x+%08x  prot %d' % (
            g.name, g.vmaddr, g.vmaddr + g.vmsize, g.vmsize, g.fileoff, g.filesize, g.prot))
    w('sections:')
    for s in m.sections:
        w('  %-12s %-22s %08x-%08x size %08x type %d' % (s.seg, s.name, s.addr, s.end, s.size, s.type))
    fs = m.function_starts
    w('')
    w('LC_FUNCTION_STARTS: %d (Thumb %d, ARM %d)' % (len(fs), sum(t for _, t in fs), sum(not t for _, t in fs)))
    nd = sum(1 for nm, t, s, d, v in m.symbols if not t & 0xE0 and (t & 0x0E) == 0x0E)
    w('symbols: %d total, %d defined, %d imports, %d stubs, %d pointer slots' % (
        len(m.symbols), nd, len(m.imports), len(m.stubs), len(m.ptr_slots)))
    if m.data_in_code:
        w('LC_DATA_IN_CODE: %d entries' % (m.data_in_code[1] // 8))
    w('')
    w('linked libraries (%d):' % len(m.dylibs))
    for d in m.dylibs:
        w('  %s%s' % (d, '  (weak)' if d in m.weak_dylibs else ''))
    imp = set(i.lstrip('_') for i in m.imports)
    es2 = [x for x in ES2_MARK if x in imp]
    es1 = [x for x in ES1_MARK if x in imp]
    gl = sorted(x for x in imp if x.startswith('gl'))
    w('')
    w('OpenGL ES: %d gl* imports; ES2 markers %s; ES1 markers %s' % (len(gl), es2, es1))
    w('  ' + ' '.join(gl))
    w('')
    cls = objc_classes(m)
    sup_names = bound_superclasses(m)
    local = {c: nm for nm, c, _ in cls}
    w('Objective-C classes defined by the game: %d' % len(cls))
    for nm, c, sup in sorted(cls):
        sname = local.get(sup) or sup_names.get(c + 4, '').replace('_OBJC_CLASS_$_', '') or '%08x' % sup
        w('  %-44s : %s' % (nm, sname))
    sysc = sorted(set(v.replace('_OBJC_CLASS_$_', '') for v in sup_names.values() if v.startswith('_OBJC_CLASS_$_')))
    w('')
    w('system Objective-C classes referenced: %d' % len(sysc))
    w('  ' + ' '.join(sysc))
    w('')
    ext, size, ipad, retina, glsl, top = assets()
    w('== Assets (%d files, %.1f MB)' % (sum(ext.values()), sum(size.values()) / 1e6))
    w('top-level folders by size:')
    for k, v in top.most_common(20):
        w('  %-34s %8.1f MB' % (k, v / 1e6))
    w('by extension:')
    for e, c in ext.most_common(40):
        w('  %-10s %6d files %9.1f MB' % (e, c, size[e] / 1e6))
    w('~ipad files: %d  %s' % (len(ipad), ipad[:12]))
    w('@2x files: %d  %s' % (len(retina), retina[:12]))
    kinds = Counter(shader_kind(p) for p in glsl)
    w('shader files: %d  %s' % (len(glsl), dict(kinds)))
    for p in glsl[:6]:
        w('  %s %s' % (os.path.relpath(p, APP), shader_kind(p)))
    rep = '\n'.join(out) + '\n'
    os.makedirs(os.path.join(ROOT, 'analysis', 'stage0'), exist_ok=True)
    with open(os.path.join(ROOT, 'analysis', 'stage0', 'recon.txt'), 'w', encoding='utf-8') as f:
        f.write(rep)
    print(rep)


if __name__ == '__main__':
    main()
