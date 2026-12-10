"""Decode N-Gage native geometry (reference for the device reader) and verify
baked DFFs against their PC sources."""
import struct, sys, os
import numpy as np
from rwfile import chunks, read_img
from dff import parse_geometry_struct, unpack_version, ID_CLUMP, ID_GEOMLIST, ID_GEOMETRY, ID_EXTENSION, ID_NATIVEDATA, ID_STRUCT


def decode_native(p):
    plat, ver, flags, ps, us, nmesh, nv, _, ntri = struct.unpack_from('<IHHbbHHHI', p, 0)
    assert plat == 14 and ver == 1
    o = 20
    meshes = [struct.unpack_from('<HHHH', p, o + 8 * i) for i in range(nmesh)]; o += 8 * nmesh
    def take(dtype, n):
        nonlocal o
        if o % 2: o += 1
        a = np.frombuffer(p, dtype, n, o); o += a.nbytes; return a
    g = dict(flags=flags, ps=ps, us=us, meshes=meshes)
    g['bounds'] = [struct.unpack_from('<hhhH', p, o + 8 * i) for i in range(nmesh)] if flags & 16 else None
    if flags & 16: o += 8 * nmesh
    g['cones'] = [struct.unpack_from('<bbbb', p, o + 4 * i) for i in range(nmesh)] if flags & 32 else None
    if flags & 32: o += 4 * nmesh
    g['pos'] = take('<i2', 3 * nv).reshape(nv, 3).astype(np.float64) / 2.0 ** ps
    g['uv'] = take('<i2', 2 * nv).reshape(nv, 2).astype(np.float64) / 2.0 ** us if flags & 1 else None
    g['light'] = take(np.uint8, nv) if flags & 2 else None
    g['normal'] = take(np.int8, 3 * nv).reshape(nv, 3) if flags & 4 else None
    if flags & 8:
        g['bones'] = take(np.uint8, 4 * nv).reshape(nv, 4); g['weights'] = take(np.uint8, 4 * nv).reshape(nv, 4)
    g['idx'] = take('<u2', 3 * ntri).reshape(ntri, 3)
    assert o <= len(p)
    return g


def geometries(buf):
    for t, o, s, v in chunks(buf):
        if t != ID_CLUMP: continue
        for t2, o2, s2, v2 in chunks(buf, o, o + s):
            if t2 != ID_GEOMLIST: continue
            for t3, o3, s3, v3 in chunks(buf, o2, o2 + s2):
                if t3 == ID_GEOMETRY:
                    yield buf, o3, s3, v3


def _norm(t):
    """rotate so the smallest key comes first; keeps the winding"""
    k = min(range(3), key=lambda i: t[i])
    return t[k:] + t[:k]


