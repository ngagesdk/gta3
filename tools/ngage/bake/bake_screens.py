"""Full-screen images (boot splash, loading screens, island splashes, menu
backgrounds) -> N-Gage screen files, drawn pixel for pixel into the back
buffer by src/liberty/core/NgScreens.cpp instead of as stretched textures.

usage: bake_screens.py <png dir> <outdir> [--no-dither]

Every <png dir>/<name>.png must be 176x208 (the screen); it becomes
<outdir>/<name>.ngs. The names are the ones the game asks for (see
tools/ngage/extract_screens.py, screens.txt): boot (the N-Gage boot splash),
loadsc0..loadsc25, splash1..splash3, mainsc1/mainsc2, mainmenu24,
singleplayer24, playersetup24, findgame24.

.ngs layout (little endian):
  char  magic[4] = "NGS1"
  u16   width, height
  u16   colours (1..256), reserved 0
  u16   palette[colours]   0x0RGB, the display's 12-bit colour
  u8    pixels[width * height], row by row, palette indices
176x208 with 256 colours: 37,132 bytes.

The images go to 12 bits per pixel (with a 4x4 ordered dither unless
--no-dither) and then to at most 256 colours (median cut). Standard library
only: no numpy or Pillow needed.
"""
import argparse, os, struct, sys, zlib

SCREEN_W, SCREEN_H = 176, 208
MAGIC = b'NGS1'

# ---------------------------------------------------------------- PNG

