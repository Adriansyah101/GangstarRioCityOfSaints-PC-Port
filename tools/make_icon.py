import io
import os
import struct

from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, 'iTunesArtwork')
OUT = os.path.join(ROOT, 'host', 'games', 'gangstar', 'gangstar3.ico')
SIZES = (16, 24, 32, 48, 64, 128, 256)


def bmp_entry(im):
    n = im.width
    xor = im.transpose(Image.FLIP_TOP_BOTTOM).tobytes('raw', 'BGRA')
    mask = bytes(((n + 31) // 32) * 4 * n)
    head = struct.pack('<IiiHHIIiiII', 40, n, 2 * n, 1, 32, 0, len(xor) + len(mask), 0, 0, 0, 0)
    return head + xor + mask


def png_entry(im):
    buf = io.BytesIO()
    im.save(buf, 'PNG', optimize=True)
    return buf.getvalue()


def main():
    with Image.open(SRC) as f:
        art = f.convert('RGBA')
    blobs = []
    for n in SIZES:
        im = art.resize((n, n), Image.LANCZOS)
        blobs.append(png_entry(im) if n == 256 else bmp_entry(im))
    out = bytearray(struct.pack('<HHH', 0, 1, len(SIZES)))
    off = 6 + 16 * len(SIZES)
    for n, b in zip(SIZES, blobs):
        out += struct.pack('<BBBBHHII', n & 0xff, n & 0xff, 0, 0, 1, 32, len(b), off)
        off += len(b)
    for b in blobs:
        out += b
    with open(OUT, 'wb') as fp:
        fp.write(out)
    print('%s: %d sizes, %d bytes' % (os.path.relpath(OUT, ROOT), len(SIZES), len(out)))


if __name__ == '__main__':
    main()
