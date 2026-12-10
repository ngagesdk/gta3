"""Bake the PC game data into an N-Gage data folder (same layout as the PC game).
usage: bake_all.py <gamefiles/liberty> <outdir, e.g. out/ngage-data>
                   [--train-texture-cap 32|64] [--menu-texture-cap 32|64|128]
                   [--texture-cap 8|16|32|64|128] [--screens <png dir>]

  models/gta3.img + gta3.dir   TXDs and DFFs converted (bake_textures / dff)
  models/*.txd, txd/*.txd      HUD, fonts, particles, frontend, loading screens
  models/Generic/*.dff         converted
  models/Coll, data, TEXT      copied; *.col repacked (bake_collision: int16 vertices,
                               Q16.16 bounds/spheres/lines/boxes, 'COLQ');
                               text data is read with ScanReals
  anim/ped.ifp, anim/cuts.img  animations delta-compressed (bake_anims: 'ANPQ',
                               floats baked to Q16.16), keys the game's blending
                               recreates within 1 degree / 1 cm dropped
--screens DIR: 176x208 PNGs (boot.png, loadscN.png, splashN.png, mainmenu24.png,
...) become screens/*.ngs, drawn pixel for pixel instead of the stretched
TXD textures of the same name (bake_screens.py; extract_screens.py gets the
originals to start from).

Audio is baked separately (bake_audio.py). Dropped: movies, console-button and
per-console frontend TXDs, the Windows executable and DLLs.

--menu-texture-cap N limits the frontend and menu textures and the loading
screens (default 64: they are resident while a menu is open, and at 128 px
opening the menu on the device ran out of heap; docs/NGAGE_MEMORY.md).
--texture-cap N limits every texture (world, actors, train, HUD, fonts, menus,
loading screens, generic) to N pixels on its longer side, on top of the caps
below. RAM cost per texture on the device is width x height x 2 bytes: the
renderer expands palettes to 16 bit (docs/NGAGE_MEMORY.md)."""
import argparse
import os, shutil, time
from rwfile import read_img, write_img
from txd import convert_txd
from dff import convert_dff, Stats, CHUNK_SIZE
from bake_textures import actor_txds
from bake_collision import convert_col
from bake_screens import bake_screens
import bake_anims

# the game caps world textures to 16 px and actor ones to 32 px when it loads
# them (Streaming.cpp, NGAGE_*_TEXTURE_CAP): baking them that small already
# saves the reading and the downsampling while streaming
WORLD_CAP, ACTOR_CAP = 16, 32
# standalone TXDs: screen-space art for a 176x208 screen (originals target 640x480).
# fonts.txd is loaded but never drawn: text uses the built-in pixel font (Font.cpp).
STANDALONE_CAPS = {'hud.txd': 64, 'particle.txd': 32, 'misc.txd': 32, 'generic.txd': 32,
                   'fonts.txd': 64}
# frontend.txd, menu.txd and the loading screens (txd/): --menu-texture-cap
MENU_TXDS = ('frontend.txd', 'menu.txd')
MENU_CAP = 64
DROP_TXDS = ('fonts_j.txd', 'fonts_p.txd', 'fonts_r.txd', 'frontend_ds3.txd', 'frontend_ds4.txd',
             'frontend_nsw.txd', 'frontend_x360.txd', 'frontend_xone.txd', 'nswbtns.txd',
             'ps3btns.txd', 'x360btns.txd')


