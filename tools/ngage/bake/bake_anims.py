"""Bake GTA III PC animations (IFP 'ANPK') into the delta-compressed 'ANPQ'
format that src/liberty/animation reads on the N-Gage (CAnimManager::LoadAnimFile,
CAnimBlendPlayer in AnimBlendSequence.h).

usage: bake_anims.py [--exact] <gamefiles/liberty> <outdir, e.g. out/ngage-data>
       bake_anims.py [--exact] --file in.ifp out.ifp

  anim/ped.ifp               converted
  anim/cuts.img + cuts.dir   *.ifp entries converted, head animations (*.anm,
                             RW HAnim streams) with their floats in Q16.16 (librw
                             reads them raw on the N-Gage, as all baked RW data);
                             cutscene camera paths (*.dat, text) copied

A faithful port of the Dreamcast converter src/tools/animtool.cpp
(StoreAnimComprFile / getDeltaCompressedData), in its float32 arithmetic.
Per sequence: rotations as three angles of a spherical quaternion form in
1/65536 turn (int8 deltas x8, escape 128 + uint16), translations as int8
deltas of 1/127 (escape 128 + int16 of 1/128, or 128 + 32768 + an absolute
value), frame times as deltas of 1/256 s, and a per-frame sign bit for the
quaternion. The N-Gage decodes it in fixed point.

'ANPQ' is the Dreamcast 'ANPV' layout with every float32 field (start and end
time, large start/end translations, absolute translation escapes) stored as
the Q16.16 int32 the device used to convert it to at run time (fx::FromFloatBits:
round half away from zero), so the decoder reads them as they are. Apart from
the ident and those fields the output matches animtool byte for byte.

Before that, key frames are thinned out (reduce_sequence): a key is dropped
when the game, which blends between neighbouring keys (slerp for rotations,
linear for translations, CAnimBlendNode), recreates it from the keys kept to
within ROT_TOLERANCE_DEG and TRANS_TOLERANCE. The format takes uneven key
spacing as it is, so the game is unchanged; the keys of the PC files are 30
a second and the N-Gage shows 6-9 frames a second. --exact (or tolerances of
0) keeps every key, and the output matches animtool again.
"""
import os, struct, sys, math
import numpy as np

f32 = np.float32
KF_ROT, KF_TRANS = 1, 2
HAS_ROT_Y, HAS_ROT_P, HAS_ROT_R = 1 << 8, 1 << 9, 1 << 10
HAS_TRANS_X, HAS_TRANS_Y, HAS_TRANS_Z = 1 << 11, 1 << 12, 1 << 13
HAS_TRANS_ANY, HAS_TRANS_LARGE, QUAT0_NEG = 7 << 11, 1 << 14, 1 << 15


def trunc_int(v):
    """C float -> integer conversion (towards zero)."""
    return int(math.trunc(float(v)))


def to_i16(v):        # static_cast<int16_t>(int) wraps
    v &= 0xFFFF
    return v - 0x10000 if v & 0x8000 else v


def fixed_angle(a):
    # static_cast<int16_t>(a * 65536 / (2 * M_PI)): float product, double divide
    return trunc_int(float(f32(a) * f32(65536)) / (2 * math.pi)) & 0xFFFF


def to_spherical(q):
    x, y, z, w = q
    A = np.sqrt(f32(w * w + x * x))
    B = np.sqrt(f32(y * y + z * z))
    return (np.arctan2(B, A), np.arctan2(x, w), np.arctan2(z, y))      # theta, phi, psi (float32)


def from_spherical_fixed(y, p, r):
    ty, tp, tr = (y / 65536.0) * 2 * math.pi, (p / 65536.0) * 2 * math.pi, (r / 65536.0) * 2 * math.pi
    # float(y / 65536.0f) * 2 * M_PI in the tool: the division is float, the rest double
    ty = float(f32(y) / f32(65536.0)) * 2 * math.pi
    tp = float(f32(p) / f32(65536.0)) * 2 * math.pi
    tr = float(f32(r) / f32(65536.0)) * 2 * math.pi
    w = f32(math.cos(ty) * math.cos(tp)); x = f32(math.cos(ty) * math.sin(tp))
    yy = f32(math.sin(ty) * math.cos(tr)); z = f32(math.sin(ty) * math.sin(tr))
    return (x, yy, z, w)


