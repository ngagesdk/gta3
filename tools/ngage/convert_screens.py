"""Crop and scale extracted PNG screens for the N-Gage (requires Pillow).

Usage: python tools/ngage/convert_screens.py INPUT_DIR OUTPUT_DIR [options]

Screens are cropped to 176x208 without stretching. The two menu logos are
contained on a transparent 176x208 canvas instead of being cropped. Use
--game-logos when preparing files for bake_screens.py: the game needs these
logos smaller than the screen to draw them as overlays.

Use --positions with a JSON object mapping PNG filenames to [x, y] crop
positions, where 0 is left/top, 0.5 is centre, and 1 is right/bottom. For
example: {"loadsc1.png": [0.0, 0.5]}. Positions affect only the dimension
that needs cropping. Originals are never overwritten.
"""
import argparse
import json
from pathlib import Path

from PIL import Image, ImageOps

SCREEN_SIZE = (176, 208)
LOGO_SIZE = (82, 79)
LOGOS = {'gta3logo256.png', 'gtalogo128.png'}


def load_positions(path):
    if path is None:
        return {}
    with path.open(encoding='utf-8') as stream:
        positions = json.load(stream)
    if not isinstance(positions, dict):
        raise ValueError('crop positions must be a JSON object')
    result = {}
    for name, position in positions.items():
        if (not isinstance(name, str) or not isinstance(position, list)
                or len(position) != 2 or any(isinstance(v, bool) or not isinstance(v, (int, float))
                                             or not 0 <= v <= 1 for v in position)):
            raise ValueError('each crop position must be a filename mapped to [x, y] in the range 0..1')
        key = name.lower()
        if key in result:
            raise ValueError('duplicate crop position: ' + name)
        result[key] = tuple(position)
    return result


def convert(image, name, position=(0.5, 0.5), game_logos=False):
    if name.lower() in LOGOS:
        size = LOGO_SIZE if game_logos else SCREEN_SIZE
        logo = ImageOps.contain(image.convert('RGBA'), size, Image.Resampling.LANCZOS)
        canvas = Image.new('RGBA', size, (0, 0, 0, 0))
        canvas.paste(logo, ((size[0] - logo.width) // 2, (size[1] - logo.height) // 2))
        return canvas
    mode = 'RGBA' if 'A' in image.getbands() or 'transparency' in image.info else 'RGB'
    return ImageOps.fit(image.convert(mode), SCREEN_SIZE, method=Image.Resampling.LANCZOS, centering=position)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('input', type=Path, help='directory containing original PNG files')
    parser.add_argument('output', type=Path, help='directory for converted PNG files')
    parser.add_argument('--positions', type=Path, help='JSON file with per-image crop positions')
    parser.add_argument('--game-logos', action='store_true', help='write 82x79 transparent menu logos for the screen baker')
    parser.add_argument('--overwrite', action='store_true', help='replace existing output files (never originals)')
    args = parser.parse_args()

    try:
        if not args.input.is_dir():
            raise ValueError('input directory does not exist: ' + str(args.input))
        sources = sorted((p for p in args.input.iterdir() if p.is_file() and p.suffix.lower() == '.png'),
                         key=lambda p: p.name.lower())
        if not sources:
            raise ValueError('no PNG files found in ' + str(args.input))
        positions = load_positions(args.positions)
        names = {p.name.lower() for p in sources}
        unknown = set(positions) - names
        if unknown:
            raise ValueError('crop positions refer to missing files: ' + ', '.join(sorted(unknown)))
        if set(positions) & LOGOS:
            raise ValueError('crop positions cannot be used for menu logos')
        originals = {source.resolve() for source in sources}
        for source in sources:
            destination = args.output / source.name
            if destination.resolve() in originals:
                raise ValueError('output would overwrite an original: ' + str(destination))
            if destination.exists() and not args.overwrite:
                raise ValueError('output already exists (use --overwrite): ' + str(destination))
        args.output.mkdir(parents=True, exist_ok=True)
        for source in sources:
            destination = args.output / source.name
            with Image.open(source) as image:
                converted = convert(image, source.name, positions.get(source.name.lower(), (0.5, 0.5)), args.game_logos)
                converted.save(destination, format='PNG')
            print(f'{source.name}: {converted.width}x{converted.height}')
    except (OSError, ValueError) as error:
        parser.exit(1, f'error: {error}\n')
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