def size_of(path):
    total = 0
    for root, _, files in os.walk(path):
        total += sum(os.path.getsize(os.path.join(root, f)) for f in files)
    return total


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('game', help='source PC game data directory')
    parser.add_argument('out', help='baked output directory')
    parser.add_argument('--train-texture-cap', type=int, choices=(32, 64), default=ACTOR_CAP,
                        help='maximum train texture dimension (default: 64)')
    parser.add_argument('--menu-texture-cap', type=int, choices=(32, 64, 128), default=MENU_CAP,
                        help='maximum frontend, menu and loading screen texture dimension (default: 64)')
    parser.add_argument('--texture-cap', type=int, choices=(8, 16, 32, 64, 128), default=None,
                        help='maximum dimension of every texture, applied on top of the per-kind caps')
    parser.add_argument('--screens', default=None,
                        help='directory of 176x208 full-screen PNGs (boot, loading screens, menu backgrounds)')
    args = parser.parse_args()
    limit = (lambda c: min(c, args.texture_cap)) if args.texture_cap else (lambda c: c)
    game, out = args.game, args.out
    t0 = time.time()
    os.makedirs(os.path.join(out, 'models'), exist_ok=True)
    report = []

    # gta3.img
    actors = actor_txds(game)
    st = Stats(); entries = []; ntex = 0
    for name, data in read_img(os.path.join(game, 'models', 'gta3.dir'), os.path.join(game, 'models', 'gta3.img')):
        low = name.lower()
        if low.endswith('.txd'):
            cap = limit(args.train_texture_cap if low == 'train.txd' else ACTOR_CAP if low[:-4] in actors else WORLD_CAP)
            data, stats = convert_txd(data, lambda n, c=cap: c); ntex += len(stats)
        elif low.endswith('.dff'):
            data = convert_dff(data, st)
        entries.append((name, data))
    img_bytes = write_img(os.path.join(out, 'models', 'gta3.dir'), os.path.join(out, 'models', 'gta3.img'), entries)
    if args.texture_cap:
        report.append(f"texture cap: {args.texture_cap} px for every texture")
    report.append(f"models/gta3.img: {len(entries)} entries ({ntex} textures, {st.geos} geometries), {img_bytes/1e6:.1f} MB")
    report.append(f"models: {st.chunked} geometries split into {CHUNK_SIZE:g}-unit chunks, {st.meshes} meshes, vertices {st.verts_in} -> {st.verts_out}, {st.coned} with a normal cone")

    # standalone TXDs
    menu_cap = args.menu_texture_cap
    for sub, cap_of in (('models', lambda n: menu_cap if n in MENU_TXDS else STANDALONE_CAPS.get(n, 64)),
                        ('txd', lambda n: menu_cap)):
        src_dir = os.path.join(game, sub)
        os.makedirs(os.path.join(out, sub), exist_ok=True)
        for f in sorted(os.listdir(src_dir)):
            low = f.lower()
            if not low.endswith('.txd') or low in DROP_TXDS:
                continue
            cap = limit(cap_of(low))
            ng, stats = convert_txd(open(os.path.join(src_dir, f), 'rb').read(), lambda n, c=cap: c)
            open(os.path.join(out, sub, f), 'wb').write(ng)
            report.append(f"{sub}/{f}: {len(stats)} textures, cap {cap}, {len(ng)/1e3:.0f} KB")

    # generic DFFs
    gen_src = os.path.join(game, 'models', 'Generic'); gen_dst = os.path.join(out, 'models', 'Generic')
    os.makedirs(gen_dst, exist_ok=True)
    gst = Stats()
    for f in sorted(os.listdir(gen_src)):
        p = os.path.join(gen_src, f)
        if f.lower().endswith('.dff'):
            open(os.path.join(gen_dst, f), 'wb').write(convert_dff(open(p, 'rb').read(), gst))
        elif f.lower().endswith('.txd'):
            ng, _ = convert_txd(open(p, 'rb').read(), lambda n, c=limit(64): c)
            open(os.path.join(gen_dst, f), 'wb').write(ng)
    report.append(f"models/Generic: {gst.geos} geometries")

    # copied as is
    for sub in ('data', 'TEXT', os.path.join('models', 'Coll')):
        dst = os.path.join(out, sub)
        if os.path.exists(dst):
            shutil.rmtree(dst)
        shutil.copytree(os.path.join(game, sub), dst)
        report.append(f"{sub}: copied, {size_of(dst)/1e6:.1f} MB")

    # collision: repack every .col in the copied folders
    ncol = 0
    for sub in ('data', os.path.join('models', 'Coll')):
        for root, _, files in os.walk(os.path.join(out, sub)):
            for f in files:
                if not f.lower().endswith('.col'):
                    continue
                p = os.path.join(root, f)
                try:
                    data = convert_col(open(p, 'rb').read())
                except Exception as e:
                    os.remove(p)
                    if f.lower() == 'peds.col':
                        # another layout, and nothing loads it (gta3.dat does not
                        # list it; FileLoader reads only the files listed there)
                        report.append(f"{os.path.relpath(p, out)}: left out (not used by the game)")
                    else:
                        report.append(f"{os.path.relpath(p, out)}: not converted ({e}), left out")
                    continue
                open(p, 'wb').write(data); ncol += 1
    report.append(f"collision: {ncol} files repacked")

    # animations
    report += bake_anims.bake(game, out)

    if args.screens:
        report += bake_screens(args.screens, os.path.join(out, 'screens'), log=lambda line: None)

    print('\n'.join(report))
    print(f"total {size_of(out)/1e6:.1f} MB in {out} ({time.time()-t0:.0f} s)")


if __name__ == '__main__':
    main()
