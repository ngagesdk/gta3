"""Repack GTA III PC collision files (.col, 'COLL') into the layout
CFileLoader::LoadCollisionFile reads ('COLC', ident 'CLOC'): vertices as
int16 in 1/128 m instead of float32, triangle indices as int16; spheres,
lines, boxes and bounds stay IEEE floats (converted to Q16.16 at load).

A port of the Dreamcast tool src/tools/coltool.cpp (byte-identical output).
usage: bake_collision.py in.col out.col
"""
import struct, sys


class BakeError(Exception):
    pass


def convert_col(data):
    out = bytearray()
    o = 0
    while o + 8 <= len(data):
        ident, size = struct.unpack_from('<4sI', data, o)
        if ident != b'COLL':
            if len(data) - (o + 8) < 2048:      # sector padding at the end (coltool: < 2048 left)
                break
            raise BakeError('bad collision header at %d: %r' % (o, ident))
        o += 8
        w = data[o:o + size]; o += size
        b = bytearray(w[:24 + 44])                # name, bounds, numSpheres
        p = 24 + 44
        nsph = struct.unpack_from('<h', w, 24 + 40)[0]
        b += w[p:p + 20 * nsph]; p += 20 * nsph
        nlines = struct.unpack_from('<h', w, p)[0]
        b += w[p:p + 4]; p += 4
        b += w[p:p + 24 * nlines]; p += 24 * nlines
        nboxes = struct.unpack_from('<h', w, p)[0]
        b += w[p:p + 4]; p += 4
        b += w[p:p + 28 * nboxes]; p += 28 * nboxes
        nverts = struct.unpack_from('<h', w, p)[0]
        b += w[p:p + 4]; p += 4
        for v in struct.unpack_from('<%df' % (3 * nverts), w, p):
            fix = round_half_away(v * 128)
            if not -32768 <= fix < 32767:
                raise BakeError('vertex out of range: %f' % v)
            b += struct.pack('<h', fix)
        p += 12 * nverts
        ntris = struct.unpack_from('<h', w, p)[0]
        b += w[p:p + 4]; p += 4
        for _ in range(ntris):
            i0, i1, i2 = struct.unpack_from('<iii', w, p)
            if max(i0, i1, i2) >= nverts:
                raise BakeError('triangle index out of range')
            b += struct.pack('<hhh', i0, i1, i2) + w[p + 12:p + 14]
            p += 16
        while len(b) & 3:
            b.append(0)
        out += b'COLC' + struct.pack('<I', len(b)) + b
    return bytes(out)


def round_half_away(x):
    """llround on the float product (C rounds halves away from zero)."""
    import math
    import numpy as np
    x = float(np.float32(x))
    return int(math.floor(abs(x) + 0.5)) * (1 if x >= 0 else -1)


if __name__ == '__main__':
    if len(sys.argv) != 3:
        print(__doc__); sys.exit(1)
    open(sys.argv[2], 'wb').write(convert_col(open(sys.argv[1], 'rb').read()))
