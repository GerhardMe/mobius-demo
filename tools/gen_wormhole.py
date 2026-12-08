#!/usr/bin/env python3
# Generates assets/surfaces/wormhole.obj: Saddle's wormhole surface (its
# tools/gen_surfaces.py, wormhole()) with the throat made coarser. Saddle's
# lays rings round the throat, every ring the same 180 points round, so at
# the waist (radius 30) a side is a unit long and the throat held 31,000 of
# the 50,400 triangles, finer than smooth needs (the view and the physics
# light and place by smooth normals). Here a ring has as many points as
# keep its sides near `side_edge` long round, halving towards the throat
# (180, 90 or 45; a ring twice another's joined by a strip of triangles,
# each side of the coarser to two of the finer), and the rings are spaced
# by `profile_edge` of the flare's height near the throat.
#
#   python3 tools/gen_wormhole.py [out.obj]

import math
import os
import sys


def write_obj(path, comment, verts, uvs, faces):
    with open(path, "w") as f:
        for line in comment:
            f.write("# " + line + "\n")
        for v in verts:
            f.write("v %.6f %.6f %.6f\n" % v)
        for t in uvs:
            f.write("vt %.6f %.6f\n" % t)
        for (a, b, c), (ta, tb, tc) in faces:
            f.write("f %d/%d %d/%d %d/%d\n" % (a + 1, ta + 1, b + 1, tb + 1, c + 1, tc + 1))


