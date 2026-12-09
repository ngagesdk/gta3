import os
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, os.path.join(os.path.dirname(__file__), '..', '..', 'tools', 'ngage', 'bake'))
from bake_all import bake_frontend


class FrontendBakeTests(unittest.TestCase):
    def test_only_frontend_files_are_replaced_with_requested_cap(self):
        with tempfile.TemporaryDirectory() as root:
            src = os.path.join(root, 'src', 'models')
            dst = os.path.join(root, 'out', 'models')
            os.makedirs(src)
            os.makedirs(dst)
            for name in ('frontend.txd', 'menu.txd'):
                with open(os.path.join(src, name), 'wb') as f:
                    f.write(name.encode())
            with open(os.path.join(dst, 'gta3.img'), 'wb') as f:
                f.write(b'unchanged')
            caps = []

            def convert(data, cap):
                caps.append(cap('texture'))
                return b'baked:' + data, [{}]

            with patch('bake_all.convert_txd', side_effect=convert):
                bake_frontend(os.path.dirname(src), os.path.dirname(dst), lambda cap: min(cap, 32))
            self.assertEqual(caps, [32, 32])
            for name in ('frontend.txd', 'menu.txd'):
                with open(os.path.join(dst, name), 'rb') as f:
                    self.assertEqual(f.read(), b'baked:' + name.encode())
                with open(os.path.join(src, name), 'rb') as f:
                    self.assertEqual(f.read(), name.encode())
            with open(os.path.join(dst, 'gta3.img'), 'rb') as f:
                self.assertEqual(f.read(), b'unchanged')

    def test_missing_source_and_same_directory_are_rejected(self):
        with tempfile.TemporaryDirectory() as root:
            src = os.path.join(root, 'src', 'models')
            os.makedirs(src)
            with open(os.path.join(src, 'frontend.txd'), 'wb') as f:
                f.write(b'source')
            with self.assertRaises(FileNotFoundError):
                bake_frontend(os.path.dirname(src), os.path.join(root, 'out'), lambda cap: cap)
            self.assertFalse(os.path.exists(os.path.join(root, 'out')))
            with self.assertRaises(ValueError):
                bake_frontend(os.path.dirname(src), os.path.dirname(src), lambda cap: cap)
            with open(os.path.join(src, 'frontend.txd'), 'rb') as f:
                self.assertEqual(f.read(), b'source')


if __name__ == '__main__':
    unittest.main()
