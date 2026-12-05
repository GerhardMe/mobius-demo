#!/usr/bin/env python3
"""A starfish for the demo (assets/objects/starfish.svg): a jointed body
(Mobius's JointedBody) other than Displaced's creature, to show any drawing
with parts and spines is one. A round middle (rigid), five arms (soft: each
a data-part with a data-spine from inside the middle out to near its tip,
tapering, a rounded tip). Run it to make the file again:

    tools/gen_starfish.py > assets/objects/starfish.svg
"""
import math

MIDDLE = 9.0          # the middle's radius
ARM = 30.0            # from the centre to an arm's tip
BASE, TIP = 5.5, 1.2  # an arm's half width where it leaves the middle, at its tip
JOINTS = 8            # spine points an arm (its root inside the middle)
SIDE = 12             # outline points along each side of an arm

def turned(x, y, a):
    return (x * math.cos(a) - y * math.sin(a), x * math.sin(a) + y * math.cos(a))

def points(ps):
    return " ".join(f"{x:.2f},{y:.2f}" for x, y in ps)

out = ['<?xml version="1.0" encoding="UTF-8"?>',
       '<!-- A starfish: a rigid middle and five soft arms (data-part, data-spine,',
       '     data-limb-*), made by tools/gen_starfish.py. -->',
       '<svg xmlns="http://www.w3.org/2000/svg" viewBox="-32 -32 64 64">',
       f'  <circle cx="0" cy="0" r="{MIDDLE}" fill="#e8743b"/>']
for k in range(5):
    a = 2 * math.pi * k / 5 - math.pi / 2
    root = MIDDLE * 0.55
    spine = [turned(root + (ARM - TIP - root) * i / (JOINTS - 1), 0.0, a) for i in range(JOINTS)]
    left, right = [], []
    start = MIDDLE * 0.3
    for i in range(SIDE + 1):
        x = start + (ARM - TIP - start) * i / SIDE
        w = BASE + (TIP - BASE) * (x - start) / (ARM - TIP - start)
        left.append(turned(x, -w, a))
        right.append(turned(x, w, a))
    tip = [turned(ARM - TIP + TIP * math.sin(t), -TIP * math.cos(t), a)
           for t in [math.pi * j / 6 for j in range(1, 6)]]
    outline = left + tip + right[::-1]
    out.append(f'  <g data-part="arm-{k}" data-spine="{points(spine)}"')
    out.append('     data-limb-bend="1.0" data-limb-stiffness="3 6" data-limb-spring-damping="1.0"')
    out.append('     data-limb-drag="1.0" data-limb-density="0.3">')
    out.append(f'    <polygon points="{points(outline)}" fill="#e8743b"/>')
    out.append('  </g>')
out.append('</svg>')
print("\n".join(out))
