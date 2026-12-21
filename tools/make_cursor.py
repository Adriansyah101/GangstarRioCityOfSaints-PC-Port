import os
import random
import struct

from PIL import Image, ImageChops, ImageDraw, ImageFilter

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, 'host', 'games', 'gangstar', 'cursor.rgba')

MASTER = 256
SS = 4
FRAME = (62, 76)
SHAPE = ((8, 2), (20, 7), (32, 17), (44, 29), (53, 39), (56, 44), (52, 49), (44, 49), (33, 51), (22, 55),
         (14, 62), (8, 66), (4, 61), (3, 49), (2, 34), (3, 18), (4, 7))
SPLINE_STEPS = 24
INK_W = 1.6
RIM_W = 5.2
SHADOW_OFF = (2.6, 3.4)
SHADOW_BLUR = 1.6
SHADOW_ALPHA = 0.62
CORE_CUT = 222
CORE_JAG = 0.45
CORE_CLOSE = 9
SEED = 1966

RIM_LO = (0x2a, 0x2c, 0x22)
RIM_HI = (0x3a, 0x3d, 0x30)
RING_LO = (0xbf, 0xc2, 0xb6)
RING_HI = (0xd4, 0xd6, 0xcc)
CORE_LO = (0xf2, 0xb4, 0x18)
CORE_HI = (0xff, 0xc9, 0x26)
INK = (0x0b, 0x0e, 0x0a)

BEVEL_BLUR = 1.8
BEVEL_GAIN = 9.0
RECESS = 0.55
LIGHT_START = 0.55
LIGHT_FULL = 0.95
LIGHT_MAX = 0.12
WEAR_CUT = 0.78
WEAR_MIX = 0.22
GRAIN_RIM = 0.4
GRAIN_CORE = 0.08
RING_W = 1.1
RING_CUT = (196, 232)
RING_WORN = 0.4
CORE_SHADE = 0.75
CORE_SHADE_BLUR = 2.4
CORE_SHADE_FAR = 0.55
CORE_TILT = 0.45
ALPHA_CUT = 2


def smooth(a, b, v):
    t = min(max((v - a) / (b - a), 0.0), 1.0)
    return t * t * (3 - 2 * t)


def mix(a, b, t):
    return tuple(x + (y - x) * t for x, y in zip(a, b))


def clamp(v):
    return min(max(v, 0.0), 1.0)


def spline(points, steps):
    n = len(points)
    out = []
    for i in range(n):
        p0, p1, p2, p3 = (points[(i + k - 1) % n] for k in range(4))
        for s in range(steps):
            t = s / steps
            out.append(tuple(0.5 * (2 * p1[k] + (p2[k] - p0[k]) * t + (2 * p0[k] - 5 * p1[k] + 4 * p2[k] - p3[k]) * t * t +
                                    (3 * p1[k] - p0[k] - 3 * p2[k] + p3[k]) * t * t * t) for k in range(2)))
    return out


def noise(size, cells, rng):
    tile = Image.new('L', (cells, cells))
    tile.putdata([rng.randrange(256) for _ in range(cells * cells)])
    return tile.resize(size, Image.BICUBIC)


def masks(scale, rng):
    w, h = round(FRAME[0] * scale), round(FRAME[1] * scale)
    outline = [(x * scale, y * scale) for x, y in spline(SHAPE, SPLINE_STEPS)]
    body = Image.new('L', (w, h))
    ImageDraw.Draw(body).polygon(outline, fill=255)
    ink = body.copy()
    pen = ImageDraw.Draw(ink)
    r = INK_W * scale
    for x, y in outline:
        pen.ellipse((x - r, y - r, x + r, y + r), fill=255)
    jag = Image.blend(noise((w, h), 15, rng), noise((w, h), 41, rng), 0.45)
    jag = jag.point(lambda v: max(0, min(255, round(128 + (v - 128) * CORE_JAG))))
    depth = body.filter(ImageFilter.GaussianBlur(RIM_W * scale / 1.28))
    core = ImageChops.subtract(depth, jag, 1, 128).point(lambda v: 255 if v >= CORE_CUT else 0)
    core = core.filter(ImageFilter.MaxFilter(CORE_CLOSE)).filter(ImageFilter.MinFilter(CORE_CLOSE))
    return body, ink, ImageChops.multiply(core, body)


