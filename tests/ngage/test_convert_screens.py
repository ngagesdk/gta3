import importlib.util
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

from PIL import Image

SCRIPT = Path(__file__).resolve().parents[2] / 'tools' / 'ngage' / 'convert_screens.py'
spec = importlib.util.spec_from_file_location('convert_screens', SCRIPT)
converter = importlib.util.module_from_spec(spec)
spec.loader.exec_module(converter)


class ConvertScreensTests(unittest.TestCase):
    def test_crop_positions_do_not_stretch(self):
        image = Image.new('RGB', (416, 208))
        for x in range(image.width):
            for y in range(image.height):
                image.putpixel((x, y), (x // 2, y, 0))
        left = converter.convert(image, 'loadsc1.png', (0, 0.5))
        right = converter.convert(image, 'loadsc1.png', (1, 0.5))
        self.assertEqual(left.size, (176, 208))
        self.assertEqual(left.getpixel((0, 100)), (0, 100, 0))
        self.assertEqual(right.getpixel((0, 100)), (120, 100, 0))

    def test_logo_is_not_cropped_and_keeps_transparency(self):
        image = Image.new('RGBA', (256, 128), (255, 0, 0, 255))
        for game_logos, size, bounds in ((False, (176, 208), (0, 60, 176, 148)),
                                        (True, (82, 79), (0, 19, 82, 60))):
            result = converter.convert(image, 'GTA3LOGO256.PNG', game_logos=game_logos)
            self.assertEqual(result.size, size)
            self.assertEqual(result.getchannel('A').getbbox(), bounds)

    def test_cli_writes_all_and_protects_files(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            source = root / 'source'
            output = root / 'output'
            source.mkdir()
            Image.new('RGB', (512, 512), 'red').save(source / 'loadsc1.png')
            Image.new('RGBA', (256, 128), 'red').save(source / 'gta3logo256.png')
            originals = {p.name: p.read_bytes() for p in source.iterdir()}
            config = root / 'positions.json'
            config.write_text(json.dumps({'loadsc1.png': [0, 0.5]}), encoding='utf-8')
            command = [sys.executable, str(SCRIPT), str(source), str(output), '--positions', str(config)]
            subprocess.run(command, check=True, capture_output=True, text=True)
            self.assertEqual({p.name for p in output.iterdir()}, set(originals))
            for path in output.iterdir():
                with Image.open(path) as image:
                    self.assertEqual(image.size, (176, 208))
            self.assertNotEqual(subprocess.run(command, capture_output=True).returncode, 0)
            self.assertNotEqual(subprocess.run([sys.executable, str(SCRIPT), str(source), str(source), '--overwrite'],
                                              capture_output=True).returncode, 0)
            self.assertEqual({p.name: p.read_bytes() for p in source.iterdir()}, originals)
            subprocess.run(command + ['--overwrite', '--game-logos'], check=True, capture_output=True)
            with Image.open(output / 'gta3logo256.png') as image:
                self.assertEqual(image.size, (82, 79))

    def test_invalid_positions_are_reported(self):
        with tempfile.TemporaryDirectory() as temp:
            config = Path(temp) / 'positions.json'
            for value in ([1.1, 0.5], [True, 0.5], [0.5], 'left'):
                config.write_text(json.dumps({'loadsc1.png': value}), encoding='utf-8')
                with self.assertRaises(ValueError):
                    converter.load_positions(config)


if __name__ == '__main__':
    unittest.main()
