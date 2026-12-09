"""Bake all DFFs in gta3.img to the N-Gage format and report sizes.
usage: bake_models.py <gamefiles/liberty> <outdir>"""
import os, sys, time
from rwfile import read_img
from dff import convert_dff, Stats, BakeError

def main():
    game, out = sys.argv[1], sys.argv[2]
    os.makedirs(out, exist_ok=True)
    st = Stats(); src = dst = 0; failed = []; t0 = time.time()
    for name, data in read_img(os.path.join(game, 'models', 'gta3.dir'), os.path.join(game, 'models', 'gta3.img')):
        if not name.lower().endswith('.dff'): continue
        try:
            ng = convert_dff(data, st)
        except (BakeError, ValueError, struct_error) as e:
            failed.append((name, str(e))); continue
        open(os.path.join(out, name), 'wb').write(ng)
        src += len(data); dst += len(ng)
    print(f"{st.geos} geometries, {len(failed)} DFFs failed, {time.time()-t0:.0f} s")
    print(f"source {src/1e6:.1f} MB (sector-padded) -> baked {dst/1e6:.2f} MB (native data {st.native_bytes/1e6:.2f} MB)")
    print(f"vertices {st.verts_in} -> {st.verts_out} (x{st.verts_out/max(1,st.verts_in):.2f} from per-material split), triangles {st.tris}, meshes {st.meshes}")
    print(f"geometries with sanitised UVs: {st.sanitized_uv}")
    print(f"ped triangles {st.ped_tris_in} -> {st.ped_tris_out} (simplified)")
    for f in failed[:15]: print("FAILED", f)

from struct import error as struct_error
if __name__ == '__main__':
    main()
