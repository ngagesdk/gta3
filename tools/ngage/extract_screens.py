"""Extract the full-screen images (start splash, island splashes, loading
screens, menu backgrounds) and the menu logo from the user's own GTA III PC
files as PNGs, to redraw them for the N-Gage's 176x208 screen.

usage: extract_screens.py <gamefiles/liberty> <outdir> [--aspect 4:3] [--align center]

For every image it writes
  <outdir>/original/<name>.png     the texture as stored (often 512x512)
  <outdir>/176x208/<name>.png      a starting point at the screen's size: the
                                   image as the PC showed it (stretched to
                                   --aspect, 4:3 by default), scaled to 208 px
                                   high and cropped to 176 px wide (--align);
                                   logos with their alpha, at about the size
                                   the game draws them (82x79)
  <outdir>/screens.txt             which image the game shows where
Needs numpy and Pillow, like the baker (tools/ngage/bake).
"""
import argparse, os, sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), 'bake'))
from PIL import Image                                   # noqa: E402
from rwfile import chunks, ID_TEXDICTIONARY, ID_TEXTURENATIVE, ID_STRUCT   # noqa: E402
from txd import decode_d3d8_texture                     # noqa: E402

SCREEN_W, SCREEN_H = 176, 208

# Where the game shows them (src/liberty/core/main.cpp, Frontend.cpp)
TXD_SCREENS = {                     # txd/<name>.txd, one texture each
    'mainsc1': 'LoadingScreen without RANDOMSPLASH (every loading screen)',
    'mainsc2': 'the same in French/German or censored builds',
    'splash1': 'island change: Portland (GetLevelSplashScreen)',
    'splash2': 'island change: Staunton Island',
    'splash3': 'island change: Shoreside Vale',
}
for i in range(26):
    TXD_SCREENS['loadsc%d' % i] = 'loading screen (GetRandomSplashScreen, scripts)'
TXD_SCREENS['loadsc0'] = 'boot and new game (LoadingScreen with RANDOMSPLASH)'
TXD_SCREENS['loadsc24'] = 'boot in French/German builds; also a random loading screen'
MENU_BACKGROUNDS = {                # models/menu.txd (MenuFilenames)
    'mainmenu24': 'menu background: start, pause and stats pages',
    'singleplayer24': 'menu background: new game, load, delete, exit pages',
    'playersetup24': 'menu background: options pages',
    'findgame24': 'menu background: controls pages',
    'connection24': 'menu background: multiplayer (unused)',
    'hostgame24': 'menu background: multiplayer (unused)',
    'multiplayer24': 'menu background: multiplayer (unused)',
}
# Logos keep their alpha and are drawn at their own size, centred where the
# game draws them: about (88, 58) on the N-Gage, where the PC texture comes
# out about 82x79 (the start and pause menus).
LOGO_BOX = (82, 79)
MENU_LOGOS = {
    'gtalogo128': 'menu logo (start and pause menus)',
    'gta3logo256': 'menu logo in French/German or censored builds',
}


def find_ci(directory, name):
    """The PC files' case varies (TXD\\LOADSC1.TXD, txd/loadsc1.txd)."""
    if not os.path.isdir(directory):
        return None
    for entry in os.listdir(directory):
        if entry.lower() == name.lower():
            return os.path.join(directory, entry)
    return None


def textures(path):
    """Decoded textures (name, RGBA array) of a PC TXD file."""
    buf = open(path, 'rb').read()
    for t, o, s, _ in chunks(buf):
        if t != ID_TEXDICTIONARY:
            continue
        for t2, o2, s2, _ in chunks(buf, o, o + s):
            if t2 != ID_TEXTURENATIVE:
                continue
            for t3, o3, s3, _ in chunks(buf, o2, o2 + s2):
                if t3 == ID_STRUCT:
                    try:
                        tex = decode_d3d8_texture(buf[o3:o3 + s3])
                    except ValueError:
                        break                            # not a PC texture
                    yield tex['name'], tex['rgba']
                    break


