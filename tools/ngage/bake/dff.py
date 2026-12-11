"""PC DFF -> N-Gage DFF: native geometry + Q16.16 floats (see src/ngage/assets/ngasset.h)."""
import struct, math
import numpy as np
from rwfile import chunks, chunk, ID_STRUCT, ID_EXTENSION

ID_TEXTURE, ID_MATERIAL, ID_MATLIST, ID_FRAMELIST, ID_GEOMETRY, ID_CLUMP = 0x06, 0x07, 0x08, 0x0E, 0x0F, 0x10
ID_ATOMIC, ID_GEOMLIST, ID_MESH, ID_NATIVEDATA, ID_SKIN, ID_MATFX = 0x14, 0x1A, 0x50E, 0x510, 0x116, 0x120
NG_PLATFORM, NG_GEO_VERSION, NG_MESH_MAX_VERTS = 14, 1, 1024
NG_GEO_TEXTURED, NG_GEO_PRELIT, NG_GEO_NORMALS, NG_GEO_SKIN, NG_GEO_BOUNDS, NG_GEO_CONES = 1, 2, 4, 8, 16, 32
# Static geometry wider than CHUNK_MIN_EXTENT (x or y, units) is split into
# CHUNK_SIZE squares by triangle centre, one mesh per material and square, each
# with a bounding sphere: the renderer skips the squares off screen before it
# transforms their vertices (a road tile 10% on screen cost all of its triangles).
CHUNK_SIZE, CHUNK_MIN_EXTENT = 24.0, 36.0
NATIVE = 0x01000000
ID_NODENAME = 0x0253F2FE
# The N-Gage renderer lights with the prelit luminance or a constant, never
# with normals: they were 3 of every ~13 bytes of a car or ped in RAM.
KEEP_NORMALS = False
# Cars carry an undamaged and a damaged mesh for every panel (bonnet_hi_ok /
# bonnet_hi_dam, ...). With SHARE_DAMAGE_GEOMETRY the damaged atomic uses the
# undamaged geometry: panels still swing and fall off, they just do not look
# dented, and the car takes ~40% less RAM.
SHARE_DAMAGE_GEOMETRY = True
F_TEXTURED, F_PRELIT, F_NORMALS, F_TEXTURED2 = 0x04, 0x08, 0x10, 0x80


class BakeError(Exception):
    pass


def unpack_version(lib):
    if lib & 0xFFFF0000:
        return ((lib >> 14) & 0x3FF00) + 0x30000 | ((lib >> 16) & 0x3F)
    return lib << 8


def q16(values):
    """IEEE floats -> Q16.16 int32 (same 4 bytes per value)."""
    a = np.asarray(values, np.float64)
    if not np.all(np.isfinite(a)) or np.abs(a).max(initial=0) >= 32767.99:
        raise BakeError('float out of Real range: %r' % (a[~np.isfinite(a) | (np.abs(a) >= 32767.99)][:4],))
    return np.round(a * 65536).astype('<i4').tobytes()


def floats_to_q16(buf):
    return q16(np.frombuffer(buf, '<f4'))


def shift_for(maxabs, lo, hi):
    """Largest power-of-two scale with maxabs * 2^s <= 32767."""
    if maxabs <= 0:
        return hi
    return max(lo, min(hi, int(math.floor(math.log2(32767.0 / maxabs)))))


class Stats:
    def __init__(self):
        self.geos = self.verts_in = self.verts_out = self.tris = self.meshes = 0
        self.native_bytes = 0
        self.sanitized_uv = 0
        self.chunked = 0
        self.coned = 0        # meshes with a normal cone (can be skipped facing away)


# ---------------------------------------------------------------- geometry