def dot(a, b):
    return f32(a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3])


class Writer(bytearray):
    def i8(self, v):
        v = trunc_int(v); assert -127 <= v <= 127; self += struct.pack('<b', v)
    def u8(self, v):
        v = trunc_int(v); assert 0 <= v <= 255; self += struct.pack('<B', v)
    def i16(self, v):
        v = trunc_int(v); assert -32767 <= v <= 32767; self += struct.pack('<h', v)
    def u16(self, v):
        v = trunc_int(v); assert 0 <= v <= 65535; self += struct.pack('<H', v)
    def q(self, v):
        self += struct.pack('<i', q16_value(v))


def q16_value(v):
    """float32 value -> Q16.16 int32, as fx::FromFloatBits converts it (exact
    product, halves away from zero, saturated to +-0x7FFFFFFF, NaN -> 0)."""
    x = float(f32(v)) * 65536.0
    if math.isnan(x):
        return 0
    r = min(int(math.floor(abs(x) + 0.5)) if math.isfinite(x) else 0x7FFFFFFF, 0x7FFFFFFF)
    return r if x >= 0 else -r


# ------------------------------------------------------------------ ANPK reader

def read_anpk(data):
    """-> (block name, [(anim name, [sequence])]); sequence = dict(name, bone,
    rots [(x,y,z,w) float32, inverted], trans [(x,y,z)] or [], times [])."""
    def hdr(o):
        ident, size = struct.unpack_from('<4sI', data, o)
        return ident, (size + 3) & ~3, o + 8
    def cstr(b):
        return b.split(b'\0')[0].decode('latin-1')

    ident, _, o = hdr(0)
    if ident != b'ANPK':
        raise ValueError('not an ANPK file: %r' % ident)
    _, size, o = hdr(o)
    num_anims = struct.unpack_from('<i', data, o)[0]
    block = cstr(data[o + 4:o + size]); o += size
    anims = []
    for _ in range(num_anims):
        _, size, o = hdr(o)                                  # NAME
        aname = cstr(data[o:o + size]); o += size
        _, _, o = hdr(o)                                     # DGAN
        _, size, o = hdr(o)                                  # INFO
        num_seqs = struct.unpack_from('<i', data, o)[0]; o += size
        seqs = []
        for _ in range(num_seqs):
            _, _, o = hdr(o)                                 # CPAN
            _, size, o = hdr(o)                              # ANIM
            buf = data[o:o + size]; o += size
            nframes = struct.unpack_from('<i', buf, 28)[0]
            seq = dict(name=cstr(buf[:28]), bone=struct.unpack_from('<i', buf, 40)[0] if size == 44 else -1,
                       rots=[], trans=[], times=[])
            seqs.append(seq)
            if nframes == 0:
                continue
            kind, _, o = hdr(o)
            stride, tpos, timepos = {b'KRTS': (44, 4, 10), b'KRT0': (32, 4, 7), b'KR00': (20, None, 4)}[kind]
            fr = np.frombuffer(data, dtype='<f4', count=nframes * stride // 4, offset=o).reshape(nframes, stride // 4)
            o += nframes * stride
            for row in fr:
                seq['rots'].append((-row[0], -row[1], -row[2], row[3]))      # quaternion_t::inverted()
                if tpos is not None:
                    seq['trans'].append((row[tpos], row[tpos + 1], row[tpos + 2]))
                seq['times'].append(row[timepos])
            # removeQuaternionFlips
            r = seq['rots']; q1 = r[0]
            for i in range(1, len(r)):
                if dot(q1, r[i]) < 0:
                    r[i] = tuple(-c for c in r[i])
                q1 = r[i]
        anims.append((aname, seqs))
    return block, anims


# ------------------------------------------------------------------ key frame reduction

# A bone 1 unit long moves 1.7 cm per degree; a ped is about 40 pixels tall on
# the N-Gage's 208-line screen, so 1 degree and 1 cm are well under a pixel.
ROT_TOLERANCE_DEG = 1.0
TRANS_TOLERANCE = 0.01
MAX_SPAN = 30            # keys merged into one gap at most (bounds the bake time)


def _slerp(a, b, t):
    """Shortest-path slerp, as CQuaternion::Slerp blends (float64)."""
    d = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3]
    if d < 0:
        b = tuple(-c for c in b); d = -d
    if d > 0.9999995:
        w1, w2 = 1.0 - t, t
    else:
        th = math.acos(d); si = math.sin(th)
        w1, w2 = math.sin((1.0 - t) * th) / si, math.sin(t * th) / si
    return tuple(w1 * a[c] + w2 * b[c] for c in range(4))


