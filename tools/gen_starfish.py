#!/usr/bin/env python3
"""A starfish for the demo (assets/objects/starfish.svg): one outline, a
round middle and five tapering arms with rounded tips, filled as a soft
body of particles (no parts: all of it soft). Its edge in polar terms: at
angle the middle's radius plus the arm's length times a power of how
near the angle is to the nearest arm's axis (1 on it, 0 halfway to the
next). Run it to make the file again:

    tools/gen_starfish.py > assets/objects/starfish.svg
"""
import math

MIDDLE = 9.0   # the middle's radius (between the arms)
ARM = 30.0     # from the centre to an arm's tip
POWER = 2.4    # how sharply an arm tapers (higher: thinner arms)
POINTS = 200   # round the outline

out = ['<?xml version="1.0" encoding="UTF-8"?>',
       '<!-- A starfish: one outline, a middle and five arms, made by',
       '     tools/gen_starfish.py. -->',
       '<svg xmlns="http://www.w3.org/2000/svg" viewBox="-32 -32 64 64">']
ps = []
gap = 2 * math.pi / 5  # the angle between arms
for i in range(POINTS):
    a = 2 * math.pi * i / POINTS - math.pi / 2
    off = (a + math.pi / 2) % gap  # the angle from the nearest arm's axis
    off = min(off, gap - off)
    r = MIDDLE + (ARM - MIDDLE) * (1.0 - off / (0.5 * gap)) ** POWER
    ps.append((r * math.cos(a), r * math.sin(a)))
out.append('  <polygon points="' + " ".join(f"{x:.2f},{y:.2f}" for x, y in ps) + '" fill="#e8743b"/>')
out.append('</svg>')
print("\n".join(out))
