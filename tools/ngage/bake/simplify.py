"""Quadric edge-collapse simplification for ped (skinned) geometry.

The player alone was ~550 of the ~780 triangles drawn per frame on the
device. Peds are simplified at bake time; nothing else is.

Only half-edge collapses (u -> v, v stays as it is), so every vertex that is
left keeps its exact position, UV, prelight and bone weights. Vertices that
must not move are never removed:
  * open boundaries in the index topology: GTA splits vertices at UV seams
    and material borders, so seams and material borders keep their shape and
    textures do not slide
  * non-manifold edges (shared by more than two triangles)
  * a collapse between vertices on different dominant bones (the joints
    would stretch)
A collapse is refused if it flips or nearly degenerates a triangle, or would
make the surface non-manifold. It stops at the target ratio or when the next
collapse would move the surface by more than max_error (model units).

Pure Python (no numpy) so it can be tested on its own; a ped is ~1,000
triangles, which takes well under a second.
"""
import heapq


def _plane_quadric(a, b, c):
    ux, uy, uz = b[0] - a[0], b[1] - a[1], b[2] - a[2]
    vx, vy, vz = c[0] - a[0], c[1] - a[1], c[2] - a[2]
    nx, ny, nz = uy * vz - uz * vy, uz * vx - ux * vz, ux * vy - uy * vx
    ln = (nx * nx + ny * ny + nz * nz) ** 0.5
    if ln == 0:
        return None
    nx, ny, nz = nx / ln, ny / ln, nz / ln
    d = -(nx * a[0] + ny * a[1] + nz * a[2])
    # symmetric 4x4: aa ab ac ad bb bc bd cc cd dd
    return [nx * nx, nx * ny, nx * nz, nx * d, ny * ny, ny * nz, ny * d, nz * nz, nz * d, d * d]


def _quadric_error(q, p):
    x, y, z = p
    return (q[0] * x * x + 2 * q[1] * x * y + 2 * q[2] * x * z + 2 * q[3] * x
            + q[4] * y * y + 2 * q[5] * y * z + 2 * q[6] * y
            + q[7] * z * z + 2 * q[8] * z + q[9])


def _normal(a, b, c):
    ux, uy, uz = b[0] - a[0], b[1] - a[1], b[2] - a[2]
    vx, vy, vz = c[0] - a[0], c[1] - a[1], c[2] - a[2]
    return (uy * vz - uz * vy, uz * vx - ux * vz, ux * vy - uy * vx)


def simplify(pos, tris, mats, bones=None, ratio=0.5, max_error=0.03, min_tris=64):
    """pos: [(x, y, z)] per vertex; tris: [(a, b, c)]; mats: material per
    triangle; bones: dominant bone per vertex or None.
    Returns (tris, mats): the triangles left, in their original order."""
    tris = [tuple(t) for t in tris]
    mats = list(mats)
    m = len(tris)
    target = max(min_tris, int(m * ratio))
    if m <= target:
        return tris, mats
    n = len(pos)
    alive = [len(set(t)) == 3 for t in tris]
    vtris = [set() for _ in range(n)]
    for i, t in enumerate(tris):
        if alive[i]:
            for v in t:
                vtris[v].add(i)

    # fixed vertices: open or non-manifold edges, material borders
    edge_tris = {}
    for i, t in enumerate(tris):
        if not alive[i]:
            continue
        for k in range(3):
            a, b = t[k], t[(k + 1) % 3]
            edge_tris.setdefault((a, b) if a < b else (b, a), []).append(i)
    fixed = [False] * n
    for (a, b), ts in edge_tris.items():
        if len(ts) != 2 or mats[ts[0]] != mats[ts[1]]:
            fixed[a] = fixed[b] = True

    q = [[0.0] * 10 for _ in range(n)]
    for i, t in enumerate(tris):
        if not alive[i]:
            continue
        pq = _plane_quadric(pos[t[0]], pos[t[1]], pos[t[2]])
        if pq is None:
            continue
        for v in t:
            qv = q[v]
            for k in range(10):
                qv[k] += pq[k]

    def neighbours(v):
        s = set()
        for i in vtris[v]:
            s.update(tris[i])
        s.discard(v)
        return s

    def cost(u, v):
        qs = [a + b for a, b in zip(q[u], q[v])]
        return _quadric_error(qs, pos[v])

    version = [0] * n
    heap = []

    def push(u, v):
        if fixed[u] or (bones is not None and bones[u] != bones[v]):
            return
        heapq.heappush(heap, (cost(u, v), u, v, version[u], version[v]))

    for (a, b), ts in edge_tris.items():
        push(a, b)
        push(b, a)

    limit = max_error * max_error
    live = sum(alive)

    def can_collapse(u, v):
        shared = vtris[u] & vtris[v]
        if not shared:
            return False
        # link condition: the vertices both see are exactly the far corners
        # of the triangles they share, or the surface would fold
        if len(neighbours(u) & neighbours(v)) != len(shared):
            return False
        pv = pos[v]
        for i in vtris[u] - shared:
            t = tris[i]
            old = _normal(pos[t[0]], pos[t[1]], pos[t[2]])
            nt = [pv if x == u else pos[x] for x in t]
            new = _normal(nt[0], nt[1], nt[2])
            lo = (old[0] ** 2 + old[1] ** 2 + old[2] ** 2) ** 0.5
            ln = (new[0] ** 2 + new[1] ** 2 + new[2] ** 2) ** 0.5
            if ln <= lo * 0.05:               # nearly degenerate
                return False
            if old[0] * new[0] + old[1] * new[1] + old[2] * new[2] < 0.5 * lo * ln:
                return False                  # flips or turns by more than 60 degrees
        return True

    while live > target and heap:
        c, u, v, vu, vv = heapq.heappop(heap)
        if c > limit:
            break
        if version[u] != vu or version[v] != vv or v not in neighbours(u):
            continue
        if not can_collapse(u, v):
            continue
        shared = vtris[u] & vtris[v]
        for i in shared:
            alive[i] = False
            for x in tris[i]:
                vtris[x].discard(i)
            live -= 1
        for i in list(vtris[u]):
            tris[i] = tuple(v if x == u else x for x in tris[i])
            vtris[v].add(i)
        vtris[u].clear()
        q[v] = [a + b for a, b in zip(q[u], q[v])]
        version[u] += 1
        version[v] += 1
        for w in neighbours(v):
            version[w] += 1
        for w in neighbours(v):
            push(w, v)
            push(v, w)
            for x in neighbours(w):
                if x != v:
                    push(w, x)
    out_t = [t for i, t in enumerate(tris) if alive[i]]
    out_m = [mt for i, mt in enumerate(mats) if alive[i]]
    return out_t, out_m
