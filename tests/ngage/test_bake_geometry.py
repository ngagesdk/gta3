import os
import sys
import unittest
import numpy as np

sys.path.insert(0, os.path.join(os.path.dirname(__file__), '..', '..', 'tools', 'ngage', 'bake'))
from dff import canonical_vertices, build_meshes


class GeometryBakeTests(unittest.TestCase):
    def test_exact_attributes_and_material_boundaries(self):
        pos = np.array([[0, 0, 0], [1, 0, 0], [0, 1, 0], [0, 0, 0],
                        [0, 0, 0], [0, 0, 0]], dtype=np.int16)
        uv = np.array([[0, 0], [1, 0], [0, 1], [0, 0], [1, 0], [0, 0]], dtype=np.int16)
        light = np.array([[8], [8], [8], [8], [8], [9]], dtype=np.uint8)
        canonical = canonical_vertices([pos, uv, light])
        self.assertEqual(canonical.tolist(), [0, 1, 2, 0, 4, 5])
        tris = np.array([[0, 1, 2], [3, 1, 2], [4, 1, 2], [5, 1, 2], [3, 0, 1]], dtype=np.int32)
        mats = np.array([0, 0, 0, 1, 0], dtype=np.int32)
        meshes = build_meshes(tris, mats, canonical)
        self.assertEqual(len(meshes), 2)
        self.assertEqual(meshes[0][1], [0, 1, 2, 4])
        self.assertEqual(meshes[0][2], [[0, 1, 2], [0, 1, 2], [3, 1, 2], [0, 0, 1]])
        self.assertEqual(meshes[1][1], [5, 1, 2])
        self.assertEqual(len(build_meshes(tris, mats)[0][1]), 5)

    def test_empty_attributes(self):
        self.assertEqual(canonical_vertices([np.zeros((0, 3), dtype=np.int16)]).size, 0)


if __name__ == '__main__':
    unittest.main()