def parse_geometry_struct(p, ver):
    flags, ntri, nv, nmorph = struct.unpack_from('<Iiii', p, 0)
    o = 16
    surf = None
    if ver < 0x34000:
        surf = p[o:o + 12]; o += 12
    if flags & NATIVE:
        raise BakeError('already native')
    nuv = (flags >> 16) & 0xFF
    if not nuv:
        nuv = 2 if flags & F_TEXTURED2 else (1 if flags & F_TEXTURED else 0)
    prelit = None
    if flags & F_PRELIT:
        prelit = np.frombuffer(p, np.uint8, nv * 4, o).reshape(nv, 4); o += nv * 4
    uvs = []
    for _ in range(nuv):
        uvs.append(np.frombuffer(p, '<f4', nv * 2, o).reshape(nv, 2)); o += nv * 8
    tri = np.frombuffer(p, '<u2', ntri * 4, o).reshape(ntri, 4); o += ntri * 8
    # bytes: v1, v0, matId, v2 (librw: tribuf[0] = v0 << 16 | v1, tribuf[1] = v2 << 16 | matId)
    tris = np.stack([tri[:, 1], tri[:, 0], tri[:, 3]], 1).astype(np.int32)
    mats = tri[:, 2].astype(np.int32)
    morphs = []
    for _ in range(nmorph):
        sphere = p[o:o + 16]; o += 16
        hasv, hasn = struct.unpack_from('<ii', p, o); o += 8
        pos = nrm = None
        if hasv:
            pos = np.frombuffer(p, '<f4', nv * 3, o).reshape(nv, 3); o += nv * 12
        if hasn:
            nrm = np.frombuffer(p, '<f4', nv * 3, o).reshape(nv, 3); o += nv * 12
        morphs.append((sphere, pos, nrm))
    return dict(flags=flags, ntri=ntri, nv=nv, nmorph=nmorph, surf=surf, prelit=prelit, uvs=uvs,
                tris=tris, mats=mats, morphs=morphs)


def parse_skin(p, nv):
    nb, nused, nw, _ = p[0], p[1], p[2], p[3]
    o = 4
    # Old layout (RW 3.2 and earlier: GTA III's cutscene heads): no used-bone list,
    # every matrix preceded by 0xDEADDEAD. The header's second byte is not always 0
    # there, so decide by size, as the chunk length is exact for one layout only.
    old_size = 4 + nv * 20 + nb * 68
    new_size = 4 + nused + nv * 20 + nb * 64
    if len(p) == old_size or (nused == 0 and len(p) >= old_size):
        old = True
    elif len(p) >= new_size:
        old = False
    else:
        raise BakeError('skin size %d matches neither layout (nv %d, bones %d)' % (len(p), nv, nb))
    used = b''
    if not old:
        used = p[o:o + nused]; o += nused
    idx = np.frombuffer(p, np.uint8, nv * 4, o).reshape(nv, 4); o += nv * 4
    wts = np.frombuffer(p, '<f4', nv * 4, o).reshape(nv, 4); o += nv * 16
    mats = []
    for _ in range(nb):
        if old:
            o += 4
        mats.append(np.frombuffer(p, '<f4', 16, o)); o += 64
    return dict(header=bytes(p[:4]), used=used, idx=idx, wts=wts, mats=np.concatenate(mats) if mats else np.zeros(0, '<f4'))


def chunk_keys(tris, pos):
    """Per triangle, the CHUNK_SIZE square of its centre (x, y), or None when
    the geometry is too small to split."""
    if pos is None or len(tris) == 0:
        return None
    p = pos.astype(np.float64)
    ext = p[:, :2].max(0) - p[:, :2].min(0)
    if ext.max() <= CHUNK_MIN_EXTENT:
        return None
    c = p[tris].mean(1)[:, :2]
    k = np.floor((c - p[:, :2].min(0)) / CHUNK_SIZE).astype(np.int64)
    return k[:, 0] * 4096 + k[:, 1]


def tri_normals(tris, posq):
    """Per triangle, the cross product of its edges (front normal: RenderWare's
    counter-clockwise front faces), from the quantised positions."""
    p = posq.astype(np.float64)
    return np.cross(p[tris[:, 1]] - p[tris[:, 0]], p[tris[:, 2]] - p[tris[:, 0]])


def facing_classes(tris, posq):
    """Per triangle 0..5: the axis and sign of its normal's largest component
    (up, down, and the four sides)."""
    n = tri_normals(tris, posq)
    a = np.abs(n).argmax(1)
    return a * 2 + (n[np.arange(len(n)), a] < 0)


FACING_MIN_TRIS = 32    # groups smaller than this are not split by facing
# Off: the facing split added 12% vertices (1.57 -> 1.76 M with the chunks)
# and ~17 meshes per geometry, and the cones skipped next to nothing on the
# device (their sphere test is too loose for 24-unit chunks; "facing away"
# 0-21 meshes a frame) while the heap ran short. The format and the renderer
# still support NG_GEO_CONES.
FACING_SPLIT = False
NORMAL_CONES = False