def floats(im):
    return [v / 255 for v in im.tobytes()]


def blur(im, r):
    return im.filter(ImageFilter.GaussianBlur(r))


def main():
    rng = random.Random(SEED)
    scale = MASTER / FRAME[1]
    size = (round(FRAME[0] * scale), MASTER)
    body, ink, core = (m.resize(size, Image.LANCZOS) for m in masks(scale * SS, rng))
    shadow = Image.new('L', size)
    shadow.paste(ink, (round(SHADOW_OFF[0] * scale), round(SHADOW_OFF[1] * scale)))
    shadow = blur(shadow, SHADOW_BLUR * scale)
    height = ImageChops.subtract(blur(body, BEVEL_BLUR * scale),
                                 blur(core, BEVEL_BLUR * scale).point(lambda v: round(v * RECESS)))
    grain = floats(Image.blend(noise(size, 64, rng), noise(size, 160, rng), 0.5))
    wear = floats(noise(size, 48, rng))
    inner = blur(body, RING_W * scale).point(lambda v: round(255 * smooth(RING_CUT[0], RING_CUT[1], v)))
    ring = ImageChops.subtract(body, inner)
    a_body, a_ink, a_core, a_shadow, hv, cs, a_ring = (floats(m) for m in
                                                        (body, ink, core, shadow, height,
                                                         blur(core, CORE_SHADE_BLUR * scale), ring))
    w, h = size
    out = []
    for y in range(h):
        for x in range(w):
            i = y * w + x
            gx = hv[i + 1] - hv[i - 1] if 0 < x < w - 1 else 0.0
            gy = hv[i + w] - hv[i - w] if 0 < y < h - 1 else 0.0
            lit = clamp(0.5 + BEVEL_GAIN * (gx + gy) / 2)
            g = grain[i] - 0.5
            rim = mix(RIM_LO, RIM_HI, clamp(lit + g * GRAIN_RIM))
            rim = mix(rim, RING_LO, LIGHT_MAX * smooth(LIGHT_START, LIGHT_FULL, lit) +
                      WEAR_MIX * smooth(WEAR_CUT, 1.0, wear[i]) * smooth(0.35, 0.7, lit))
            ring_c = mix(RING_LO, RING_HI, clamp(lit + g * GRAIN_RIM))
            worn = 1 - RING_WORN * smooth(0.55, 0.9, wear[i])
            t = clamp(1 - (x / w * CORE_TILT + y / h * (1 - CORE_TILT)) + g * GRAIN_CORE * 2)
            core_c = mix(CORE_LO, CORE_HI, smooth(0.15, 0.95, t))
            edge = (1 - cs[i]) * (1 if gx + gy < 0 else CORE_SHADE_FAR)
            core_c = mix(core_c, CORE_LO, clamp(edge * CORE_SHADE * 2))
            core_c = tuple(v * (1 + g * GRAIN_CORE) for v in core_c)
            col, alpha = (0.0, 0.0, 0.0), 0.0
            for c, a in ((INK, a_shadow[i] * SHADOW_ALPHA), (INK, a_ink[i]), (rim, a_body[i]), (ring_c, a_ring[i] * worn),
                         (core_c, a_core[i])):
                col = tuple(p * (1 - a) + q * a for p, q in zip(col, c))
                alpha = alpha * (1 - a) + a
            out.append(tuple(min(max(round(v / alpha if alpha else 0), 0), 255) for v in col) + (round(alpha * 255),))
    master = Image.frombytes('RGBA', size, bytes(v for p in out for v in p))
    master = master.crop(master.getchannel('A').point(lambda v: 255 if v > ALPHA_CUT else 0).getbbox())
    with open(OUT, 'wb') as f:
        f.write(struct.pack('<HH', master.width, master.height) + master.tobytes())
    print('%s: %dx%d' % (OUT, master.width, master.height))


if __name__ == '__main__':
    main()
