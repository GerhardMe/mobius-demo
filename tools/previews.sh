#!/usr/bin/env bash
# The levels' pictures (web/previews/NAME.png, 640 × 400, shown smaller: the cards in the
# Levels window): each scene a second in (globe and ring 9, diamond 2), from higher, the whole surface (drift zoomed 1.4 on its first body); each new
# map's surface (new-NAME.png) from above at an angle. Inside nix develop,
# after make (tools/shot.sh: headless Chromium on the GPU).
set -euo pipefail
cd "$(git rev-parse --show-toplevel)"
mkdir -p web/previews
for scene in assets/scenes/*.json; do
    name=$(basename "$scene" .json)
    zoom=0 at=1 tilt=1.0 # (the whole surface)
    [ "$name" = drift ] && zoom=1.4
    [ "$name" != drift ] && at=9 tilt=0.8 # (the globe's bodies met at the pole)
    [ "$name" = diamond ] && at=2 # (risen through the plane: at 9 it is under it)
    tools/shot.sh "web/previews/$name.png" "$name" $at 0.3 $tilt 0 640x400 $zoom
done
for surface in plane sphere torus mobius wormhole; do
    tools/shot.sh "web/previews/new-$surface.png" "new:$surface" 0 0.5 0.7 0 640x400
done