def read_png(path):
    """Returns (width, height, rows of (r, g, b) tuples). 8-bit RGB/RGBA/grey,
    1/2/4/8-bit palette, not interlaced; alpha is dropped (drawn over black)."""
    data = open(path, 'rb').read()
    if data[:8] != b'\x89PNG\r\n\x1a\n':
        raise ValueError('not a PNG')
    o, idat, plte, trns = 8, [], None, None
    while o < len(data):
        n, kind = struct.unpack_from('>I4s', data, o)
        body = data[o + 8:o + 8 + n]
        if kind == b'IHDR':
            w, h, depth, ctype, _, _, interlace = struct.unpack('>IIBBBBB', body)
        elif kind == b'PLTE':
            plte = [tuple(body[i:i + 3]) for i in range(0, len(body), 3)]
        elif kind == b'tRNS':
            trns = body
        elif kind == b'IDAT':
            idat.append(body)
        elif kind == b'IEND':
            break
        o += 12 + n
    if interlace:
        raise ValueError('interlaced PNG: save it without interlacing')
    channels = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}[ctype]
    if ctype != 3 and depth != 8:
        raise ValueError('%d-bit colour: save as 8 bits per channel' % depth)
    bpp = max(1, channels * depth // 8)                 # bytes per pixel for the filters
    stride = (w * channels * depth + 7) // 8
    raw = zlib.decompress(b''.join(idat))
    rows, prev = [], bytearray(stride)
    for y in range(h):
        f = raw[y * (stride + 1)]
        line = bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
        for i in range(stride):
            a = line[i - bpp] if i >= bpp else 0
            b = prev[i]
            c = prev[i - bpp] if i >= bpp else 0
            if f == 1: line[i] = (line[i] + a) & 255
            elif f == 2: line[i] = (line[i] + b) & 255
            elif f == 3: line[i] = (line[i] + (a + b) // 2) & 255
            elif f == 4:
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                line[i] = (line[i] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        prev = line
        if ctype == 3:
            per = 8 // depth
            idx = [(line[x // per] >> (8 - depth * (x % per + 1))) & ((1 << depth) - 1) for x in range(w)]
            px = [plte[i] for i in idx]
            if trns:
                px = [(0, 0, 0) if i < len(trns) and trns[i] == 0 else p for i, p in zip(idx, px)]
        elif ctype == 2:
            px = [tuple(line[3 * x:3 * x + 3]) for x in range(w)]
        elif ctype == 6:
            px = [tuple(v * line[4 * x + 3] // 255 for v in line[4 * x:4 * x + 3]) for x in range(w)]
        elif ctype == 0:
            px = [(v, v, v) for v in line[:w]]
        else:                                           # grey + alpha
            px = [(line[2 * x] * line[2 * x + 1] // 255,) * 3 for x in range(w)]
        rows.append(px)
    return w, h, rows


def write_png(path, w, h, rows):
    """rows of (r, g, b) tuples -> 8-bit RGB PNG (used by the test images)."""
    raw = b''.join(b'\0' + bytes(v for p in row for v in p) for row in rows)
    def chunk(kind, body):
        return struct.pack('>I', len(body)) + kind + body + struct.pack('>I', zlib.crc32(kind + body))
    with open(path, 'wb') as f:
        f.write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0))
                + chunk(b'IDAT', zlib.compress(raw, 9)) + chunk(b'IEND', b''))

# ---------------------------------------------------------------- colours

BAYER4 = [[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]]


def to_444(rows, dither):
    """8-bit RGB -> 12-bit 0x0RGB per pixel; the ordered dither spreads the
    rounding so gradients do not band into 16 steps."""
    out = []
    for y, row in enumerate(rows):
        line = []
        for x, (r, g, b) in enumerate(row):
            # 4-bit level = v * 15 / 255; the threshold in 1/16 of a level
            t = (BAYER4[y & 3][x & 3] + 0.5) / 16 if dither else 0.5
            c = 0
            for v in (r, g, b):
                c = c << 4 | min(15, int(v * 15 / 255 + t))
            line.append(c)
        out.append(line)
    return out


def rgb(c):
    return (c >> 8 & 15, c >> 4 & 15, c & 15)


def median_cut(counts, n):
    """counts: {0x0RGB: pixels}. Returns at most n 0x0RGB colours."""
    boxes = [list(counts.items())]
    while len(boxes) < n:
        # split the box with the widest channel range (ties: most pixels)
        best, best_key = None, None
        for i, box in enumerate(boxes):
            if len(box) < 2:
                continue
            cs = [rgb(c) for c, _ in box]
            ranges = [max(v[k] for v in cs) - min(v[k] for v in cs) for k in range(3)]
            key = (max(ranges), sum(m for _, m in box))
            if best_key is None or key > best_key:
                best, best_key = i, key
        if best is None:
            break
        box = boxes.pop(best)
        cs = [rgb(c) for c, _ in box]
        ch = max(range(3), key=lambda k: max(v[k] for v in cs) - min(v[k] for v in cs))
        box.sort(key=lambda e: rgb(e[0])[ch])
        total, run, cut = sum(m for _, m in box), 0, 1
        for i, (_, m) in enumerate(box[:-1]):           # weighted median, both halves non-empty
            run += m
            cut = i + 1
            if run * 2 >= total:
                break
        boxes += [box[:cut], box[cut:]]
    pal = []
    for box in boxes:
        total = sum(m for _, m in box)
        mean = [round(sum(rgb(c)[k] * m for c, m in box) / total) for k in range(3)]
        pal.append(mean[0] << 8 | mean[1] << 4 | mean[2])
    return sorted(set(pal))


def quantise(pixels444):
    counts = {}
    for row in pixels444:
        for c in row:
            counts[c] = counts.get(c, 0) + 1
    pal = sorted(counts) if len(counts) <= 256 else median_cut(counts, 256)
    if len(counts) <= 256:
        nearest = {c: i for i, c in enumerate(pal)}
    else:
        prgb = [rgb(p) for p in pal]
        nearest = {}
        for c in counts:
            r, g, b = rgb(c)
            nearest[c] = min(range(len(pal)), key=lambda i: (prgb[i][0] - r) ** 2 * 3 + (prgb[i][1] - g) ** 2 * 4
                             + (prgb[i][2] - b) ** 2 * 2)
    idx = bytes(nearest[c] for row in pixels444 for c in row)
    return pal, idx, len(counts)

# ---------------------------------------------------------------- .ngs

def encode_screen(png_path, dither=True):
    w, h, rows = read_png(png_path)
    if (w, h) != (SCREEN_W, SCREEN_H):
        raise ValueError('%dx%d, must be %dx%d' % (w, h, SCREEN_W, SCREEN_H))
    pal, idx, unique = quantise(to_444(rows, dither))
    data = MAGIC + struct.pack('<HHHH', w, h, len(pal), 0) + struct.pack('<%dH' % len(pal), *pal) + idx
    return data, dict(colours=len(pal), unique=unique)


def decode_screen(data):
    """.ngs -> (w, h, rows of 0x0RGB) - for the tests and previews."""
    if data[:4] != MAGIC:
        raise ValueError('not an N-Gage screen')
    w, h, n, _ = struct.unpack_from('<HHHH', data, 4)
    pal = struct.unpack_from('<%dH' % n, data, 12)
    px = data[12 + 2 * n:12 + 2 * n + w * h]
    return w, h, [[pal[px[y * w + x]] for x in range(w)] for y in range(h)]


def bake_screens(src_dir, out_dir, dither=True, log=print):
    """Every <src_dir>/*.png -> <out_dir>/<name>.ngs. Returns report lines."""
    os.makedirs(out_dir, exist_ok=True)
    report = []
    for f in sorted(os.listdir(src_dir)):
        if not f.lower().endswith('.png'):
            continue
        name = f[:-4].lower()
        try:
            data, st = encode_screen(os.path.join(src_dir, f), dither)
        except (ValueError, KeyError, zlib.error) as e:
            report.append('screens/%s: skipped (%s)' % (f, e))
            continue
        with open(os.path.join(out_dir, name + '.ngs'), 'wb') as o:
            o.write(data)
        report.append('screens/%s.ngs: %d colours (%d before), %.1f KB'
                      % (name, st['colours'], st['unique'], len(data) / 1024))
    for line in report:
        log(line)
    return report


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    ap.add_argument('src', help='directory of 176x208 PNGs')
    ap.add_argument('out', help='output directory (the game reads screens\\ in its data folder)')
    ap.add_argument('--no-dither', action='store_true', help='round to 12-bit colour without dithering')
    args = ap.parse_args()
    report = bake_screens(args.src, args.out, not args.no_dither)
    return 0 if any(l.endswith('KB') for l in report) else 1


if __name__ == '__main__':
    sys.exit(main())
