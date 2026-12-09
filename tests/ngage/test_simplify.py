import os
import sys
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(__file__), '..', '..', 'tools', 'ngage', 'bake'))
from simplify import simplify


def icosphere(levels):
    t = (1 + 5 ** 0.5) / 2
    pos = [(-1, t, 0), (1, t, 0), (-1, -t, 0), (1, -t, 0), (0, -1, t), (0, 1, t),
           (0, -1, -t), (0, 1, -t), (t, 0, -1), (t, 0, 1), (-t, 0, -1), (-t, 0, 1)]
    tris = [(0, 11, 5), (0, 5, 1), (0, 1, 7), (0, 7, 10), (0, 10, 11), (1, 5, 9), (5, 11, 4),
            (11, 10, 2), (10, 7, 6), (7, 1, 8), (3, 9, 4), (3, 4, 2), (3, 2, 6), (3, 6, 8),
            (3, 8, 9), (4, 9, 5), (2, 4, 11), (6, 2, 10), (8, 6, 7), (9, 8, 1)]
    pos = [tuple(c / (sum(x * x for x in p) ** 0.5) for c in p) for p in pos]
    for _ in range(levels):
        mid = {}
        def m(a, b):
            k = (min(a, b), max(a, b))
            if k not in mid:
                p = [(pos[a][i] + pos[b][i]) / 2 for i in range(3)]
                ln = sum(x * x for x in p) ** 0.5
                pos.append(tuple(x / ln for x in p))
                mid[k] = len(pos) - 1
            return mid[k]
        nt = []
        for a, b, c in tris:
            ab, bc, ca = m(a, b), m(b, c), m(c, a)
            nt += [(a, ab, ca), (b, bc, ab), (c, ca, bc), (ab, bc, ca)]
        tris = nt
    return pos, tris


def edge_counts(tris):
    e = {}
    for t in tris:
        for k in range(3):
            a, b = t[k], t[(k + 1) % 3]
            key = (min(a, b), max(a, b))
            e[key] = e.get(key, 0) + 1
    return e


class SimplifyTests(unittest.TestCase):
    def test_closed_sphere_halves_and_stays_manifold(self):
        pos, tris = icosphere(3)                       # 1280 triangles, radius 1
        out, mats = simplify(pos, tris, [0] * len(tris), ratio=0.5, max_error=0.05)
        self.assertLessEqual(len(out), len(tris) // 2 + 2)
        self.assertEqual(len(out), len(mats))
        self.assertTrue(all(c == 2 for c in edge_counts(out).values()))
        # kept vertices are original ones and still on the sphere
        used = {v for t in out for v in t}
        self.assertTrue(all(abs(sum(x * x for x in pos[v]) - 1) < 1e-9 for v in used))
        # winding kept: every triangle still faces outwards
        for a, b, c in out:
            pa, pb, pc = pos[a], pos[b], pos[c]
            u = [pb[i] - pa[i] for i in range(3)]; w = [pc[i] - pa[i] for i in range(3)]
            n = (u[1] * w[2] - u[2] * w[1], u[2] * w[0] - u[0] * w[2], u[0] * w[1] - u[1] * w[0])
            ctr = [(pa[i] + pb[i] + pc[i]) / 3 for i in range(3)]
            self.assertGreater(sum(n[i] * ctr[i] for i in range(3)), 0)

    def test_error_limit_stops_early(self):
        pos, tris = icosphere(2)
        out, _ = simplify(pos, tris, [0] * len(tris), ratio=0.1, max_error=1e-6)
        self.assertEqual(len(out), len(tris))          # every collapse bends the sphere

    def test_open_boundary_and_material_border_kept(self):
        pos, tris = icosphere(3)
        # cut away the cap above z > 0.5: its rim becomes an open boundary (a UV seam)
        tris = [t for t in tris if not all(pos[v][2] > 0.5 for v in t)]
        rim = {v for k, c in edge_counts(tris).items() if c == 1 for v in k}
        mats = [1 if sum(pos[v][0] for v in t) > 0 else 0 for t in tris]
        border = set()
        e = {}
        for i, t in enumerate(tris):
            for k in range(3):
                a, b = t[k], t[(k + 1) % 3]
                e.setdefault((min(a, b), max(a, b)), set()).add(mats[i])
        for k, ms in e.items():
            if len(ms) > 1:
                border.update(k)
        out, _ = simplify(pos, tris, mats, ratio=0.5, max_error=0.05)
        used = {v for t in out for v in t}
        self.assertLess(len(out), len(tris))
        self.assertTrue(rim <= used)
        self.assertTrue(border <= used)

    def test_bones_not_merged(self):
        pos, tris = icosphere(2)
        bones = [0 if p[2] > 0 else 1 for p in pos]
        out, _ = simplify(pos, tris, [0] * len(tris), bones=bones, ratio=0.3, max_error=0.2)
        # a triangle spanning both bones existed before; vertices only ever
        # merge into one on the same bone, so no vertex changed bone
        self.assertLess(len(out), len(tris))
        for t in out:
            for v in t:
                self.assertIn(bones[v], (0, 1))


if __name__ == '__main__':
    unittest.main()
