# Mobius demo

**Live: [mobius.gerhard.page](https://mobius.gerhard.page)**

Particle physics on curved surfaces, in the browser: [Mobius](https://github.com/GerhardMe/mobius)
built for the web, its bodies sliding over humps and through wormhole throats,
drawn as [Saddle](https://github.com/GerhardMe/saddle) drew them.

The physics runs on the CPU (Mobius has only that now), in threaded
WebAssembly, or on one thread where the page cannot start threads (no
cross-origin isolation). The drawing is WebGL2, which every current
browser has, iOS's included. Nothing waits for the browser, so no
browser features beyond those are needed (no JSPI, no WebGPU): a scene
loads over a few frames, and the loading bar is painted between them.

## Run it locally

```bash
git clone --recursive https://github.com/GerhardMe/mobius-demo
cd mobius-demo
nix develop
make serve          # http://localhost:8000/ (reloads itself on each build)
```

The status bar's **Levels** (L) opens the levels: a card for each scene,
and a new, empty map on a surface (a plane, a sphere, a torus, a Möbius
strip, the wormhole). It opens at first, unless the address
names a scene (`?scene=NAME`, `?scene=new:sphere`). **Toolbox** (T) puts
things on the surface: shapes (a square, a circle, a triangle; rigid,
dynamic of a stiffness and strength, or static: walls) and models (the
drawings, each made as set: crate, plank, blob, ball, starfish, creature;
a ruin and a shrine static). Drag a tile onto the surface, or pick one
(it follows the pointer) and tap the surface to put one there, or press
where its middle goes and drag out: how far sets its size, which way its
turn. Esc puts it away; while one is picked, a press on the surface is
its, not a grab. As in Saddle (a body is a particle body or a shape,
grabbed anywhere on it):

| | mouse | touch |
| --- | --- | --- |
| grab a body (drag it along the surface) | drag from it (shift: the whole body, not turning) | one finger from it |
| select a body | click it (shift adds; on nothing: none) | tap it (on nothing: none) |
| select by a box | shift + drag from nothing | long press on nothing, then drag |
| delete | Delete or Backspace (nothing selected: the body under the cursor), or the status bar's Delete | the status bar's Delete (shown while something is selected) |
| turn the camera | drag from nothing (or middle drag) | one finger from nothing |
| move it, zoom | right drag, the wheel | two fingers: together, pinch |

At a phone's width the status bar says only the scene and its speed, its
toggles sized for a finger.

Esc closes the levels, puts the tool away, or clears the selection; G
shows the mesh (and the physics' particles), Space pauses, R restarts the
scene. A body is grabbed while paused too (it alone moves).

The bodies are drawn solid, filled and outlined as the laid objects are: a
shape (a rigid body) as its drawing, each element in its colour; a body of
particles as its particles and joins at their size (a lattice filled, a
limb tapering, a circle a disc), what broke off it apart. The mesh (G)
shows the physics instead: each particle and join,
each shape's outline as it meets things. Selected, a body is outlined in
white. The creature (Displaced's, a rigid head and two eyes one shape,
soft limbs) is selected, grabbed and deleted whole (grabbed whole, with
shift, by its head), its limbs left to the physics.

Five levels: **drift** (the default, on the wormhole: sheets drifting
into each other round still blocks, the creature into the throat),
**globe** (a sphere: bodies set off side by side to the north meet at the
pole), **ring** (a torus: bodies round its outside and through its hole),
**strip** (a Möbius strip: bodies go round and come back on its other
side, mirrored) and **diamond** (a plane: a diamond, one of Mobius's
solids, bobs slowly through it, turning; its cut, a square that grows
and shrinks, shoves the bodies round it). A solid is drawn as its faces,
lit as the surface is, hidden under the surface where it goes through; G
(the mesh) also shows its slice, where it cuts the surface, through it.

The world runs in real time (as many steps of 1/60 s as the time gone by
asks for, at most half of each frame); where its steps take longer than
that the status bar says how fast it runs (drift: about a third).

The page must be served cross-origin isolated (the threads share memory):
`tools/serve.mjs` sends the two headers.

## Deploying

Push to `master` in Forgejo (`ssh://forgejo@forge:2222/gerhard/mobius-demo.git`), on the lab. It is live a minute or two
later: Forgejo builds the image (`Dockerfile`: the site by Nix, and Caddy with the headers it needs, `deploy/Caddyfile`)
and puts it in the lab's cluster (`.forgejo/workflows/deploy.yaml`, `deploy/`). The branch `live` is Forgejo's own note
of the version that is out. GitHub gets a copy of `master` at every push, so don't push there: it is overwritten.

Keep `flake.lock`'s Mobius at the submodule's commit (`git -C mobius pull origin master && nix flake update mobius`).
The build fetches Mobius from GitHub, so push Mobius there first.

## Checks

`tools/shot.sh OUT.png [scene] [seconds] [turn] [tilt] [debug] [WxH] [close]`
takes a picture in headless Chromium on the real GPU (`SOFTWARE=1`:
SwiftShader; `GPU=intel`, the default, or `nvidia`: the card for
Chromium's whole GPU process, here and in the two below), to set beside
Saddle's `--view-save`. `node tools/page-shot.mjs URL OUT.png [SECONDS]
[WxH]` takes the whole page (UI and canvas) through DevTools, printing its
console. `node tools/input-check.mjs URL OUTDIR [--touch]` drives the
pointer (DevTools' mouse and touch events): grabs, selects, deletes, turns
the camera, printing where bodies went and pictures of each step.

## Layout

| | |
| --- | --- |
| `mobius/` | the library (a submodule) |
| `src/main.cpp` | the program: the scene, loading it, the frame loop, what the pointer does (grab, select, delete) |
| `src/view.cpp`, `src/view_gl.cpp` | the map drawn as Saddle draws it: the camera, picking, the bodies' look and colours; WebGL2's passes |
| `src/look.hpp` | Saddle's numbers for the look |
| `web/` | the page (`index.html`, `style.css`, `ui.js`), its icons, the levels' pictures (`previews/`: `make previews`) |
| `assets/` | the scenes, their surface and drawings (Mobius ships none) |
| `cache/` | the scenes' objects laid out (`make cache` after changing a scene: natively, by Mobius's mobius-check) |
| `scripts/server/` | the VPS's hook and unit |
| `tools/` | the server, the picture scripts, the pointer's check |

MIT (`LICENSE`).