def normal_cone(tl, q):
    """(ax, ay, az, cos) as int8 for a mesh: every non-degenerate triangle's
    normal is within the half angle of the (quantised) axis; cos is rounded
    down with a step to spare. cos 0: no cone (wider than 90 degrees)."""
    n = tri_normals(tl, q)
    ln = np.sqrt((n ** 2).sum(1))
    ok = ln > 0
    if not ok.any():
        return (0, 0, 0, 0)
    u = n[ok] / ln[ok, None]
    s = u.sum(0)
    if np.sqrt((s ** 2).sum()) < 1e-6:
        return (0, 0, 0, 0)
    a = np.clip(np.round(s / np.sqrt((s ** 2).sum()) * 127), -127, 127)
    an = a / np.sqrt((a ** 2).sum())
    cos = float((u @ an).min())
    c = math.floor(cos * 127) - 1
    if c <= 0:
        return (0, 0, 0, 0)
    return (int(a[0]), int(a[1]), int(a[2]), min(c, 127))


def build_meshes(tris, mats, keys=None, facing=None):
    """Per material (and chunk, if keys; and way the triangles face, if
    facing and the group has FACING_MIN_TRIS or more), split to
    NG_MESH_MAX_VERTS. Returns [(matIndex, src_vert_list, local_tris)]."""
    out = []
    keep = (tris[:, 0] != tris[:, 1]) & (tris[:, 1] != tris[:, 2]) & (tris[:, 0] != tris[:, 2])
    groups = []
    for m in sorted(set(mats[keep].tolist())):
        sub = []
        if keys is None:
            sub.append(keep & (mats == m))
        else:
            for k in sorted(set(keys[keep & (mats == m)].tolist())):
                sub.append(keep & (mats == m) & (keys == k))
        for mask in sub:
            if facing is None or mask.sum() < FACING_MIN_TRIS:
                groups.append((m, mask)); continue
            for f in sorted(set(facing[mask].tolist())):
                groups.append((m, mask & (facing == f)))
    for m, mask in groups:
        sel = tris[mask]
        cur_map, cur_verts, cur_tris = {}, [], []
        for t in sel:
            new = [v for v in dict.fromkeys(t.tolist()) if v not in cur_map]
            if len(cur_verts) + len(new) > NG_MESH_MAX_VERTS:
                out.append((m, cur_verts, cur_tris))
                cur_map, cur_verts, cur_tris = {}, [], []
                new = list(dict.fromkeys(t.tolist()))
            for v in new:
                cur_map[v] = len(cur_verts); cur_verts.append(v)
            cur_tris.append([cur_map[v] for v in t.tolist()])
        if cur_tris:
            out.append((m, cur_verts, cur_tris))
    return out