def _rot_error(a, b):
    """Angle between two rotations in radians."""
    n = math.sqrt(sum(c * c for c in a)) * math.sqrt(sum(c * c for c in b))
    d = abs(sum(a[c] * b[c] for c in range(4))) / (n or 1.0)
    return 2.0 * math.acos(min(1.0, d))


def reduce_sequence(seq, rot_tol_deg=ROT_TOLERANCE_DEG, trans_tol=TRANS_TOLERANCE):
    """Drop the keys the game's blending recreates from their neighbours within
    the tolerances; first and last keys stay (loops and end positions are
    unchanged). Returns the number of keys dropped."""
    rots = [tuple(float(c) for c in q) for q in seq['rots']]
    trans = [tuple(float(c) for c in v) for v in seq['trans']]
    times = [float(t) for t in seq['times']]
    n = len(times)
    if n < 3 or (rot_tol_deg <= 0 and trans_tol <= 0):
        return 0
    rtol = math.radians(rot_tol_deg)

    def fits(i, j):
        # every key between i and j within tolerance of the blend from i to j
        if times[j] <= times[i]:
            return False
        if rots[i][0] * rots[j][0] + rots[i][1] * rots[j][1] + rots[i][2] * rots[j][2] + rots[i][3] * rots[j][3] < 0:
            return False                        # over 180 degrees apart: keep the key between
        span = times[j] - times[i]
        for k in range(i + 1, j):
            t = (times[k] - times[i]) / span
            if _rot_error(_slerp(rots[i], rots[j], t), rots[k]) > rtol:
                return False
            if trans:
                for c in range(3):
                    if abs(trans[i][c] + (trans[j][c] - trans[i][c]) * t - trans[k][c]) > trans_tol:
                        return False
        return True

    keep = [0]
    i = 0
    while i < n - 1:
        j = i + 1
        while j + 1 < n and j + 1 - i <= MAX_SPAN and fits(i, j + 1):
            j += 1
        keep.append(j)
        i = j
    dropped = n - len(keep)
    if dropped:
        seq['rots'] = [seq['rots'][k] for k in keep]
        if seq['trans']:
            seq['trans'] = [seq['trans'][k] for k in keep]
        seq['times'] = [seq['times'][k] for k in keep]
    return dropped


# ------------------------------------------------------------------ ANPQ writer