# ---------------------------------------------------------------------------
# wormhole — as Saddle's (see the top): two square sheets `side` across,
# `apart` apart, joined through a throat of radius `throat` at `hole` (a
# catenoid's flare eased to the sheets), a Gaussian hump on the top sheet.
# Rings: their parameter t (0 at the throat, 1 at the square's edge) steps
# so each ring lies about `profile_edge` (in 3D, along the flare) beyond
# the one before near the throat, growing with distance as Saddle's t² did
# (never wider than its step); each ring's count the most halvings of
# `around` (at most `levels`) that keep its sides `side_edge` long at
# least, never more than the ring outside it.
# ---------------------------------------------------------------------------
def wormhole(side=800.0, hole=(560.0, 400.0), throat=30.0, apart=140.0, hump=(220.0, 400.0), hump_h=60.0,
             hump_w=50.0, rings=70, around=180, levels=2, side_edge=4.0, profile_edge=4.0):
    half = apart / 2.0
    step = 2 ** levels
    def height(r):
        c = throat * math.acosh(max(1.0, r / throat))
        return half * math.tanh(c / half)
    def edge(theta):
        dx, dz = math.cos(theta), math.sin(theta)
        best = 1e30
        for d, p, lo in ((dx, hole[0], 0.0), (dx, hole[0], side), (dz, hole[1], 0.0), (dz, hole[1], side)):
            if abs(d) > 1e-12:
                t = (lo - p) / d
                if t > 0:
                    best = min(best, t)
        return best
    # The directions: the square's corners among them, each side's share a
    # multiple of 2^levels (so every coarser ring's are among them).
    corners = sorted(math.atan2(cz - hole[1], cx - hole[0]) % (2.0 * math.pi)
                     for cx, cz in ((0.0, 0.0), (side, 0.0), (side, side), (0.0, side)))
    spans = [(corners[(i + 1) % 4] - corners[i]) % (2.0 * math.pi) for i in range(4)]
    counts = [max(step, step * round(around * s / (2.0 * math.pi) / step)) for s in spans]
    thetas = [corners[i] + spans[i] * m / counts[i] for i in range(4) for m in range(counts[i])]
    n = len(thetas)

    # The rings' t: each step Saddle's ((k / rings)², its rings), or where
    # that is closer than profile_edge along the flare (near the throat),
    # profile_edge on (measured on the shortest spoke).
    near = min(edge(th) for th in thetas)
    def point(t):
        r = throat + (near - throat) * t
        return r, height(r)
    ts = [0.0]
    while ts[-1] < 1.0:
        t = ts[-1]
        saddle = (math.sqrt(t) + 1.0 / rings) ** 2  # Saddle's next ring
        lo, hi = t, 1.0
        r0, y0 = point(t)
        for _ in range(40):  # the t profile_edge on
            mid = 0.5 * (lo + hi)
            r1, y1 = point(mid)
            if math.hypot(r1 - r0, y1 - y0) < profile_edge:
                lo = mid
            else:
                hi = mid
        t = min(1.0, max(saddle, hi))
        ts.append(1.0 if 1.0 - t < 0.5 * (t - ts[-1]) else t)  # (no sliver of a ring at the edge)
    # Each ring's level (its count n / 2^level), at most the next ring's.
    level = []
    for t in ts:
        r = throat + (near - throat) * t
        L = 0
        while L < levels and 2.0 * math.pi * r / (n >> (L + 1)) <= side_edge:
            L += 1
        level.append(L)
    # (Neighbouring rings differ by one level at most: a strip joins two.)
    for k in range(1, len(ts)):
        level[k] = min(level[k], level[k - 1])
    for k in range(len(ts) - 2, -1, -1):
        level[k] = min(level[k], level[k + 1] + 1)

    verts, uvs, faces = [], [], []
    vert_at, uv_at = {}, {}
    for sheet in (0, 1):
        for k, t in enumerate(ts):
            for j in range(0, n, 1 << level[k]):
                theta = thetas[j]
                r = throat + (edge(theta) - throat) * t
                x, z = hole[0] + r * math.cos(theta), hole[1] + r * math.sin(theta)
                y = height(r)
                if sheet == 0:
                    y += hump_h * math.exp(-((x - hump[0]) ** 2 + (z - hump[1]) ** 2) / (2.0 * hump_w ** 2))
                else:
                    y = -y
                if k > 0 or sheet == 0:
                    vert_at[(sheet, k, j)] = len(verts)
                    verts.append((x, y, z))
                else:
                    vert_at[(sheet, k, j)] = vert_at[(0, 0, j)]
                u = x / (2.0 * side) if sheet == 0 else (2.0 * side - x) / (2.0 * side)
                uv_at[(sheet, k, j)] = len(uvs)
                uvs.append((u, 1.0 - z / side))

    def add(sheet, tri):
        if sheet == 0:
            tri = (tri[0], tri[2], tri[1])
        faces.append((tuple(vert_at[q] for q in tri), tuple(uv_at[q] for q in tri)))

    for sheet in (0, 1):
        for k in range(len(ts) - 1):
            a, b = 1 << level[k], 1 << level[k + 1]
            if a == b:
                for j in range(0, n, a):
                    m = (j + a) % n
                    quad = [(sheet, k, j), (sheet, k + 1, j), (sheet, k + 1, m), (sheet, k, m)]
                    # Split along the shorter diagonal (as Saddle's).
                    p = [verts[vert_at[q]] for q in quad]
                    if math.dist(p[0], p[2]) <= math.dist(p[1], p[3]):
                        tris = ((quad[0], quad[1], quad[2]), (quad[0], quad[2], quad[3]))
                    else:
                        tris = ((quad[0], quad[1], quad[3]), (quad[1], quad[2], quad[3]))
                    for tri in tris:
                        add(sheet, tri)
            else:  # ring k coarser (a = 2b): a side of it to two of k + 1's
                for j in range(0, n, a):
                    m, h = (j + a) % n, j + b
                    inner_j, inner_m = (sheet, k, j), (sheet, k, m)
                    f0, f1, f2 = (sheet, k + 1, j), (sheet, k + 1, h), (sheet, k + 1, m)
                    for tri in ((inner_j, f0, f1), (inner_j, f1, inner_m), (inner_m, f1, f2)):
                        add(sheet, tri)
    return verts, uvs, faces


if __name__ == "__main__":
    here = os.path.dirname(os.path.abspath(__file__))
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(here, "..", "assets", "surfaces", "wormhole.obj")
    verts, uvs, faces = wormhole()
    write_obj(out, ["Generated by tools/gen_wormhole.py (Saddle's tools/gen_surfaces.py wormhole(), the throat coarser)",
                    "Two 800 x 800 sheets, level units (scale 1), joined by a wormhole throat at (560, 400); "
                    "a hump on the top one at (220, 400). UVs: the top sheet the left half, the bottom the right "
                    "(mirrored, seen from below)"], verts, uvs, faces)
    print("%s: %d vertices, %d triangles" % (out, len(verts), len(faces)))
