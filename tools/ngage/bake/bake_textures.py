"""Bake all TXDs in gta3.img to the N-Gage format and report sizes.
usage: bake_textures.py <gamefiles/liberty> <outdir> [world_cap] [actor_cap]"""
import os, sys, collections, time
from rwfile import read_img
from txd import convert_txd


def actor_txds(game):
    """TXD names used by vehicles and peds (default.ide cars/peds sections)."""
    names, section = set(), None
    for line in open(os.path.join(game, 'data', 'default.ide'), errors='ignore'):
        s = line.split('#')[0].strip()
        if not s: continue
        low = s.lower()
        if low in ('cars', 'peds', 'objs', 'tobj', 'weap', 'hier', 'path', '2dfx'): section = low; continue
        if low == 'end': section = None; continue
        if section in ('cars', 'peds', 'weap'):
            parts = [p.strip() for p in s.split(',')]
            if len(parts) > 2: names.add(parts[2].lower())
    return names


def main():
    game, out = sys.argv[1], sys.argv[2]
    world_cap = int(sys.argv[3]) if len(sys.argv) > 3 else 32
    actor_cap = int(sys.argv[4]) if len(sys.argv) > 4 else 64
    os.makedirs(out, exist_ok=True)
    actors = actor_txds(game)
    t0 = time.time()
    entries = read_img(os.path.join(game, 'models', 'gta3.dir'), os.path.join(game, 'models', 'gta3.img'))
    src = dst = 0; n = 0; fmts = collections.Counter(); flags = collections.Counter(); failed = []
    texels = 0
    for name, data in entries:
        if not name.lower().endswith('.txd'): continue
        cap = actor_cap if name[:-4].lower() in actors else world_cap
        try:
            ng, stats = convert_txd(data, lambda tn, c=cap: c)
        except Exception as e:
            failed.append((name, str(e))); continue
        open(os.path.join(out, name), 'wb').write(ng)
        src += len(data); dst += len(ng); n += len(stats)
        for s in stats:
            fmts[s['fmt']] += 1; flags[s['flags']] += 1; texels += s['w'] * s['h']
    print(f"{n} textures, {len(failed)} TXDs failed, {time.time()-t0:.0f} s")
    print(f"source {src/1e6:.1f} MB (sector-padded) -> baked {dst/1e6:.2f} MB")
    print(f"texels {texels/1e6:.2f} M = {texels*2/1e6:.1f} MB as 16-bit texels in RAM if all were resident")
    print("formats PAL4/PAL8/RAW16:", [fmts[i] for i in range(3)], " flags (key, translucent):", dict(flags))
    for f in failed[:10]: print("FAILED", f)
    print("actor TXDs:", len(actors))

if __name__ == '__main__':
    main()
