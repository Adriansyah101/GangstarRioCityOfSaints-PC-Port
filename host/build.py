import glob
import json
import os
import shutil
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
RUNTIME = os.path.join(ROOT, 'runtime')
SRC_DIRS = [os.path.join(HERE, *d.split('/')) for d in ('core', 'shims', 'shims/gl', 'games/gangstar')]
CORE = SRC_DIRS[0]
BUILD = os.path.join(ROOT, 'build')
CACHE = os.path.join(BUILD, 'obj_cache')
GEN = os.path.join(CACHE, 'gen')
BRIDGES = os.path.join(CACHE, 'bridges')
OBJ_GEN = os.path.join(CACHE, 'obj')
OBJ_RT = os.path.join(CACHE, 'obj_rt')
MACHO = os.path.join(CACHE, 'gangstar3.armv7')
EXE = os.path.join(BUILD, 'gangstar3.exe')
MAP = os.path.join(CACHE, 'gangstarrio.map')
RC = os.path.join(HERE, 'games', 'gangstar', 'gangstar3.rc')
RES = os.path.join(BUILD, 'app_res.o')
ICO = RC[:-3] + '.ico'
CURSOR = os.path.join(os.path.dirname(RC), 'cursor.rgba')
ICON_ART = os.path.join(ROOT, 'iTunesArtwork')
SDL = os.path.join(HERE, 'third_party', 'SDL3')
CLANG = shutil.which('clang')
if not CLANG:
    sys.exit('clang (llvm-mingw) is not on PATH')
TOOLCHAIN = os.path.dirname(os.path.dirname(CLANG)).replace('\\', '/')
BINUTILS = r'C:\msys64\mingw32\bin'

RT_FLAGS = ['--target=i686-w64-mingw32', '-std=c11', '-O2', '-c', '-msse2', '-mfpmath=sse',
            '-fno-strict-aliasing', '-ffp-contract=off', '-fwrapv', '-ffunction-sections', '-fdata-sections',
            '-Wall', '-Wextra', '-D_WIN32_WINNT=0x0A00', '-ffile-prefix-map=%s=.' % ROOT,
            '-ffile-prefix-map=%s=llvm-mingw' % TOOLCHAIN, '-I', RUNTIME, '-I', GEN,
            '-I', os.path.join(SDL, 'include')] + [a for d in SRC_DIRS for a in ('-I', d)]
LIBS = [os.path.join(SDL, 'lib', 'libSDL3.dll.a'), '-lopengl32', '-lws2_32', '-liphlpapi', '-lwinmm', '-lgdi32',
        '-ladvapi32', '-lole32', '-lwindowscodecs', '-lshell32', '-lbcrypt', '-lmfplat', '-lmfreadwrite', '-lmfuuid', '-ldwmapi', '-lwinhttp']


def run(cmd, env=None):
    p = subprocess.run(cmd, capture_output=True, text=True, env=env, cwd=ROOT)
    return p.returncode, (p.stdout + p.stderr).strip()


def step(cmd):
    rc, out = run(cmd)
    if out:
        print(out)
    if rc:
        sys.exit(rc)


def resource_script():
    if not os.path.exists(ICO) and os.path.exists(ICON_ART):
        rc, out = run([sys.executable, '-I', os.path.join(ROOT, 'tools', 'make_icon.py')])
        print(out.splitlines()[-1] if out else 'make_icon.py exited with %d' % rc)
    if os.path.exists(ICO):
        return RC
    path = os.path.join(CACHE, 'gangstar3_noicon.rc')
    with open(path, 'w', newline='') as f:
        f.write('CURSOR_ART RCDATA "%s"\n' % CURSOR.replace('\\', '/'))
    print('no gangstar3.ico: the exe is built without an icon')
    return path


def newer(src, obj, deps):
    if not os.path.exists(obj):
        return True
    t = os.path.getmtime(obj)
    return any(os.path.getmtime(x) > t for x in [src] + deps)


def sources(pattern):
    found = sorted(f for d in [RUNTIME] + SRC_DIRS for f in glob.glob(os.path.join(d, pattern))
                   if not f[:-2].endswith('_linux'))
    names = [os.path.basename(f) for f in found]
    dup = sorted({n for n in names if names.count(n) > 1})
    if dup:
        print('the same file name in two source folders: %s' % ', '.join(dup))
        sys.exit(1)
    return found


