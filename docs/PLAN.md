# Plan

## B1. One scene running and drawn in the browser — done (2026-11-29)

The scene (`?scene=`) stepped on the GPU through the browser's WebGPU,
drawn as Saddle draws it (its MapView and GlMap ported: the surface lit per
corner, its mesh's edges in debug, the level's edge, the bodies drawn by
the physics on the GPU, supersampled 2 × 2), the camera Saddle's (turn,
move, zoom). Mobius gained the bodies' drawing on WebGPU (the GLSL draw
program in WGSL). Checked against `saddle --view-save` (break.json from the
front at t 0, from above with the mesh at t 2, close on a body at t 2): the
same look. Headless Chromium, Intel UHD 620: 59 frames a second on hump
(the display's), 42–44 on break and wormhole; the CPU's part 0.8 ms.

## B1.5. Fallbacks — done (2026-11-29)

- The physics switched between the GPU and the CPU while it runs (a button,
  P; Mobius's `ParticleWorld::setGpu`, called through a JSPI export since
  going to the CPU waits for the GPU's world). Checked: GPU → CPU → GPU in
  one run.
- The bodies made on the CPU for a world stepped there (Mobius's
  `meshBodies`, the GPU's look, layers and order): 6 of 439,000 pixels
  differ from the GPU's drawing.
- No WebGPU (no `navigator.gpu`, or no adapter: Firefox, and Chromium on
  Linux without flags): the physics on the CPU, drawn with WebGL2 (Saddle's
  GlMap in GLSL ES 3.00). Checked in headless Chromium without WebGPU: 11
  of 439,000 pixels differ from WebGPU's picture.
- Found: on this laptop the CPU (threaded WebAssembly) steps break.json at
  60 frames a second, 4.6 ms a step; the Intel GPU 42–44. Small scenes are
  the CPU's.

## B2a. The page's frame, in mandel.page's manner — done (2026-11-29)

mandel.page's design language (the user's own site): black, a thin status
bar (what runs on the left; Scene | Physics | Built by Gerhard | ? on the
right, underlined on hover), floating translucent windows with a hairline
border in the accent (the bodies' gold here) and an uppercase draggable
header, an about page in a book face. The Scene window: the scenes (loaded
while running: `demo_load`, a JSPI export, the physics rebuilt on the new
surface), restart, pause, the mesh, the camera back. The keys as before.
Checked: a picture of the whole page (tools/page-shot.mjs).

## Live — mobius.gerhard.page (2026-11-29)

On the VPS as its other sites are: the site built by Nix (packages.site:
make in the sandbox, Mobius from the flake's input; packages.serve: the
static server with the two headers), `scripts/server/redeploy.sh` (pull,
build, restart, health check), `mobiusDemo.service` (127.0.0.1:4323,
hardened); in the `server` repo a Caddy block, the autodeploy line and the
sudo rules.

## Next

- B2b: grab bodies with the mouse.
- B2c: a Shapes window: drop shapes (picker, material, size), select, delete.
- B2d: phones and touch.
- Mobius: choose the CPU or GPU by the world's size; the physics in a worker (the main thread waits on the thread pool now).