def compress_sequence(seq):
    """getDeltaCompressedData: flags (uint16) + keyframe stream."""
    rots, trans, times = seq['rots'], seq['trans'], seq['times']
    n = len(times)
    w = Writer()
    ts = list(times)

    max_t = [f32(0)] * 3
    for i in range(len(trans) - 1, 0, -1):
        for c in range(3):
            max_t[c] = max(max_t[c], abs(f32(trans[i][c] - trans[i - 1][c])))
    sph = [to_spherical(q) for q in rots]
    max_r = [f32(0)] * 3
    for i in range(len(rots) - 1, 0, -1):
        for c in range(3):
            max_r[c] = max(max_r[c], abs(f32(sph[i][c] - sph[i - 1][c])))

    fixed = [tuple(fixed_angle(a) for a in s) for s in sph]
    flags = KF_ROT
    if trans:
        flags |= KF_TRANS
    if dot(rots[0], from_spherical_fixed(*fixed[0])) < 0:
        flags |= QUAT0_NEG
    if max_r[1] > 0.0001: flags |= HAS_ROT_P
    if max_r[0] > 0.0001: flags |= HAS_ROT_Y
    if max_r[2] > 0.0001: flags |= HAS_ROT_R
    if max_t[0] > f32(0.0001): flags |= HAS_TRANS_X
    if max_t[1] > f32(0.0001): flags |= HAS_TRANS_Y
    if max_t[2] > f32(0.0001): flags |= HAS_TRANS_Z
    if trans:
        if any(abs(c) > 127 for c in trans[0]) or any(abs(c) > 127 for c in trans[-1]):
            flags |= HAS_TRANS_LARGE
    assert ts[0] < 256

    w.u16(flags)
    w.q(ts[0])
    end_time_at = len(w); w.q(0)
    pts = f32(ts[0])
    pt = [f32(0)] * 3
    if flags & KF_TRANS:
        if flags & HAS_TRANS_LARGE:
            for c in range(3): w.q(trans[0][c])
            pt = [f32(trans[0][c]) for c in range(3)]
            for c in range(3): w.q(trans[-1][c])
        else:
            for c in range(3): w.i16(f32(trans[0][c]) * f32(128))
            pt = [f32(to_i16(trunc_int(f32(trans[0][c]) * f32(128)))) / f32(128) for c in range(3)]
            for c in range(3): w.i16(f32(trans[-1][c]) * f32(128))
    for c in range(3): w.u16(fixed[0][c])
    pr = list(fixed[0])
    rot_flag = (HAS_ROT_Y, HAS_ROT_P, HAS_ROT_R)
    trans_flag = (HAS_TRANS_X, HAS_TRANS_Y, HAS_TRANS_Z)

    for k in range(1, n):
        for c in range(3):
            if flags & rot_flag[c]:
                diff = to_i16(fixed[k][c] - pr[c])
                if abs(diff) > 127 * 8:
                    w.u8(128); w.u16(fixed[k][c]); pr[c] = fixed[k][c]
                else:
                    d8 = int(diff / 8)                               # C integer division
                    w.i8(d8); pr[c] = (pr[c] + d8 * 8) & 0xFFFF
        q1 = from_spherical_fixed(*pr)
        flip = dot(rots[k], q1) < 0
        for c in range(3):
            if flags & trans_flag[c]:
                diff = f32(f32(trans[k][c]) - pt[c])
                if abs(diff) > 1:
                    if abs(diff) < 128:
                        v = diff * f32(128)
                        w.u8(128); w.i16(v); pt[c] = f32(pt[c] + f32(to_i16(trunc_int(v))) / f32(128))
                    else:
                        w.u8(128); w.u16(32768); w.q(trans[k][c]); pt[c] = f32(trans[k][c])
                else:
                    d = trunc_int(diff * f32(127))
                    w.i8(d); pt[c] = f32(pt[c] + f32(d) / f32(127))
        diff = f32(f32(ts[k]) - pts)
        fd = trunc_int(diff * f32(256)) & 0xFFFF                     # static_cast<uint16_t>
        if fd >= 127:
            w.u8(127 | flip << 7); w.u16(fd)
        else:
            w.u8(fd | flip << 7)
        pts = f32(pts + f32(fd) / f32(256))
    w[end_time_at:end_time_at + 4] = struct.pack('<i', q16_value(pts))
    return bytes(w)


def write_anpv(block, anims):
    out = bytearray()
    name = block.encode('latin-1') + b'\0'
    out += b'ANPQ' + struct.pack('<I', len(name)) + name
    out += struct.pack('<i', len(anims))
    for aname, seqs in anims:
        an = aname.encode('latin-1') + b'\0'
        out += struct.pack('<i', len(an)) + an + struct.pack('<i', len(seqs))
        for seq in seqs:
            sn = seq['name'].encode('latin-1') + b'\0'
            out += struct.pack('<i', len(sn)) + sn + struct.pack('<ii', len(seq['times']), seq['bone'])
            if not seq['times']:
                continue
            data = compress_sequence(seq)
            out += struct.pack('<I', len(data)) + data
    return bytes(out)