def hide_paths(path):
    with open(path, encoding='utf-8', errors='surrogateescape', newline='') as f:
        text = f.read()
    for folder, name in ((ROOT, '.'), (TOOLCHAIN, 'llvm-mingw'), (os.path.expanduser('~'), '~')):
        for form in (folder.replace('\\', '/'), folder.replace('/', '\\')):
            text = text.replace(form, name)
    with open(path, 'w', encoding='utf-8', errors='surrogateescape', newline='') as f:
        f.write(text)


def main():
    t0 = time.time()
    py = sys.executable
    recomp = os.path.join(ROOT, 'recomp')
    step([py, '-I', os.path.join(recomp, 'bridgegen.py'), MACHO, os.path.join(CORE, 'imports.sig'), BRIDGES])
    step([py, '-I', os.path.join(recomp, 'compile_all.py'), GEN, OBJ_GEN])
    os.makedirs(OBJ_RT, exist_ok=True)
    headers = sources('*.h') + [os.path.join(GEN, 'funcs.h')]
    srcs = sources('*.c') + [os.path.join(BRIDGES, 'bridges.c')]
    asms = sources('*.S')
    manifest_path = os.path.join(OBJ_RT, 'manifest.json')
    try:
        with open(manifest_path) as f:
            manifest = json.load(f)
    except (OSError, ValueError):
        manifest = {}
    asm_flags = ['--target=i686-w64-mingw32', '-c'] + RT_FLAGS[-2 * len(SRC_DIRS):]
    jobs = []
    for src, suffix, flags in [(s, '.o', RT_FLAGS) for s in srcs] + [(s, '_s.o', asm_flags) for s in asms]:
        name = os.path.basename(src)[:-2] + suffix
        obj = os.path.join(OBJ_RT, name)
        if manifest.get(name) != ' '.join(flags) or newer(src, obj, headers):
            manifest.pop(name, None)
            jobs.append((['clang'] + flags + [src, '-o', obj], src, name, ' '.join(flags)))
    bad = 0
    with ThreadPoolExecutor(os.cpu_count() or 4) as ex:
        for (cmd, src, name, key), (rc, out) in zip(jobs, ex.map(lambda j: run(j[0]), jobs)):
            if rc or out:
                print('%s:\n%s' % (os.path.basename(src), out[:6000]))
            bad += rc != 0
            if not rc:
                manifest[name] = key
    with open(manifest_path, 'w') as f:
        json.dump(manifest, f, indent=0, sort_keys=True)
    if bad:
        print('%d runtime/host files failed' % bad)
        sys.exit(1)
    rc_src = resource_script()
    if newer(rc_src, RES, [ICO, CURSOR] if rc_src == RC else [CURSOR]):
        step(['i686-w64-mingw32-windres', rc_src, '-O', 'coff', '-o', RES])
    gen_objs = [o for o in sorted(glob.glob(os.path.join(OBJ_GEN, '*.o')))
                if os.path.basename(o) not in ('imports.o', 'imports_stub.o')]
    made = {os.path.basename(s)[:-2] + '.o' for s in srcs} | \
        {os.path.basename(s)[:-2] + '_s.o' for s in asms}
    rt_objs = [os.path.join(OBJ_RT, n) for n in sorted(made)]
    rsp = os.path.join(CACHE, 'link.rsp')
    with open(rsp, 'w') as fp:
        fp.write('\n'.join('"%s"' % o.replace('\\', '/') for o in rt_objs + gen_objs + [RES]))
    env = dict(os.environ)
    env['PATH'] = BINUTILS + os.pathsep + env['PATH']
    link = ['clang', '--target=i686-w64-mingw32', '-fuse-ld=bfd', '-mconsole',
            '-Wl,-T,' + os.path.join(CORE, 'gangstar.ld'), '-Wl,--image-base,0x10000',
            '-Wl,--disable-dynamicbase', '-Wl,--disable-reloc-section', '-Wl,--large-address-aware',
            '-Wl,--nxcompat', '-Wl,--stack,0x1000000', '-Wl,--gc-sections', '-s',
            '-Wl,-Map=' + MAP,
            '@' + rsp, '-o', EXE] + LIBS
    rc, out = run(link, env)
    if out:
        print(out[:8000])
    if rc:
        print('link failed')
        sys.exit(1)
    hide_paths(MAP)
    dll = os.path.join(SDL, 'bin', 'SDL3.dll')
    if newer(dll, os.path.join(BUILD, 'SDL3.dll'), []):
        shutil.copy2(dll, BUILD)
    print('built %s (%.1f MB) in %.1f s' % (os.path.relpath(EXE, ROOT), os.path.getsize(EXE) / 1e6, time.time() - t0))


if __name__ == '__main__':
    main()