def verify(src_buf, ng_buf, stats):
    """Per material, the baked triangles (as quantised vertex keys) must be exactly the
    source's non-degenerate triangles, same winding. Also checks position/UV errors."""
    from collections import Counter
    for (sb, so, ss, sv), (nb, no, ns, nv_) in zip(geometries(src_buf), geometries(ng_buf)):
        sp = [sb[po:po + s] for t, po, s, v in chunks(sb, so, so + ss) if t == ID_STRUCT][0]
        src = parse_geometry_struct(sp, unpack_version(sv))
        native = None
        for t, po, s, v in chunks(nb, no, no + ns):
            if t == ID_EXTENSION:
                for t2, po2, s2, v2 in chunks(nb, po, po + s):
                    if t2 == ID_NATIVEDATA: native = nb[po2:po2 + s2]
        g = decode_native(native)
        ps, us = g['ps'], g['us']
        spos = src['morphs'][0][1].astype(np.float64)
        qs = np.round(spos * 2.0 ** ps).astype(np.int64)
        keys_src = [tuple(r) for r in qs.tolist()]
        if g['uv'] is not None:
            uv = src['uvs'][0].astype(np.float64)
            uv = np.where(~np.isfinite(uv) | (np.abs(uv) > 1024), 0, uv)
            quv = np.clip(np.round(uv * 2.0 ** us), -32768, 32767).astype(np.int64)
            keys_src = [a + tuple(b) for a, b in zip(keys_src, quv.tolist())]
        keys_ng = [tuple(r) for r in np.round(g['pos'] * 2.0 ** ps).astype(np.int64).tolist()]
        if g['uv'] is not None:
            keys_ng = [a + tuple(b) for a, b in zip(keys_ng, np.round(g['uv'] * 2.0 ** us).astype(np.int64).tolist())]
        # position error vs float source, in quantisation steps (<= 0.5 expected)
        err = np.abs(np.round(spos * 2.0 ** ps) - spos * 2.0 ** ps).max(initial=0)
        stats['pos_err_steps'] = max(stats['pos_err_steps'], float(err))
        stats['step_max'] = max(stats['step_max'], 2.0 ** -ps)
        src_tris = {}
        for t, m in zip(src['tris'].tolist(), src['mats'].tolist()):
            if len(set(t)) == 3:
                src_tris.setdefault(m, Counter())[_norm(tuple(keys_src[v] for v in t))] += 1
        ng_tris = {}
        base = 0
        for mat, first, nverts, ntris in g['meshes']:
            for t in g['idx'][base:base + ntris].tolist():
                assert max(t) < nverts
                ng_tris.setdefault(mat, Counter())[_norm(tuple(keys_ng[first + v] for v in t))] += 1
            base += ntris
            stats['max_mesh_verts'] = max(stats['max_mesh_verts'], nverts)
        # every vertex of a mesh inside its sphere (pos units)
        if g['bounds'] is not None:
            qp = np.round(g['pos'] * 2.0 ** ps)
            for (mat, first, nverts, ntris), (cx, cy, cz, r) in zip(g['meshes'], g['bounds']):
                d = np.sqrt(((qp[first:first + nverts] - (cx, cy, cz)) ** 2).sum(1)).max(initial=0)
                if d > r:
                    stats['bounds_bad'] = stats.get('bounds_bad', 0) + 1
        # every triangle's normal inside its mesh's cone
        if g['cones'] is not None:
            qp = np.round(g['pos'] * 2.0 ** ps)
            base = 0
            for (mat, first, nverts, ntris), (ax, ay, az, c) in zip(g['meshes'], g['cones']):
                t = g['idx'][base:base + ntris].astype(np.int64) + first
                base += ntris
                if c <= 0: continue
                n = np.cross(qp[t[:, 1]] - qp[t[:, 0]], qp[t[:, 2]] - qp[t[:, 0]])
                ln = np.sqrt((n ** 2).sum(1)); ok = ln > 0
                a = np.array([ax, ay, az], np.float64); a /= np.sqrt((a ** 2).sum())
                if ok.any() and ((n[ok] / ln[ok, None]) @ a).min() < c / 127.0:
                    stats['cones_bad'] = stats.get('cones_bad', 0) + 1
        if src_tris != ng_tris:
            stats['mismatch'] += 1
        stats['geos'] += 1; stats['tris'] += len(g['idx'])
        if g['light'] is not None:
            c = src['prelit'].astype(np.float64)
            stats['light_geos'] += 1
        if 'weights' in g:
            stats['skin_geos'] += 1
            assert (g['weights'].astype(int).sum(1) == 255).all()


if __name__ == '__main__':
    game, baked = sys.argv[1], sys.argv[2]
    stats = dict(geos=0, tris=0, mismatch=0, pos_err_steps=0.0, step_max=0.0, max_mesh_verts=0, light_geos=0, skin_geos=0)
    for name, data in read_img(os.path.join(game, 'models', 'gta3.dir'), os.path.join(game, 'models', 'gta3.img')):
        if not name.lower().endswith('.dff'): continue
        verify(data, open(os.path.join(baked, name), 'rb').read(), stats)
    print(stats)
