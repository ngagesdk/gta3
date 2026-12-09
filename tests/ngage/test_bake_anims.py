import os
import struct
import sys
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(__file__), '..', '..', 'tools', 'ngage', 'bake'))
import bake_anims as anim


class AnimationBakeTests(unittest.TestCase):
    def test_fixed_rounding_and_range(self):
        writer = anim.Writer()
        for value in (0, 0.5 / 65536, -0.5 / 65536, 32767, -32767):
            writer.fixed(value)
        self.assertEqual(struct.unpack('<5i', writer), (0, 1, -1, 2147418112, -2147418112))
        for value in (float('nan'), float('inf'), -float('inf'), 32768, -32768):
            with self.assertRaises(ValueError):
                anim.Writer().fixed(value)

    def test_large_translations_and_absolute_escape(self):
        seq = dict(name='root', bone=0, rots=[(0, 0, 0, 1)] * 2,
                   trans=[(130, -150, 200), (-140, 160, -210)], times=[0.25, 1.25])
        encoded = anim.compress_sequence(seq)
        flags = struct.unpack_from('<H', encoded)[0]
        self.assertTrue(flags & anim.HAS_TRANS_LARGE)
        self.assertEqual(struct.unpack_from('<8i', encoded, 2),
                         (16384, 81920, 130 * 65536, -150 * 65536, 200 * 65536,
                          -140 * 65536, 160 * 65536, -210 * 65536))
        offset = 2 + 8 * 4 + 3 * 2
        for expected in (-140, 160, -210):
            marker, escape, raw = struct.unpack_from('<BHi', encoded, offset)
            self.assertEqual((marker, escape, raw), (128, 32768, expected * 65536))
            offset += 7
        self.assertEqual(struct.unpack_from('<BH', encoded, offset), (127, 256))
        self.assertEqual(offset + 3, len(encoded))
        self.assertEqual(anim.write_anpx('ped', [('test', [seq])])[:4], b'ANPX')

    def test_short_translation_and_rotation_only(self):
        for translations in ([], [(1, -2, 3), (2, -1, 4)]):
            seq = dict(name='node', bone=-1, rots=[(0, 0, 0, 1)] * 2,
                       trans=translations, times=[0, 0.5])
            encoded = anim.compress_sequence(seq)
            flags, start, end = struct.unpack_from('<Hii', encoded)
            self.assertEqual((start, end), (0, 32768))
            self.assertEqual(bool(flags & anim.KF_TRANS), bool(translations))
            self.assertFalse(flags & anim.HAS_TRANS_LARGE)
            if translations:
                self.assertEqual(struct.unpack_from('<6h', encoded, 10), (128, -256, 384, 256, -128, 512))


if __name__ == '__main__':
    unittest.main()