def convert_ifp(data, stats=None, rot_tol_deg=ROT_TOLERANCE_DEG, trans_tol=TRANS_TOLERANCE):
    """ANPK -> ANPQ; stats (a dict) gets 'keys' and 'kept' added to it."""
    block, anims = read_anpk(data)
    for _, seqs in anims:
        for seq in seqs:
            before = len(seq['times'])
            dropped = reduce_sequence(seq, rot_tol_deg, trans_tol)
            if stats is not None:
                stats['keys'] = stats.get('keys', 0) + before
                stats['kept'] = stats.get('kept', 0) + before - dropped
    return write_anpv(block, anims)


def _keys(stats):
    k, kept = stats.get('keys', 0), stats.get('kept', 0)
    return f"key frames {k} -> {kept} ({100 * kept // max(k, 1)}%)"


def convert_anm(data):
    """RW HAnim animation (chunk 0x1B, Animation::streamRead): duration and the
    keyframes' time, quaternion and translation from IEEE floats to Q16.16 in
    place (same size; the prev-frame offsets stay)."""
    from dff import q16
    out = bytearray(data)
    t, size, _ = struct.unpack_from('<III', data, 0)
    if t != 0x1B:
        raise ValueError('not an RW animation chunk: 0x%x' % t)
    o = 12
    version, type_id, nframes, flags = struct.unpack_from('<iiii', data, o)
    if version != 0x100 or type_id != 1:
        raise ValueError('unsupported animation version 0x%x / type %d' % (version, type_id))
    out[o + 16:o + 20] = q16(struct.unpack_from('<f', data, o + 16))       # duration
    o += 20
    for _ in range(nframes):                                                # time, q[4], t[3], prev
        out[o:o + 32] = q16(struct.unpack_from('<8f', data, o))
        o += 36
    if o > 12 + size:
        raise ValueError('keyframes overrun the chunk')
    return bytes(out)


def bake(game, out, rot_tol_deg=ROT_TOLERANCE_DEG, trans_tol=TRANS_TOLERANCE):
    """Write anim/ into out; returns report lines."""
    from rwfile import read_img, write_img
    src, dst = os.path.join(game, 'anim'), os.path.join(out, 'anim')
    os.makedirs(dst, exist_ok=True)
    report = []
    ped = open(os.path.join(src, 'ped.ifp'), 'rb').read()
    stats = {}
    ng = convert_ifp(ped, stats, rot_tol_deg, trans_tol)
    open(os.path.join(dst, 'ped.ifp'), 'wb').write(ng)
    report.append(f"anim/ped.ifp: {len(ped)/1e6:.2f} -> {len(ng)/1e6:.3f} MB, {_keys(stats)}")
    entries, nifp, nanm, before, stats = [], 0, 0, 0, {}
    for name, data in read_img(os.path.join(src, 'cuts.dir'), os.path.join(src, 'cuts.img')):
        low = name.lower()
        if low.endswith('.ifp'):
            before += len(data); data = convert_ifp(data, stats, rot_tol_deg, trans_tol); nifp += 1
        elif low.endswith('.anm'):
            data = convert_anm(data); nanm += 1
        entries.append((name, data))
    size = write_img(os.path.join(dst, 'cuts.dir'), os.path.join(dst, 'cuts.img'), entries)
    report.append(f"anim/cuts.img: {len(entries)} entries ({nifp} animations, {nanm} head animations converted), {size/1e6:.1f} MB, {_keys(stats)}")
    return report


if __name__ == '__main__':
    args = sys.argv[1:]
    tol = (0, 0) if '--exact' in args else (ROT_TOLERANCE_DEG, TRANS_TOLERANCE)
    args = [a for a in args if a != '--exact']
    if len(args) == 3 and args[0] == '--file':
        stats = {}
        open(args[2], 'wb').write(convert_ifp(open(args[1], 'rb').read(), stats, *tol))
        print(_keys(stats))
    elif len(args) == 2:
        print('\n'.join(bake(args[0], args[1], *tol)))
    else:
        print(__doc__); sys.exit(1)
