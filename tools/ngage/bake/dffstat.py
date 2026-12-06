"""Statistics over the DFFs in gta3.img (vertex counts, ranges, flags) for the native geometry design."""
import struct, os, sys, collections
import numpy as np
from rwfile import read_img, chunks
ID_CLUMP, ID_GEOMLIST, ID_GEOMETRY, ID_MATLIST = 0x10, 0x1A, 0x0F, 0x08

def geometries(buf):
    for t, o, s, v in chunks(buf):
        if t != ID_CLUMP: continue
        for t2, o2, s2, v2 in chunks(buf, o, o + s):
            if t2 != ID_GEOMLIST: continue
            for t3, o3, s3, v3 in chunks(buf, o2, o2 + s2):
                if t3 == ID_GEOMETRY:
                    for t4, o4, s4, v4 in chunks(buf, o3, o3 + s3):
                        if t4 == 0x01: yield buf[o4:o4 + s4], unpack_version(v4), buf, o3, s3; break

def unpack_version(lib):
    """RW library id -> version (0x800FFFF = 3.2.0)."""
    if lib & 0xFFFF0000: return ((lib >> 14) & 0x3FF00) + 0x30000 | ((lib >> 16) & 0x3F)
    return lib << 8

def parse_geo(p, ver):
    flags, nuv, native, ntri, nv, nmorph = struct.unpack_from('<HBBiii', p, 0)
    o = 16
    if ver < 0x34000: o += 12
    if not nuv: nuv = 2 if flags & 0x80 else (1 if flags & 4 else 0)
    g = dict(flags=flags, nuv=nuv, ntri=ntri, nv=nv)
    if flags & 8: o += nv * 4
    uv = np.frombuffer(p, '<f4', nv * 2 * nuv, o).reshape(nuv, nv, 2) if nuv else None; o += nv * 8 * nuv
    o += ntri * 8
    sphere = struct.unpack_from('<4f', p, o); o += 16
    hasv, hasn = struct.unpack_from('<ii', p, o); o += 8
    pos = np.frombuffer(p, '<f4', nv * 3, o).reshape(nv, 3) if hasv else None
    g.update(uv=uv, pos=pos, sphere=sphere, normals=bool(hasn))
    return g

def main():
    g = os.path.expanduser('~/mnt/liberty/models')
    nv_hist = collections.Counter(); tot_v = tot_t = 0; ngeo = 0
    maxabs = []; uvmin = []; uvmax = []; flagc = collections.Counter(); over = 0; vers = collections.Counter()
    big = []
    for name, data in read_img(g + '/gta3.dir', g + '/gta3.img'):
        if not name.lower().endswith('.dff'): continue
        for p, ver, buf, go, gs in geometries(data):
            vers[hex(ver)] += 1
            try: geo = parse_geo(p, ver)
            except Exception as e: print('parse fail', name, e); continue
            ngeo += 1; tot_v += geo['nv']; tot_t += geo['ntri']
            nv_hist[min(geo['nv'] // 256 * 256, 4096)] += 1
            if geo['pos'] is not None and geo['nv']:
                m = float(np.abs(geo['pos']).max()); maxabs.append(m)
                if m > 500: big.append((name, round(m)))
            if geo['uv'] is not None and geo['nv']:
                uvmin.append(float(np.nanmin(geo['uv'][0]))); uvmax.append(float(np.nanmax(geo['uv'][0])))
            flagc[(bool(geo['flags'] & 8), geo['normals'])] += 1
    print('versions', dict(vers))
    print(f'{ngeo} geometries, {tot_v} vertices, {tot_t} triangles')
    print('vertices per geometry (bucket of 256):', sorted(nv_hist.items()))
    ma = np.array(maxabs); print('max |coord| per geometry: median %.1f  p99 %.1f  max %.1f' % (np.median(ma), np.percentile(ma, 99), ma.max()))
    print('largest:', sorted(big, key=lambda x: -x[1])[:8])
    um = np.array([x for x in uvmin if x == x]); uM = np.array([x for x in uvmax if x == x]); print('uv range: min %.1f  max %.1f  p1 %.1f  p99 %.1f' % (um.min(), uM.max(), np.percentile(um, 1), np.percentile(uM, 99)))
    print('(prelit, normals):', dict(flagc))

if __name__ == '__main__':
    main()
