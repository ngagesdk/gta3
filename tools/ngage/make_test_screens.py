"""Test images for the full-screen image path: one 176x208 PNG per name the
game asks for (boot, loadsc0..25, splash1..3, mainsc1/2, the menu
backgrounds), each a gradient with a frame, a colour bar and its name in
large letters, so on the device you can see which image is drawn and that it
is pixel-exact (the frame is 1 px wide, at the very edge). The menu logos
(gtalogo128, gta3logo256) are 80x64 badges with see-through corners.

usage: make_test_screens.py <outdir>      then: bake/bake_screens.py <outdir> <data>/screens
Standard library only.
"""
import colorsys, os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), 'bake'))
from bake_screens import write_png, SCREEN_W, SCREEN_H

# 5x7 font, each glyph 7 rows of 5 bits (bit 4 = left column)
FONT = {
    'A': '0E 11 11 1F 11 11 11', 'B': '1E 11 11 1E 11 11 1E', 'C': '0E 11 10 10 10 11 0E',
    'D': '1E 11 11 11 11 11 1E', 'E': '1F 10 10 1E 10 10 1F', 'F': '1F 10 10 1E 10 10 10',
    'G': '0E 11 10 17 11 11 0F', 'H': '11 11 11 1F 11 11 11', 'I': '0E 04 04 04 04 04 0E',
    'J': '07 02 02 02 02 12 0C', 'K': '11 12 14 18 14 12 11', 'L': '10 10 10 10 10 10 1F',
    'M': '11 1B 15 15 11 11 11', 'N': '11 11 19 15 13 11 11', 'O': '0E 11 11 11 11 11 0E',
    'P': '1E 11 11 1E 10 10 10', 'Q': '0E 11 11 11 15 12 0D', 'R': '1E 11 11 1E 14 12 11',
    'S': '0F 10 10 0E 01 01 1E', 'T': '1F 04 04 04 04 04 04', 'U': '11 11 11 11 11 11 0E',
    'V': '11 11 11 11 11 0A 04', 'W': '11 11 11 15 15 15 0A', 'X': '11 11 0A 04 0A 11 11',
    'Y': '11 11 0A 04 04 04 04', 'Z': '1F 01 02 04 08 10 1F',
    '0': '0E 11 13 15 19 11 0E', '1': '04 0C 04 04 04 04 0E', '2': '0E 11 01 02 04 08 1F',
    '3': '1F 02 04 02 01 11 0E', '4': '02 06 0A 12 1F 02 02', '5': '1F 10 1E 01 01 11 0E',
    '6': '06 08 10 1E 11 11 0E', '7': '1F 01 02 04 08 08 08', '8': '0E 11 11 0E 11 11 0E',
    '9': '0E 11 11 0F 01 02 0C', ' ': '00 00 00 00 00 00 00', 'x': '00 00 11 0A 04 0A 11',
}

NAMES = (['boot', 'mainsc1', 'mainsc2', 'splash1', 'splash2', 'splash3']
         + ['loadsc%d' % i for i in range(26)]
         + ['mainmenu24', 'singleplayer24', 'playersetup24', 'findgame24',
            'connection24', 'hostgame24', 'multiplayer24'])


LOGOS = {'gtalogo128': (80, 64), 'gta3logo256': (80, 64)}


def text(img, s, x0, y0, k, col):
    for n, ch in enumerate(s):
        rows = [int(v, 16) for v in FONT.get(ch, FONT[' ']).split()]
        for gy, bits in enumerate(rows):
            for gx in range(5):
                if bits >> (4 - gx) & 1:
                    for yy in range(y0 + gy * k, y0 + (gy + 1) * k):
                        for xx in range(x0 + (n * 6 + gx) * k, x0 + (n * 6 + gx + 1) * k):
                            if 0 <= xx < SCREEN_W and 0 <= yy < SCREEN_H:
                                img[yy][xx] = col


