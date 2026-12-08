#!/usr/bin/env python3
# Generates the surfaces a new map can be made on (assets/surfaces/): a
# plane, a sphere, a torus and a Möbius strip, as triangle meshes in OBJ,
# each triangle wound counter-clockwise seen from outside (the strip has no
# outside: its triangles wound alike but along its seam, where its ends
# meet turned over; Mobius takes that, a mirror across those sides).
# Mobius scales a new map to about 800 across (Scene::fitScale), so these
# are made about 1 across, as finely as keeps a side some 10 to 15 units
# there (the wormhole's sheets'). Checked as written: every edge in two
# triangles (an open edge in one), and V − E + F (the Euler characteristic:
# 2 a sphere, 0 a torus or a strip, 1 a plane).
#
#   python3 tools/gen_surfaces.py [output folder]

import math
import os
import sys
from collections import Counter


def write_obj(path, comment, verts, faces):
    with open(path, "w") as f:
        for line in comment:
            f.write("# " + line + "\n")
        for v in verts:
            f.write("v %.6f %.6f %.6f\n" % v)
        for a, b, c in faces:
            f.write("f %d %d %d\n" % (a + 1, b + 1, c + 1))


# Every edge's count of triangles (2 inside, 1 on an open edge) and the
# Euler characteristic.
def check(name, verts, faces):
    edges = Counter()
    for f in faces:
        for i in range(3):
            edges[tuple(sorted((f[i], f[(i + 1) % 3])))] += 1
    bad = sum(1 for c in edges.values() if c > 2)
    open_ = sum(1 for c in edges.values() if c == 1)
    lengths = sorted(math.dist(verts[a], verts[b]) for a, b in edges)
    print("%-16s %6d vertices %6d triangles, Euler %d, %d open edges, %d over-shared; sides %.4f to %.4f"
          % (name, len(verts), len(faces), len(verts) - len(edges) + len(faces), open_, bad, lengths[0], lengths[-1]))
    directed = Counter((f[i], f[(i + 1) % 3]) for f in faces for i in range(3))
    clashes = sum(1 for c in directed.values() if c > 1)
    volume = sum(dot(verts[a], cross(verts[b], verts[c])) for a, b, c in faces) / 6
    print("%-16s wound alike: %s, volume %.4f" % ("", "yes" if clashes == 0 else "no (%d clashes)" % clashes, volume))
    assert bad == 0 and (clashes == 0 or open_ > 0)


def cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def dot(a, b):
    return sum(x * y for x, y in zip(a, b))


# A grid of n × m quads (u round, v across), each split along its shorter
# diagonal; at(i, j) the point (i from 0 to n, j 0 to m), same(i, j) the
# vertex a grid point is (to join ends: a wrap, a turn over).
def grid(n, m, at, same):
    verts, index = [], {}
    for i in range(n + 1):
        for j in range(m + 1):
            key = same(i, j)
            if key not in index:
                index[key] = len(verts)
                verts.append(at(*key))
    faces = []
    for i in range(n):
        for j in range(m):
            q = [index[same(i, j)], index[same(i + 1, j)], index[same(i + 1, j + 1)], index[same(i, j + 1)]]
            p = [verts[k] for k in q]
            if math.dist(p[0], p[2]) <= math.dist(p[1], p[3]):
                faces += [(q[0], q[1], q[2]), (q[0], q[2], q[3])]
            else:
                faces += [(q[0], q[1], q[3]), (q[1], q[2], q[3])]
    return verts, faces


# A flat square, 1 across, facing +y.
def plane(n=64):
    return grid(n, n, lambda i, j: (i / n - 0.5, 0.0, 0.5 - j / n), lambda i, j: (i, j))


# A sphere, 0.5 in radius: an icosahedron's faces cut `levels` times into
# four, pushed out onto the sphere.
def sphere(levels=5, r=0.5):
    t = (1 + math.sqrt(5)) / 2
    verts = [(-1, t, 0), (1, t, 0), (-1, -t, 0), (1, -t, 0), (0, -1, t), (0, 1, t), (0, -1, -t), (0, 1, -t),
             (t, 0, -1), (t, 0, 1), (-t, 0, -1), (-t, 0, 1)]
    faces = [(0, 11, 5), (0, 5, 1), (0, 1, 7), (0, 7, 10), (0, 10, 11), (1, 5, 9), (5, 11, 4), (11, 10, 2),
             (10, 7, 6), (7, 1, 8), (3, 9, 4), (3, 4, 2), (3, 2, 6), (3, 6, 8), (3, 8, 9), (4, 9, 5), (2, 4, 11),
             (6, 2, 10), (8, 6, 7), (9, 8, 1)]
    def onto(p):
        l = math.sqrt(sum(c * c for c in p))
        return tuple(r * c / l for c in p)
    verts = [onto(v) for v in verts]
    for _ in range(levels):
        middle = {}
        def mid(a, b):
            key = (min(a, b), max(a, b))
            if key not in middle:
                middle[key] = len(verts)
                verts.append(onto(tuple((x + y) / 2 for x, y in zip(verts[a], verts[b]))))
            return middle[key]
        out = []
        for a, b, c in faces:
            ab, bc, ca = mid(a, b), mid(b, c), mid(c, a)
            out += [(a, ab, ca), (b, bc, ab), (c, ca, bc), (ab, bc, ca)]
        faces = out
    return verts, faces


# A torus round +y: its ring R, its tube r (about 1 across).
def torus(n=128, m=48, R=0.36, r=0.14):
    def at(i, j):
        a, b = 2 * math.pi * i / n, 2 * math.pi * j / m
        out = R + r * math.cos(b)
        return (out * math.cos(a), r * math.sin(b), out * math.sin(a))
    verts, faces = grid(n, m, at, lambda i, j: (i % n, j % m))
    return verts, [(a, c, b) for a, b, c in faces]  # (outward: the grid runs the other way round)


# A Möbius strip: a band of width w round a circle of radius R, turned a
# half turn on the way round, so its end meets its start upside down
# (grid point (n, j) is (0, m − j)): one-sided, so its triangles cannot all
# be wound alike (those along the seam disagree with their neighbours).
def mobius(n=160, m=16, R=0.36, w=0.24):
    def at(i, j):
        a = 2 * math.pi * i / n
        s = w * (j / m - 0.5)
        out = R + s * math.cos(a / 2)
        return (out * math.cos(a), s * math.sin(a / 2), out * math.sin(a))
    return grid(n, m, at, lambda i, j: (i, j) if i < n else (0, m - j))


if __name__ == "__main__":
    here = os.path.dirname(os.path.abspath(__file__))
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(here, "..", "assets", "surfaces")
    note = "Generated by tools/gen_surfaces.py"
    for name, what, made in (("plane", "A flat square", plane()),
                             ("sphere", "A sphere (an icosphere cut five times)", sphere()),
                             ("torus", "A torus, its ring 0.36, its tube 0.14", torus()),
                             ("mobius", "A Moebius strip: one-sided, its ends meeting turned over", mobius())):
        check(name, *made)
        write_obj(os.path.join(out, name + ".obj"), [note, what], *made)