def bake_geometry(buf, o, e, ver_raw, stats):
    """Returns the new GEOMETRY chunk payload."""
    ver = unpack_version(ver_raw)
    struct_p = matlist = None
    exts = []
    for t, po, s, v in chunks(buf, o, e):
        if t == ID_STRUCT: struct_p = (buf[po:po + s], v)
        elif t == ID_MATLIST: matlist = (po, s, v)
        elif t == ID_EXTENSION: exts = [(t2, buf[po2:po2 + s2], v2) for t2, po2, s2, v2 in chunks(buf, po, po + s)]; ext_ver = v
    g = parse_geometry_struct(struct_p[0], ver)
    skin = None
    for t2, p2, v2 in exts:
        if t2 == ID_SKIN:
            skin = parse_skin(p2, g['nv'])
    sphere, pos, nrm = g['morphs'][0]
    if pos is None:
        raise BakeError('geometry without vertices')
    p64 = pos.astype(np.float64)
    ps = shift_for(float(np.abs(p64).max(initial=0)), -4, 14)
    posq = np.round(p64 * 2.0 ** ps).astype(np.int64)
    if np.abs(posq).max(initial=0) > 32767:
        raise BakeError('position quantisation overflow')
    keys = None if skin is not None else chunk_keys(g['tris'], pos)
    facing = None if skin is not None or len(g['tris']) == 0 or not FACING_SPLIT else facing_classes(g['tris'], posq)
    meshes = build_meshes(g['tris'], g['mats'], keys, facing)
    if keys is not None:
        stats.chunked += 1
    order = np.array([v for _, verts, _ in meshes for v in verts], np.int64)
    nvo = len(order)
    if nvo > 65535:
        raise BakeError('too many vertices after splitting: %d' % nvo)
    ngflags = 0
    streams = [np.clip(posq[order], -32768, 32767).astype('<i2').tobytes()]
    us = 0
    if g['uvs']:
        ngflags |= NG_GEO_TEXTURED
        uv = g['uvs'][0].astype(np.float64)
        bad = ~np.isfinite(uv) | (np.abs(uv) > 1024)
        if bad.any():
            stats.sanitized_uv += 1
            uv = np.where(bad, 0.0, uv)
        us = shift_for(float(np.abs(uv).max(initial=0)), 0, 12)
        streams.append(np.clip(np.round(uv * 2.0 ** us), -32768, 32767).astype('<i2')[order].tobytes())
    if g['prelit'] is not None:
        ngflags |= NG_GEO_PRELIT
        c = g['prelit'].astype(np.float64)
        lum = np.clip(np.round(0.299 * c[:, 0] + 0.587 * c[:, 1] + 0.114 * c[:, 2]), 0, 255).astype(np.uint8)
        streams.append(lum[order].tobytes())
    elif nrm is not None and KEEP_NORMALS:
        ngflags |= NG_GEO_NORMALS
        n = np.nan_to_num(nrm.astype(np.float64))
        streams.append(np.clip(np.round(n * 127), -127, 127).astype(np.int8)[order].tobytes())
    if skin is not None:
        ngflags |= NG_GEO_SKIN
        w = np.nan_to_num(skin['wts'].astype(np.float64)).clip(0, 1)
        s = w.sum(1, keepdims=True); s[s == 0] = 1
        wq = np.round(w / s * 255).astype(np.int64)
        wq[:, 0] += 255 - wq.sum(1)                       # exact sum of 255
        streams.append(skin['idx'][order].tobytes() + wq.clip(0, 255).astype(np.uint8)[order].tobytes())
    idx = np.array([t for _, _, tl in meshes for t in tl], '<u2').reshape(-1)
    streams.append(idx.tobytes())
    # per-mesh normal cones (static geometry): (ax, ay, az, cos) as int8
    cones = []
    if skin is None and NORMAL_CONES:
        for _, verts, tl in meshes:
            cones.append(normal_cone(np.array(tl, np.int64).reshape(-1, 3), posq[np.array(verts, np.int64)]))
    use_cones = any(c[3] > 0 for c in cones)
    # per-mesh spheres (static geometry with more than one mesh, or with
    # cones, which are tested with them), in pos units
    bounds = b''
    if skin is None and (len(meshes) > 1 or use_cones):
        ngflags |= NG_GEO_BOUNDS
        for _, verts, _ in meshes:
            q = posq[np.array(verts, np.int64)].astype(np.float64)
            c = np.round((q.min(0) + q.max(0)) / 2)
            r = math.ceil(float(np.sqrt(((q - c) ** 2).sum(1)).max(initial=0))) + 1
            bounds += struct.pack('<hhhH', *[int(x) for x in c], min(r, 65535))
    if use_cones:
        ngflags |= NG_GEO_CONES
        stats.coned += sum(1 for c in cones if c[3] > 0)
        bounds += b''.join(struct.pack('<bbbb', *c) for c in cones)
    native = bytearray(struct.pack('<IHHbbHHHI', NG_PLATFORM, NG_GEO_VERSION, ngflags, ps, us,
                                   len(meshes), nvo, 0, len(idx) // 3))
    first = 0
    for m, verts, tl in meshes:
        native += struct.pack('<HHHH', m, first, len(verts), len(tl)); first += len(verts)
    native += bounds
    for sb in streams:
        if len(native) % 2: native += b'\0'
        native += sb
    # geometry struct: native flag, new counts, Q16.16 surface props and spheres
    gs = struct.pack('<Iiii', g['flags'] | NATIVE, len(idx) // 3, nvo, g['nmorph'])
    if g['surf'] is not None:
        gs += floats_to_q16(g['surf'])
    for sph, _, _ in g['morphs']:
        gs += floats_to_q16(sph) + struct.pack('<ii', 0, 0)
    # material list
    ml_po, ml_s, ml_v = matlist
    out = chunk(ID_STRUCT, gs, struct_p[1]) + chunk(ID_MATLIST, bake_matlist(buf, ml_po, ml_po + ml_s), ml_v)
    # extensions: header-only bin mesh, morph/others copied, native skin, native data
    mh = struct.pack('<III', 0, len(meshes), len(idx))
    for m, verts, tl in meshes:
        mh += struct.pack('<II', 3 * len(tl), m)
    ext = b''
    for t2, p2, v2 in exts:
        if t2 == ID_MESH:
            ext += chunk(ID_MESH, mh, v2)
        elif t2 == ID_SKIN:
            hdr = skin['header'] if skin['used'] else skin['header'][:1] + b'\0' + skin['header'][2:]
            # RwMatrix layout: right, flags, up, pad, at, pad, pos, pad - the 4th word
            # of each row is an int (often garbage), not a float: zero it
            m = skin['mats'].reshape(-1, 4, 4).astype(np.float64).copy()
            m[:, :, 3] = 0
            sk = hdr + skin['used'] + q16(m.reshape(-1))
            ext += chunk(ID_SKIN, sk, v2)
        elif t2 == ID_NATIVEDATA:
            raise BakeError('unexpected native data')
        else:
            ext += chunk(t2, p2, v2)
    ext += chunk(ID_NATIVEDATA, bytes(native), ext_ver)
    out += chunk(ID_EXTENSION, ext, ext_ver)
    stats.geos += 1; stats.verts_in += g['nv']; stats.verts_out += nvo
    stats.tris += len(idx) // 3; stats.meshes += len(meshes); stats.native_bytes += len(native)
    return out


# ---------------------------------------------------------------- materials, frames

def bake_matlist(buf, o, e):
    out = b''
    for t, po, s, v in chunks(buf, o, e):
        if t == ID_MATERIAL:
            out += chunk(ID_MATERIAL, bake_material(buf, po, po + s, v), v)
        else:
            out += chunk(t, buf[po:po + s], v)
    return out


def bake_material(buf, o, e, ver_raw):
    out = b''
    for t, po, s, v in chunks(buf, o, e):
        p = buf[po:po + s]
        if t == ID_STRUCT:
            # flags, RGBA, unused, textured, then (>= 3.4.0.0... present here) ambient/specular/diffuse
            if len(p) >= 28:
                p = p[:16] + floats_to_q16(p[16:28]) + p[28:]
            out += chunk(t, p, v)
        elif t == ID_EXTENSION:
            ext = b''
            for t2, po2, s2, v2 in chunks(buf, po, po + s):
                if t2 == ID_MATFX:
                    continue            # env maps etc.: not drawn on the N-Gage
                ext += chunk(t2, buf[po2:po2 + s2], v2)
            out += chunk(t, ext, v)
        else:
            out += chunk(t, p, v)       # texture: ints and strings
    return out


def bake_framelist(buf, o, e):
    out = b''
    for t, po, s, v in chunks(buf, o, e):
        p = buf[po:po + s]
        if t == ID_STRUCT:
            n = struct.unpack_from('<i', p, 0)[0]
            q = bytearray(p[:4])
            for i in range(n):
                f = p[4 + i * 56:4 + i * 56 + 56]
                q += floats_to_q16(f[:48]) + f[48:56]
            out += chunk(t, bytes(q) + p[4 + n * 56:], v)
        else:
            out += chunk(t, p, v)       # extensions: node names, HAnim (ints)
    return out


def clump_children(buf, o):
    """The clump's children up to and including its extension chunk. 32 PC
    DFFs (chunky.dff, lift.dff, ...) declare a clump size that ends before
    their last atomics; librw reads sequentially and loads them anyway, so
    follow the children rather than the declared size. Yields like chunks();
    the end of the last child is in clump_children.end."""
    while o + 12 <= len(buf):
        t, size, ver = struct.unpack_from('<III', buf, o)
        if (t == 0 and size == 0) or o + 12 + size > len(buf):
            break
        yield t, o + 12, size, ver
        o += 12 + size
        clump_children.end = o
        if t == ID_EXTENSION:
            break


def frame_names(buf, po, s):
    """Frame index -> node name (lower case) from a frame list chunk."""
    names, n, i = {}, 0, 0
    for t, po2, s2, v2 in chunks(buf, po, po + s):
        if t == ID_STRUCT:
            n = struct.unpack_from('<i', buf, po2)[0]
        elif t == ID_EXTENSION:
            for t3, po3, s3, v3 in chunks(buf, po2, po2 + s2):
                if t3 == ID_NODENAME:
                    names[i] = buf[po3:po3 + s3].split(b'\0')[0].decode('latin-1').lower()
            i += 1
    return names


def damage_geometry_map(buf, o, e):
    """{geometry index of a *_dam atomic: geometry index of its *_ok twin}."""
    names, atomics = {}, []
    clump_children.end = e
    for t, po, s, v in clump_children(buf, o):
        if t == ID_FRAMELIST:
            names = frame_names(buf, po, s)
        elif t == ID_ATOMIC:
            for t2, po2, s2, v2 in chunks(buf, po, po + s):
                if t2 == ID_STRUCT and s2 >= 8:
                    atomics.append(struct.unpack_from('<ii', buf, po2))
                    break
    geo_of = {names.get(f, ''): g for f, g in atomics}
    remap = {}
    for name, g in geo_of.items():
        if name.endswith('_dam'):
            ok = geo_of.get(name[:-4] + '_ok')
            if ok is not None and ok != g:
                remap[g] = ok
    return remap


def bake_clump(buf, o, e, stats):
    out = b''
    # geometries only damaged panels use are dropped; atomics renumbered
    share = damage_geometry_map(buf, o, e) if SHARE_DAMAGE_GEOMETRY else {}
    newidx = {}
    clump_children.end = e
    for t, po, s, v in clump_children(buf, o):
        if t == ID_GEOMLIST and share:
            gl, kept = b'', 0
            gi = 0
            for t2, po2, s2, v2 in chunks(buf, po, po + s):
                if t2 == ID_STRUCT:
                    continue
                if t2 == ID_GEOMETRY:
                    if gi not in share:
                        newidx[gi] = kept; kept += 1
                        gl += chunk(t2, bake_geometry(buf, po2, po2 + s2, v2, stats), v2)
                    gi += 1
                else:
                    gl += chunk(t2, buf[po2:po2 + s2], v2)
            for g, ok in share.items():
                newidx[g] = newidx[ok]
            stats.shared_dam = getattr(stats, 'shared_dam', 0) + len(share)
            st = [x for x in chunks(buf, po, po + s) if x[0] == ID_STRUCT][0]
            out += chunk(t, chunk(ID_STRUCT, struct.pack('<i', kept), st[3]) + gl, v)
            continue
        if t == ID_ATOMIC and share:
            at = b''
            for t2, po2, s2, v2 in chunks(buf, po, po + s):
                p2 = buf[po2:po2 + s2]
                if t2 == ID_STRUCT and s2 >= 8:
                    f, g = struct.unpack_from('<ii', p2)
                    p2 = struct.pack('<ii', f, newidx.get(g, g)) + p2[8:]
                at += chunk(t2, p2, v2)
            out += chunk(t, at, v)
            continue
        if t == ID_FRAMELIST:
            out += chunk(t, bake_framelist(buf, po, po + s), v)
        elif t == ID_GEOMLIST:
            gl = b''
            for t2, po2, s2, v2 in chunks(buf, po, po + s):
                if t2 == ID_GEOMETRY:
                    gl += chunk(t2, bake_geometry(buf, po2, po2 + s2, v2, stats), v2)
                else:
                    gl += chunk(t2, buf[po2:po2 + s2], v2)
            out += chunk(t, gl, v)
        elif t == ID_ATOMIC:
            # RW 3.0 files (loplyguy.dff) keep the geometry inside the atomic
            at = b''
            for t2, po2, s2, v2 in chunks(buf, po, po + s):
                if t2 == ID_GEOMETRY:
                    at += chunk(t2, bake_geometry(buf, po2, po2 + s2, v2, stats), v2)
                else:
                    at += chunk(t2, buf[po2:po2 + s2], v2)
            out += chunk(t, at, v)
        else:
            out += chunk(t, buf[po:po + s], v)   # struct, extension (ints only)
    return out


def convert_dff(buf, stats):
    out = b''
    for t, po, s, v in chunks(buf):
        if t == 0 and s == 0:
            break                                 # sector padding
        if t == ID_CLUMP:
            out += chunk(t, bake_clump(buf, po, po + s, stats), v)
            break                                 # one clump per DFF; anything after it is padding
        else:
            out += chunk(t, buf[po:po + s], v)
    return out
