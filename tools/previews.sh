#!/usr/bin/env bash
# The levels' pictures (web/previews/NAME.png, 640 × 400, shown smaller: the cards in the
# Levels window): each scene a second in, from higher, zoomed 2.5 on its first body (drift 1.4); each new
# map's surface (new-NAME.png) from above at an angle. Inside nix develop,
# after make (tools/shot.sh: headless Chromium on the GPU).
set -euo pipefail
cd "$(git rev-parse --show-toplevel)"
mkdir -p web/previews
for scene in assets/scenes/*.json; do
    name=$(basename "$scene" .json)
    zoom=2.5
    [ "$name" = drift ] && zoom=1.4
    tools/shot.sh "web/previews/$name.png" "$name" 1 0.3 1.0 0 640x400 $zoom
done
for surface in plane sphere torus wormhole; do
    tools/shot.sh "web/previews/new-$surface.png" "new:$surface" 0 0.5 0.7 0 640x400
done