def centred(img, s, y, col, shadow=(0, 0, 0)):
    k = max(1, min(4, (SCREEN_W - 8) // (len(s) * 6)))
    x = (SCREEN_W - (len(s) * 6 - 1) * k) // 2
    text(img, s, x + 1, y + 1, k, shadow)
    text(img, s, x, y, k, col)
    return 8 * k


def make(name, index):
    hue = index / len(NAMES)
    img = []
    for y in range(SCREEN_H):                   # vertical gradient in the image's own hue
        r, g, b = colorsys.hsv_to_rgb(hue, 0.7, 0.25 + 0.65 * y / (SCREEN_H - 1))
        img.append([(int(r * 255), int(g * 255), int(b * 255))] * SCREEN_W)
    img = [list(row) for row in img]
    for x in range(SCREEN_W):                   # grey ramp: shows the dither
        v = x * 255 // (SCREEN_W - 1)
        for y in range(150, 166):
            img[y][x] = (v, v, v)
    for i in range(8):                          # colour bar
        c = tuple(int(v * 255) for v in colorsys.hsv_to_rgb(i / 8, 1, 1))
        for y in range(170, 186):
            for x in range(8 + i * 20, 8 + i * 20 + 20):
                img[y][x] = c
    for x in range(SCREEN_W):                   # 1 px frame at the edge
        img[0][x] = img[SCREEN_H - 1][x] = (255, 255, 255)
    for y in range(SCREEN_H):
        img[y][0] = img[y][SCREEN_W - 1] = (255, 255, 255)
    y = 30
    if name == 'boot':
        y += centred(img, 'NGAGE', y, (255, 220, 80)) + 8
        y += centred(img, 'BOOT SPLASH', y, (255, 255, 255)) + 8
    else:
        y += centred(img, 'TEST', y, (255, 220, 80)) + 8
        y += centred(img, name.upper(), y, (255, 255, 255)) + 8
    centred(img, '176x208', y + 8, (200, 200, 200))
    return img


def make_logo(name, w, h):
    """An ellipse badge, outlined, 'LOGO' on it; outside it alpha 0."""
    img = []
    for y in range(h):
        row = []
        for x in range(w):
            dx, dy = (x + 0.5 - w / 2) / (w / 2), (y + 0.5 - h / 2) / (h / 2)
            d = dx * dx + dy * dy
            if d > 1:
                row.append((0, 0, 0, 0))
            elif d > 0.8:
                row.append((255, 255, 255, 255))
            else:
                v = int(120 + 100 * y / h)
                row.append((v, 30, 30, 255))
        img.append(row)
    rgb = [[p[:3] for p in r] for r in img]
    centred_in(rgb, 'LOGO', w, h // 2 - 8, (255, 220, 80))
    return [[rgb[y][x] + (img[y][x][3],) for x in range(w)] for y in range(h)]


def centred_in(img, s, w, y, col):
    k = 2
    x = (w - (len(s) * 6 - 1) * k) // 2
    for n, ch in enumerate(s):
        rows = [int(v, 16) for v in FONT[ch].split()]
        for gy, bits in enumerate(rows):
            for gx in range(5):
                if bits >> (4 - gx) & 1:
                    for yy in range(y + gy * k, y + (gy + 1) * k):
                        for xx in range(x + (n * 6 + gx) * k, x + (n * 6 + gx + 1) * k):
                            img[yy][xx] = col


def main():
    if len(sys.argv) != 2:
        print(__doc__)
        return 2
    out = sys.argv[1]
    os.makedirs(out, exist_ok=True)
    for i, name in enumerate(NAMES):
        write_png(os.path.join(out, name + '.png'), SCREEN_W, SCREEN_H, make(name, i))
    for name, (w, h) in LOGOS.items():
        write_png(os.path.join(out, name + '.png'), w, h, make_logo(name, w, h))
    print('%d test screens and %d logos in %s' % (len(NAMES), len(LOGOS), out))
    return 0


if __name__ == '__main__':
    sys.exit(main())