def fit_to_screen(img, aspect, align):
    """The image as the PC showed it (stretched to `aspect`), scaled to the
    screen's height and cropped to its width."""
    shown_w = max(SCREEN_W, round(SCREEN_H * aspect))
    scaled = img.resize((shown_w, SCREEN_H), Image.LANCZOS)
    x = {'left': 0, 'center': (shown_w - SCREEN_W) // 2, 'right': shown_w - SCREEN_W}[align]
    return scaled.crop((x, 0, x + SCREEN_W, SCREEN_H))


def parse_aspect(text):
    w, _, h = text.partition(':')
    try:
        return float(w) / float(h) if h else float(w)
    except ValueError:
        raise argparse.ArgumentTypeError('aspect like 4:3 or 1.333')


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    ap.add_argument('game', help='the PC release (gamefiles/liberty)')
    ap.add_argument('out', help='output directory')
    ap.add_argument('--aspect', type=parse_aspect, default=4 / 3,
                    help='shape the PC showed the images in (default 4:3)')
    ap.add_argument('--align', choices=('left', 'center', 'right'), default='center',
                    help='which part of the wider image to keep (default center)')
    args = ap.parse_args()

    for sub in ('original', '%dx%d' % (SCREEN_W, SCREEN_H)):
        os.makedirs(os.path.join(args.out, sub), exist_ok=True)

    found, listing = 0, []

    def save(name, rgba, where):
        nonlocal found
        img = Image.fromarray(rgba, 'RGBA').convert('RGB')     # full-screen: no alpha
        img.save(os.path.join(args.out, 'original', name + '.png'))
        fit_to_screen(img, args.aspect, args.align).save(
            os.path.join(args.out, '%dx%d' % (SCREEN_W, SCREEN_H), name + '.png'))
        listing.append('%-16s %4dx%-4d %s' % (name, img.width, img.height, where))
        found += 1

    def save_logo(name, rgba, where):
        nonlocal found
        img = Image.fromarray(rgba, 'RGBA')                    # logos keep their alpha
        img.save(os.path.join(args.out, 'original', name + '.png'))
        img.resize(LOGO_BOX, Image.LANCZOS).save(
            os.path.join(args.out, '%dx%d' % (SCREEN_W, SCREEN_H), name + '.png'))
        listing.append('%-16s %4dx%-4d %s, shown about %dx%d'
                       % (name, img.width, img.height, where, LOGO_BOX[0], LOGO_BOX[1]))
        found += 1

    txd_dir = find_ci(args.game, 'txd')
    for name, where in TXD_SCREENS.items():
        path = find_ci(txd_dir, name + '.txd') if txd_dir else None
        if not path:
            listing.append('%-16s missing   %s' % (name, where))
            continue
        for tex_name, rgba in textures(path):
            save(name if tex_name.lower() == name else '%s_%s' % (name, tex_name.lower()), rgba, where)

    menu = find_ci(find_ci(args.game, 'models') or '', 'menu.txd')
    wanted = {k.lower(): v for k, v in MENU_BACKGROUNDS.items()}
    logos = dict(MENU_LOGOS)
    if menu:
        for tex_name, rgba in textures(menu):
            if tex_name.lower() in wanted:
                save(tex_name.lower(), rgba, wanted.pop(tex_name.lower()))
            elif tex_name.lower() in logos:
                save_logo(tex_name.lower(), rgba, logos.pop(tex_name.lower()))
    wanted.update(logos)
    for name, where in wanted.items():
        listing.append('%-16s missing   %s' % (name, where))

    with open(os.path.join(args.out, 'screens.txt'), 'w') as f:
        f.write('name             stored    shown as\n')
        f.write('\n'.join(listing) + '\n')
    print('%d images written to %s (see screens.txt)' % (found, args.out))
    return 0 if found else 1


if __name__ == '__main__':
    sys.exit(main())
