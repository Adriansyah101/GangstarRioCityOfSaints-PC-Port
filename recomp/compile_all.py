import glob
import json
import os
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
RUNTIME = os.path.join(os.path.dirname(HERE), 'runtime')

HOT_FILE, HOT_LEVEL, COLD_LEVEL = 'code_hot.c', ['-O3', '-DARM_RT_INLINE'], ['-Oz']
FLAGS = ['--target=i686-w64-mingw32', '-std=c11', '-c', '-msse2', '-mfpmath=sse',
         '-fno-strict-aliasing', '-ffp-contract=off', '-fwrapv',
         '-Wall', '-Wno-unused-label', '-Wno-unused-variable', '-Wno-unused-but-set-variable',
         '-Wno-self-assign', '-Wno-unused-function']


def newer(src, obj, deps):
    if not os.path.exists(obj):
        return True
    t = os.path.getmtime(obj)
    return any(os.path.getmtime(x) > t for x in [src] + deps)


def main():
    gen, obj = sys.argv[1], sys.argv[2]
    os.makedirs(obj, exist_ok=True)
    srcs = sorted(glob.glob(os.path.join(gen, '*.c')))
    deps = [os.path.join(RUNTIME, 'arm_rt.h'), os.path.join(RUNTIME, 'hooks.h')] + \
        sorted(glob.glob(os.path.join(gen, '*.h')))
    manifest_path = os.path.join(obj, 'manifest.json')
    try:
        with open(manifest_path) as f:
            manifest = json.load(f)
    except (OSError, ValueError):
        manifest = {}
    names = {os.path.basename(s)[:-2] + '.o' for s in srcs}
    for stale in sorted(set(os.listdir(obj)) - names - {'manifest.json'}):
        if stale.endswith('.o'):
            os.remove(os.path.join(obj, stale))
    manifest = {k: v for k, v in manifest.items() if k in names}

    def one(src):
        name = os.path.basename(src)[:-2] + '.o'
        out = os.path.join(obj, name)
        cmd = (HOT_LEVEL if os.path.basename(src) == HOT_FILE else COLD_LEVEL) + FLAGS
        t = time.time()
        if manifest.get(name) == ' '.join(cmd) and not newer(src, out, deps):
            return src, 0, '', 0.0
        manifest.pop(name, None)
        p = subprocess.run(['clang'] + cmd + ['-I', RUNTIME, '-I', gen, src, '-o', out],
                           capture_output=True, text=True)
        if p.returncode == 0:
            manifest[name] = ' '.join(cmd)
        return src, p.returncode, p.stderr, time.time() - t

    t0 = time.time()
    bad = warned = built = 0
    slow = []
    with ThreadPoolExecutor(os.cpu_count() or 4) as ex:
        for src, rc, err, dt in ex.map(one, srcs):
            slow.append((dt, os.path.basename(src)))
            built += dt > 0
            if rc or err.strip():
                bad += rc != 0
                warned += rc == 0
                print('%s: rc=%d %.1fs\n%s' % (os.path.basename(src), rc, dt, err[:3000]))
    with open(manifest_path, 'w') as f:
        json.dump(manifest, f, indent=0, sort_keys=True)
    slow.sort(reverse=True)
    if built:
        print('slowest: ' + ', '.join('%s %.1fs' % (n, d) for d, n in slow[:3]))
    print('%d generated files (%d rebuilt), %d failed, %d with warnings, %.1f s' % (
        len(srcs), built, bad, warned, time.time() - t0))
    sys.exit(1 if bad else 0)


if __name__ == '__main__':
    main()
