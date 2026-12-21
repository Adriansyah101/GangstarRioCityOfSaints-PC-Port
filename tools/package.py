import hashlib
import os
import re
import struct
import sys
import time
import zipfile
import zlib

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(ROOT, 'build')
UPDATE_H = os.path.join(ROOT, 'host', 'games', 'gangstar', 'update.h')
PREFIX = 'GangstarRioCityOfSaints-PC-Port-'
SUFFIX = '-Windows-x86'
SUMS = 'SHA256SUMS.txt'
FILES = (('gangstar3.exe', BUILD), ('SDL3.dll', BUILD), ('README.md', ROOT), ('LICENSE', ROOT))
FOLDERS = ('gangstar3.app', 'music')
KEEP = ('gangstar3.exe', 'SDL3.dll', 'README.md')
NEEDED = ('gangstar3.exe', 'SDL3.dll')
RT_ICON = 3
RT_GROUP_ICON = 14


def port_version():
    m = re.search(r'#define PORT_VERSION "(V\d+\.\d+\.\d+)"', open(UPDATE_H).read())
    if not m:
        sys.exit('PORT_VERSION not found in %s' % UPDATE_H)
    return m.group(1)


def resource_types(path):
    d = open(path, 'rb').read()
    pe = struct.unpack_from('<I', d, 0x3c)[0]
    if d[pe:pe + 4] != b'PE\0\0':
        sys.exit('%s is not a PE file' % path)
    nsec, = struct.unpack_from('<H', d, pe + 6)
    opt_size, = struct.unpack_from('<H', d, pe + 20)
    opt = pe + 24
    if struct.unpack_from('<H', d, opt)[0] != 0x10b:
        sys.exit('%s is not a 32-bit PE file' % path)
    rva, size = struct.unpack_from('<II', d, opt + 96 + 2 * 8)
    if not rva or not size:
        return set()
    for i in range(nsec):
        s = opt + opt_size + 40 * i
        vsize, vaddr, rawsize, raw = struct.unpack_from('<IIII', d, s + 8)
        if vaddr <= rva < vaddr + max(vsize, rawsize):
            base = raw + rva - vaddr
            named, ids = struct.unpack_from('<HH', d, base + 12)
            return {struct.unpack_from('<I', d, base + 16 + 8 * k)[0] for k in range(named, named + ids)}
    return set()


def write_zip(path, top, inputs, stamp):
    with zipfile.ZipFile(path, 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        z.writestr(zipfile.ZipInfo(top + '/', stamp), b'')
        for name, src in inputs:
            info = zipfile.ZipInfo(top + '/' + name, stamp)
            info.compress_type = zipfile.ZIP_DEFLATED
            info.external_attr = 0o644 << 16
            with open(src, 'rb') as f:
                z.writestr(info, f.read(), compresslevel=9)
        for name in FOLDERS:
            z.writestr(zipfile.ZipInfo(top + '/' + name + '/', stamp), b'')


def port_unzip(z):
    e = len(z) - 22
    stop = max(len(z) - 65557, 0)
    while e > stop and struct.unpack_from('<I', z, e)[0] != 0x06054b50:
        e -= 1
    if len(z) < 22 or struct.unpack_from('<I', z, e)[0] != 0x06054b50:
        sys.exit('verify: not a zip archive')
    count, off = struct.unpack_from('<H', z, e + 10)[0], struct.unpack_from('<I', z, e + 16)[0]
    top, out, p = '', {}, off
    for _ in range(count):
        if struct.unpack_from('<I', z, p)[0] != 0x02014b50:
            sys.exit('verify: damaged zip directory')
        flags, method = struct.unpack_from('<HH', z, p + 8)
        crc, csize, usize, nl, extra, cl = struct.unpack_from('<IIIHHH', z, p + 16)
        loc, = struct.unpack_from('<I', z, p + 42)
        name = z[p + 46:p + 46 + nl].decode('ascii')
        p += 46 + nl + extra + cl
        if not top:
            if '/' not in name:
                sys.exit('verify: the first entry %s has no top-level folder' % name)
            top = name.split('/', 1)[0]
        if not name.startswith(top + '/') or name[len(top) + 1:] not in KEEP:
            continue
        if flags & 1 or method not in (0, 8) or struct.unpack_from('<I', z, loc)[0] != 0x04034b50:
            sys.exit('verify: unsupported zip entry %s' % name)
        nlen, xlen = struct.unpack_from('<HH', z, loc + 26)
        raw = z[loc + 30 + nlen + xlen:loc + 30 + nlen + xlen + csize]
        data = raw if method == 0 else zlib.decompress(raw, -15)
        if len(data) != usize or zlib.crc32(data) != crc:
            sys.exit('verify: bad data in %s' % name)
        out[name[len(top) + 1:]] = data
    for name in NEEDED:
        if name not in out:
            sys.exit('verify: %s is missing from the top-level folder' % name)
    return top, out


def sums_digest(text, name):
    for line in text.splitlines():
        m = re.match(r'([0-9A-Fa-f]{64})[ \t*]+(.*)$', line)
        if m and m.group(2) == name:
            return m.group(1).lower()
    return None


def main():
    if len(sys.argv) != 2:
        sys.exit('usage: package.py <output folder>')
    out_dir = os.path.abspath(sys.argv[1])
    if os.path.commonpath([out_dir, BUILD]) == BUILD:
        sys.exit('the output folder must be outside build')
    inputs = [(name, os.path.join(where, name)) for name, where in FILES]
    for name, src in inputs:
        if not os.path.isfile(src):
            sys.exit('missing %s' % src)
    types = resource_types(inputs[0][1])
    if RT_ICON not in types or RT_GROUP_ICON not in types:
        sys.exit('gangstar3.exe has no icon resource; build it with host/games/gangstar/gangstar3.ico present')
    tag = port_version()
    top = PREFIX + tag + SUFFIX
    zip_name = top + '.zip'
    os.makedirs(out_dir, exist_ok=True)
    zip_path = os.path.join(out_dir, zip_name)
    stamp = time.localtime(os.path.getmtime(inputs[0][1]))[:6]
    write_zip(zip_path, top, inputs, stamp)
    blob = open(zip_path, 'rb').read()
    digest = hashlib.sha256(blob).hexdigest()
    sums_path = os.path.join(out_dir, SUMS)
    with open(sums_path, 'w', newline='') as f:
        f.write('%s  %s\n' % (digest, zip_name))
    got_top, files = port_unzip(blob)
    if got_top != top:
        sys.exit('verify: top-level folder %s, expected %s' % (got_top, top))
    for name, src in inputs:
        if name in KEEP and files.get(name) != open(src, 'rb').read():
            sys.exit('verify: %s differs from %s' % (name, src))
    if sums_digest(open(sums_path, newline='').read(), zip_name) != digest:
        sys.exit('verify: %s has no line for %s' % (SUMS, zip_name))
    print('%s: %.1f MB, sha256 %s' % (zip_name, len(blob) / 1048576.0, digest))
    print('%s written; verified %s' % (SUMS, ', '.join(sorted(files))))


if __name__ == '__main__':
    main()
